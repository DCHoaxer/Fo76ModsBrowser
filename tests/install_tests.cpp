#include "test_support.hpp"

#include "download_link.hpp"
#include "file_io.hpp"
#include "ini_edit.hpp"
#include "install_record.hpp"
#include "install_worker.hpp"
#include "mod_archive.hpp"
#include "mod_files.hpp"
#include "mod_installer.hpp"

#include <Windows.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace {

namespace mb = fallout76::modBrowser;

using testSupport::archivePath;
using testSupport::makeTempDirectory;
using testSupport::readWholeFile;
using testSupport::writeWholeFile;

// Same bytes as pattern() in tests/data/make_archives.py.
std::string archivePattern(std::size_t size, int step)
{
    std::string bytes(size, '\0');
    for (std::size_t i = 0; i < size; ++i)
        bytes[i] = static_cast<char>((i * static_cast<std::size_t>(step) + 3) & 0xFF);
    return bytes;
}

const std::string kBtdx = std::string{"BTDX\x01\0\0\0", 8} + "GNRL";
const std::string kUpdatedMain = kBtdx + archivePattern(500, 9);

constexpr const char* kIni = "[Archive]\r\nsResourceArchive2List = SeventySix - ATX_Main.ba2, Other.ba2\r\n";

std::vector<std::wstring> listNames(const std::wstring& directory)
{
    std::vector<std::wstring> names;
    WIN32_FIND_DATAW data;
    const HANDLE find = FindFirstFileW((directory + L"\\*").c_str(), &data);
    if (find == INVALID_HANDLE_VALUE)
        return names;
    do {
        const std::wstring name = data.cFileName;
        if (name != L"." && name != L"..")
            names.push_back(name);
    } while (FindNextFileW(find, &data));
    FindClose(find);
    std::sort(names.begin(), names.end());
    return names;
}

std::wstring makeRoot(const wchar_t* suffix)
{
    const std::wstring root = makeTempDirectory() + L"_inst" + suffix;
    mb::emptyDirectory(root);
    CHECK(mb::createDirectories(root + L"\\game\\Data"));
    CHECK(mb::createDirectories(root + L"\\docs\\My Games\\Fallout 76"));
    return root;
}

void removeRoot(const std::wstring& root)
{
    mb::emptyDirectory(root);
    RemoveDirectoryW(root.c_str());
}

// An install target with a Fallout76Custom.ini that lists two archives.
struct Fixture final {
    std::wstring root;
    mb::InstallPaths paths;
    mb::InstallRecord record;
    std::atomic<bool> cancel{};
    std::vector<std::string> log;
    mb::InstallLog addLog = [this](const std::string& line) { log.push_back(line); };
    mb::InstallStageCallback onStage = [](std::string_view) {};

    explicit Fixture(const wchar_t* suffix, const char* ini = kIni)
        : root(makeRoot(suffix)), paths(mb::makeInstallPaths(root + L"\\game", root + L"\\docs"))
    {
        CHECK(mb::writeFileViaTemp(paths.customIniPath, ini));
    }
    ~Fixture() { removeRoot(root); }
    Fixture(const Fixture&) = delete;
    Fixture& operator=(const Fixture&) = delete;

    mb::InstallOutcome install(std::int64_t modId, std::int64_t fileId, std::int64_t groupId, const wchar_t* archive)
    {
        mb::InstallRequest request;
        request.modId = modId;
        request.fileId = fileId;
        request.groupId = groupId;
        request.version = "1.0";
        request.archivePath = archivePath(archive);
        request.archiveFileName = "x.zip";
        request.installedAt = "2026-10-17T12:00:00Z";
        return mb::installArchive(paths, record, request, cancel, onStage, addLog);
    }

    std::wstring data(const wchar_t* name) const { return paths.dataDirectory + L"\\" + name; }
    std::vector<std::string> iniList() const { return mb::readArchiveList(readWholeFile(paths.customIniPath)); }
    bool hasLogLine(std::string_view text) const
    {
        return std::any_of(log.begin(), log.end(),
            [&](const std::string& line) { return line.find(text) != std::string::npos; });
    }
};

// The .ba2 files in Data (the record folder "modsdata" is also in there).
std::vector<std::wstring> listBa2Files(const std::wstring& dataDirectory)
{
    std::vector<std::wstring> names = listNames(dataDirectory);
    std::erase_if(names, [](const std::wstring& name) { return !name.ends_with(L".ba2") && !name.ends_with(L".BA2"); });
    return names;
}

bool hasNoSideFiles(const std::wstring& dataDirectory)
{
    for (const std::wstring& name : listNames(dataDirectory)) {
        if (name.ends_with(L".modbrowser-old") || name.ends_with(L".modbrowser-tmp"))
            return false;
    }
    return true;
}

// ---------------------------------------------------------------- install record

void testRecordGroupId()
{
    mb::InstallRecord record;
    mb::InstalledMod mod;
    mod.modId = 287;
    mod.fileId = 21217;
    mod.archives = {"SFE - Main.ba2"};
    mod.groupId = 1309447;
    record.installed.push_back(mod);
    const std::string json = mb::writeInstallRecord(record);
    CHECK(json.find("\"groupId\":1309447") != std::string::npos);
    const mb::InstallRecordParse parsed = mb::parseInstallRecord(json);
    CHECK(parsed.error.empty() && parsed.record.installed.size() == 1);
    CHECK(!parsed.record.installed.empty() && parsed.record.installed[0].groupId == 1309447);

    // A record written before the field existed reads as group 0.
    const mb::InstallRecordParse old = mb::parseInstallRecord(
        R"({"version":1,"installed":[{"modId":5,"fileId":6,"archives":["a.ba2"]}],"pendingRemoval":[],"pendingReplace":[]})");
    CHECK(old.error.empty() && old.record.installed.size() == 1);
    CHECK(!old.record.installed.empty() && old.record.installed[0].groupId == 0);

    // The game's own archives are never recorded.
    CHECK(!mb::isRecordableArchiveName("SeventySix - Foo.ba2"));
    CHECK(!mb::isRecordableArchiveName("seventysix.ba2"));
    CHECK(!mb::isRecordableArchiveName("SEVENTYSIXX.BA2"));
    CHECK(mb::isRecordableArchiveName("MySeventySix.ba2"));
    CHECK(mb::isRecordableArchiveName("Seventy Six.ba2"));
    CHECK(!mb::isIniSafeArchiveName("SeventySix - Foo.ba2"));
    const mb::InstallRecordParse game = mb::parseInstallRecord(
        R"({"version":1,"installed":[{"modId":5,"fileId":6,"archives":["SeventySix - Interface.ba2"]}]})");
    CHECK(game.record.installed.empty() && game.skippedEntries == 1);
}

void testRecordReadFailure()
{
    Fixture fixture{L"_recordread"};
    mb::InstallRecord record;
    record.installed.push_back({287, 1, "1.0", "x.zip", {"A.ba2"}, "2026-10-17T12:00:00Z", false, 0});
    CHECK(mb::saveInstallRecord(fixture.paths.recordDirectory, fixture.paths.recordPath, record));
    const std::string json = mb::writeInstallRecord(record);

    // A reader that holds the file for the whole time: the file stays, nothing is renamed.
    HANDLE held = CreateFileW(fixture.paths.recordPath.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr,
        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    CHECK(held != INVALID_HANDLE_VALUE);
    mb::InstallRecordParse locked = mb::loadInstallRecord(fixture.paths.recordPath);
    CHECK(!locked.error.empty() && locked.unreadable && locked.record.installed.empty());
    CHECK(mb::fileExists(fixture.paths.recordPath));
    CHECK(!mb::fileExists(fixture.paths.recordPath + L".bad"));

    // A sharing violation that ends within the retry time is not an error.
    std::thread release{[&] {
        Sleep(150);
        CloseHandle(held);
    }};
    const mb::InstallRecordParse retried = mb::loadInstallRecord(fixture.paths.recordPath);
    release.join();
    CHECK(retried.error.empty() && !retried.unreadable);
    CHECK(mb::writeInstallRecord(retried.record) == json);

    // A file that reads but does not parse is renamed.
    CHECK(mb::writeFileViaTemp(fixture.paths.recordPath, "{broken"));
    const mb::InstallRecordParse broken = mb::loadInstallRecord(fixture.paths.recordPath);
    CHECK(!broken.error.empty() && !broken.unreadable);
    CHECK(mb::fileExists(fixture.paths.recordPath + L".bad") && !mb::fileExists(fixture.paths.recordPath));
}

// ---------------------------------------------------------------- INI

void testIniUtf16AndEncoding()
{
    const std::wstring root = makeRoot(L"_ini");
    const std::wstring ini = root + L"\\docs\\a.ini";
    const std::wstring backup = ini + L".modbrowser-backup";

    // UTF-16 in either byte order is refused and the file is not touched.
    for (const char* bom : {"\xFF\xFE", "\xFE\xFF"}) {
        const std::string utf16 = std::string{bom} + std::string{"[\0A\0r\0c\0h\0i\0v\0e\0]\0", 18};
        CHECK(mb::writeFileViaTemp(ini, utf16));
        const mb::IniFileUpdate update = mb::updateArchiveListFile(ini, backup, {"A.ba2"}, {});
        CHECK(update.error.find("UTF-16") != std::string::npos);
        CHECK(update.added.empty() && update.removed.empty());
        CHECK(readWholeFile(ini) == utf16);
        CHECK(!mb::fileExists(backup));
    }

    const std::string cafe = "Caf\xC3\xA9 Mod.ba2";
    const UINT codePage = GetACP();
    // An ASCII-only file gets non-ASCII names in the ANSI code page.
    CHECK(mb::writeFileViaTemp(ini, "[Archive]\r\nsResourceArchive2List=A.ba2\r\n"));
    mb::IniFileUpdate update = mb::updateArchiveListFile(ini, backup, {cafe}, {});
    if (codePage == 1252) {
        CHECK(update.error.empty());
        CHECK(readWholeFile(ini) == "[Archive]\r\nsResourceArchive2List=A.ba2, Caf\xE9 Mod.ba2\r\n");
        CHECK(update.added == std::vector<std::string>{cafe});
        // The same name is found again and can be removed.
        update = mb::updateArchiveListFile(ini, backup, {}, {cafe});
        CHECK(update.error.empty() && update.removed.size() == 1);
        CHECK(readWholeFile(ini) == "[Archive]\r\nsResourceArchive2List=A.ba2\r\n");
    } else if (codePage == CP_UTF8) {
        CHECK(update.error.empty());
        CHECK(readWholeFile(ini).find(cafe) != std::string::npos);
    }
    // A name that code page 1252 cannot hold is an error and the file stays as it was.
    if (codePage == 1252) {
        CHECK(mb::writeFileViaTemp(ini, "[Archive]\r\nsResourceArchive2List=A.ba2\r\n"));
        update = mb::updateArchiveListFile(ini, backup, {"\xE4\xB8\xAD.ba2"}, {});
        CHECK(!update.error.empty());
        CHECK(readWholeFile(ini) == "[Archive]\r\nsResourceArchive2List=A.ba2\r\n");
    }

    // A UTF-8 byte order mark, or non-ASCII UTF-8 text anywhere, means the names go in as UTF-8.
    CHECK(mb::writeFileViaTemp(ini, "\xEF\xBB\xBF[Archive]\r\nsResourceArchive2List=A.ba2\r\n"));
    update = mb::updateArchiveListFile(ini, backup, {cafe}, {});
    CHECK(update.error.empty());
    CHECK(readWholeFile(ini) == "\xEF\xBB\xBF[Archive]\r\nsResourceArchive2List=A.ba2, " + cafe + "\r\n");
    CHECK(mb::writeFileViaTemp(ini, "; M\xC3\xBCller\r\n[Archive]\r\nsResourceArchive2List=A.ba2\r\n"));
    update = mb::updateArchiveListFile(ini, backup, {cafe}, {});
    CHECK(update.error.empty());
    CHECK(readWholeFile(ini).find(cafe) != std::string::npos);
    // Non-ASCII bytes that are not UTF-8 mean ANSI; an ASCII name is the same either way.
    CHECK(mb::writeFileViaTemp(ini, "; M\xFC" "ller\r\n[Archive]\r\nsResourceArchive2List=A.ba2\r\n"));
    update = mb::updateArchiveListFile(ini, backup, {"B.ba2"}, {});
    CHECK(update.error.empty());
    CHECK(readWholeFile(ini) == "; M\xFC" "ller\r\n[Archive]\r\nsResourceArchive2List=A.ba2, B.ba2\r\n");
    removeRoot(root);
}

// ---------------------------------------------------------------- archive planning and extraction

void testAppleDoubleAndBadHeaders()
{
    const mb::ArchiveListing listing = mb::listArchive(archivePath(L"appledouble.zip"));
    CHECK(listing.error.empty() && listing.entries.size() == 6);
    const mb::Ba2Plan plan = mb::planBa2Install(listing);
    CHECK(plan.error.empty());
    CHECK((plan.ba2Names == std::vector<std::string>{"AD - Main.ba2"}));
    // The junk is not planned and not reported; only the readme is left.
    CHECK((plan.skipped == std::vector<std::string>{"readme.txt"}));
    // Same result for entries in a different shape.
    mb::ArchiveListing shaped;
    for (const char* path : {"__MACOSX/x/._A.ba2", "__MACOSX\\._B.ba2", "sub/._C.ba2", "._D.ba2", "__MACOSX/readme.txt",
             "._dxgi.dll", "Real.ba2", "._"}) {
        shaped.entries.push_back({path, 10, false});
    }
    const mb::Ba2Plan shapedPlan = mb::planBa2Install(shaped);
    CHECK(shapedPlan.error.empty());
    CHECK((shapedPlan.ba2Names == std::vector<std::string>{"Real.ba2"}));
    CHECK(shapedPlan.skipped.empty());

    {
        Fixture fixture{L"_appledouble"};
        const mb::InstallOutcome outcome = fixture.install(10, 1, 0, L"appledouble.zip");
        CHECK(outcome.error.empty());
        CHECK((outcome.archives == std::vector<std::string>{"AD - Main.ba2"}));
        CHECK((outcome.skipped == std::vector<std::string>{"readme.txt"}));
        CHECK(listBa2Files(fixture.paths.dataDirectory) == std::vector<std::wstring>{L"AD - Main.ba2"});
    }

    // A .ba2 file that is empty or does not start with BTDX is refused after extraction.
    for (const wchar_t* name : {L"ba2_empty.zip", L"ba2_no_btdx.zip"}) {
        Fixture fixture{L"_badheader"};
        const mb::InstallOutcome outcome = fixture.install(11, 1, 0, name);
        CHECK(outcome.error.find("not a BA2 archive") != std::string::npos);
        CHECK(listBa2Files(fixture.paths.dataDirectory).empty());
        CHECK(fixture.record.installed.empty());
        CHECK(!mb::fileExists(fixture.paths.extractDirectory));
        CHECK(readWholeFile(fixture.paths.customIniPath) == kIni);
    }
}

void testSevenZipMemoryLimit()
{
    constexpr std::uint64_t kGiB = 1ull << 30;
    CHECK(mb::sevenZipUnpackLimit(16 * kGiB) == kGiB);
    CHECK(mb::sevenZipUnpackLimit(2 * kGiB) == kGiB);
    CHECK(mb::sevenZipUnpackLimit(kGiB) == kGiB / 2);
    CHECK(mb::sevenZipUnpackLimit(0) == 0);

    // One solid block of 1.1 GiB holds Huge - Main.ba2: refused before anything is unpacked. The small
    // file in its own block is not affected.
    const std::wstring archive = archivePath(L"big_solid.7z");
    const mb::ArchiveListing listing = mb::listArchive(archive);
    CHECK(listing.error.empty() && listing.entries.size() == 2);
    std::size_t huge = 0;
    std::size_t tiny = 0;
    for (std::size_t i = 0; i < listing.entries.size(); ++i) {
        if (listing.entries[i].path == "Huge - Main.ba2")
            huge = i;
        else
            tiny = i;
    }
    const std::wstring root = makeTempDirectory() + L"_inst_big";
    std::vector<std::wstring> written;
    const std::string error = mb::extractArchiveFiles(archive, {huge}, root, written);
    CHECK(error.find("memory") != std::string::npos);
    CHECK(written.empty() && listNames(root).empty());
    CHECK(mb::extractArchiveFiles(archive, {tiny}, root, written).empty());
    CHECK(written.size() == 1 && listNames(root).size() == 1);
    removeRoot(root);
    // Small 7z archives still extract.
    const mb::ArchiveListing sample = mb::listArchive(archivePath(L"sample.7z"));
    std::size_t small = 0;
    for (std::size_t i = 0; i < sample.entries.size(); ++i) {
        if (sample.entries[i].path == "Data/TestMod - Main.ba2")
            small = i;
    }
    CHECK(mb::extractArchiveFiles(archivePath(L"sample.7z"), {small}, root, written).empty());
    CHECK(written.size() == 1);
    removeRoot(root);
}

void testExtractCancel()
{
    const std::atomic<bool> stop{true};
    const std::atomic<bool> run{false};
    for (const wchar_t* name : {L"sample.zip", L"sample.7z", L"test_read_format_rar.rar"}) {
        const std::wstring archive = archivePath(name);
        const mb::ArchiveListing listing = mb::listArchive(archive);
        std::size_t file = 0;
        for (std::size_t i = 0; i < listing.entries.size(); ++i) {
            if (!listing.entries[i].isDirectory)
                file = i;
        }
        const std::wstring root = makeTempDirectory() + L"_inst_cancel";
        std::vector<std::wstring> written;
        CHECK(mb::extractArchiveFiles(archive, {file}, root, written, &stop) == mb::kExtractCancelled);
        CHECK(written.empty() && listNames(root).empty());
        CHECK(mb::extractArchiveFiles(archive, {file}, root, written, &run).empty());
        CHECK(written.size() == 1);
        removeRoot(root);
    }

    // A cancel that arrives when the extract stage starts leaves Data, the INI and the record alone.
    Fixture fixture{L"_cancel"};
    fixture.onStage = [&](std::string_view stage) {
        if (stage == "extract")
            fixture.cancel = true;
    };
    const mb::InstallOutcome outcome = fixture.install(20, 1, 0, L"ba2_only.zip");
    CHECK(outcome.cancelled && outcome.error.empty());
    CHECK(listBa2Files(fixture.paths.dataDirectory).empty());
    CHECK(fixture.record.installed.empty() && !mb::fileExists(fixture.paths.recordPath));
    CHECK(!mb::fileExists(fixture.paths.extractDirectory));
    CHECK(readWholeFile(fixture.paths.customIniPath) == kIni);
}

void testFreeSpace()
{
    Fixture fixture{L"_space"};
    const std::wstring extractDirectory = fixture.paths.extractDirectory + L"\\1-1";
    CHECK(mb::createDirectories(extractDirectory));
    CHECK(mb::checkFreeSpace(fixture.paths, extractDirectory, 1000).empty());
    const std::string error = mb::checkFreeSpace(fixture.paths, extractDirectory, UINT64_MAX / 2);
    CHECK(error.find("Not enough free disk space") != std::string::npos);
    CHECK(!mb::checkFreeSpace(fixture.paths, extractDirectory, UINT64_MAX).empty());
}

// ---------------------------------------------------------------- install

void testMergeAndReplaceByGroup()
{
    Fixture fixture{L"_merge"};
    // Main file: three archives.
    mb::InstallOutcome outcome = fixture.install(287, 1, 100, L"ba2_only.zip");
    CHECK(outcome.error.empty());
    CHECK(fixture.record.installed.size() == 1 && fixture.record.installed[0].groupId == 100);
    CHECK(mb::fileSize(fixture.data(L"TestMod - Main.ba2")) == 3012);
    CHECK(mb::fileExists(fixture.data(L"Caf\u00e9 Mod.ba2")) && mb::fileExists(fixture.data(L"Big - Textures.BA2")));
    // The extracted file is moved, not copied: nothing is left in ModsVault.
    CHECK(!mb::fileExists(fixture.paths.extractDirectory));

    // An optional file (another file ID and group) is added to the mod.
    outcome = fixture.install(287, 2, 200, L"optional.zip");
    CHECK(outcome.error.empty());
    CHECK((outcome.archives == std::vector<std::string>{"Optional - Main.ba2"}));
    CHECK(fixture.record.installed.size() == 1);
    const mb::InstalledMod merged = fixture.record.installed[0];
    CHECK(merged.fileId == 2 && merged.groupId == 200);
    CHECK(merged.archives.size() == 4);
    CHECK(mb::containsArchive(merged.archives, "TestMod - Main.ba2") && mb::containsArchive(merged.archives, "Optional - Main.ba2"));
    CHECK(mb::fileExists(fixture.data(L"TestMod - Main.ba2")) && mb::fileExists(fixture.data(L"Big - Textures.BA2")));
    CHECK(mb::fileExists(fixture.data(L"Optional - Main.ba2")));
    CHECK(fixture.iniList().size() == 6);
    CHECK(fixture.record.pendingRemoval.empty());
    const mb::InstallRecordParse saved = mb::loadInstallRecord(fixture.paths.recordPath);
    CHECK(mb::writeInstallRecord(saved.record) == mb::writeInstallRecord(fixture.record));

    // Uninstall removes the archives of both files.
    const mb::UninstallOutcome uninstall = mb::uninstallMod(fixture.paths, fixture.record, 287, fixture.addLog);
    CHECK(uninstall.error.empty() && uninstall.recordChanged && uninstall.deleted.size() == 4);
    CHECK(listBa2Files(fixture.paths.dataDirectory).empty());
    CHECK(fixture.iniList().size() == 2);

    // A new upload in the same group replaces the earlier file: its other archives are obsolete.
    outcome = fixture.install(287, 1, 100, L"ba2_only.zip");
    CHECK(outcome.error.empty());
    outcome = fixture.install(287, 3, 100, L"update.zip");
    CHECK(outcome.error.empty());
    CHECK(fixture.record.installed.size() == 1 && fixture.record.installed[0].fileId == 3);
    CHECK((fixture.record.installed[0].archives == std::vector<std::string>{"TestMod - Main.ba2"}));
    CHECK(readWholeFile(fixture.data(L"TestMod - Main.ba2")) == kUpdatedMain);
    CHECK(!mb::fileExists(fixture.data(L"Caf\u00e9 Mod.ba2")) && !mb::fileExists(fixture.data(L"Big - Textures.BA2")));
    CHECK(hasNoSideFiles(fixture.paths.dataDirectory));
    CHECK(fixture.record.pendingRemoval.empty());
    CHECK(mb::loadInstallRecord(fixture.paths.recordPath).record.pendingRemoval.empty());
    CHECK(fixture.iniList().size() == 3);
    CHECK(!mb::containsArchive(fixture.iniList(), "Big - Textures.BA2"));

    // The same file ID with an unknown group also replaces. Another file ID with an unknown group adds.
    outcome = fixture.install(287, 3, 0, L"optional.zip");
    CHECK(outcome.error.empty());
    CHECK((fixture.record.installed[0].archives == std::vector<std::string>{"Optional - Main.ba2"}));
    CHECK(!mb::fileExists(fixture.data(L"TestMod - Main.ba2")));
    outcome = fixture.install(287, 4, 0, L"update.zip");
    CHECK(outcome.error.empty());
    CHECK(fixture.record.installed[0].archives.size() == 2);
    CHECK(mb::fileExists(fixture.data(L"Optional - Main.ba2")) && mb::fileExists(fixture.data(L"TestMod - Main.ba2")));
}

void testFailedInstallPutsFilesBack()
{
    Fixture fixture{L"_rollback"};
    CHECK(fixture.install(5, 1, 7, L"ba2_only.zip").error.empty());
    const std::string recordBefore = mb::writeInstallRecord(fixture.record);
    const std::string mainBefore = readWholeFile(fixture.data(L"TestMod - Main.ba2"));
    const std::string iniBefore = readWholeFile(fixture.paths.customIniPath);

    // The INI becomes UTF-16: the update replaces TestMod - Main.ba2, then the INI step fails.
    const std::string utf16 = std::string{"\xFF\xFE"} + std::string{"[\0A\0", 4};
    CHECK(mb::writeFileViaTemp(fixture.paths.customIniPath, utf16));
    mb::InstallOutcome outcome = fixture.install(5, 2, 7, L"update.zip");
    CHECK(outcome.error.find("UTF-16") != std::string::npos);
    CHECK(readWholeFile(fixture.data(L"TestMod - Main.ba2")) == mainBefore);
    CHECK(mb::fileExists(fixture.data(L"Caf\u00e9 Mod.ba2")) && mb::fileExists(fixture.data(L"Big - Textures.BA2")));
    CHECK(hasNoSideFiles(fixture.paths.dataDirectory));
    CHECK(mb::writeInstallRecord(fixture.record) == recordBefore);
    CHECK(mb::writeInstallRecord(mb::loadInstallRecord(fixture.paths.recordPath).record) == recordBefore);
    CHECK(!mb::fileExists(fixture.paths.extractDirectory));

    // The record cannot be saved (its path is a folder that is not empty). The INI edit is undone, the
    // replaced file is back and the obsolete archives are still in Data.
    CHECK(mb::writeFileViaTemp(fixture.paths.customIniPath, iniBefore));
    CHECK(DeleteFileW(fixture.paths.recordPath.c_str()) != 0);
    CHECK(mb::createDirectories(fixture.paths.recordPath));
    CHECK(writeWholeFile(fixture.paths.recordPath + L"\\keep.txt", "x"));
    outcome = fixture.install(5, 2, 7, L"update.zip");
    CHECK(outcome.error.find("install record") != std::string::npos);
    CHECK(readWholeFile(fixture.data(L"TestMod - Main.ba2")) == mainBefore);
    CHECK(mb::fileExists(fixture.data(L"Caf\u00e9 Mod.ba2")) && mb::fileExists(fixture.data(L"Big - Textures.BA2")));
    CHECK(hasNoSideFiles(fixture.paths.dataDirectory));
    CHECK(readWholeFile(fixture.paths.customIniPath) == iniBefore);
    CHECK(mb::writeInstallRecord(fixture.record) == recordBefore);
    DeleteFileW((fixture.paths.recordPath + L"\\keep.txt").c_str());
    RemoveDirectoryW(fixture.paths.recordPath.c_str());
}

void testInterruptedInstallIsAdopted()
{
    Fixture fixture{L"_adopt"};
    // Files in Data from an install that was closed before the record was written.
    CHECK(fixture.install(8, 1, 0, L"ba2_only.zip").error.empty());
    const std::string leftover = readWholeFile(fixture.data(L"TestMod - Main.ba2"));
    fixture.record = mb::InstallRecord{};
    CHECK(DeleteFileW(fixture.paths.recordPath.c_str()) != 0);

    mb::InstallOutcome outcome = fixture.install(8, 1, 0, L"ba2_only.zip");
    CHECK(outcome.error.empty());
    CHECK(fixture.record.installed.size() == 1 && fixture.record.installed[0].archives.size() == 3);
    CHECK(readWholeFile(fixture.data(L"TestMod - Main.ba2")) == leftover);
    CHECK(hasNoSideFiles(fixture.paths.dataDirectory));

    // The same size and different bytes is somebody else's file.
    fixture.record = mb::InstallRecord{};
    std::string different = leftover;
    different[100] = static_cast<char>(different[100] ^ 0x55);
    CHECK(writeWholeFile(fixture.data(L"TestMod - Main.ba2"), different));
    outcome = fixture.install(8, 1, 0, L"ba2_only.zip");
    CHECK(outcome.error.find("was not installed by the mod browser") != std::string::npos);
    CHECK(readWholeFile(fixture.data(L"TestMod - Main.ba2")) == different);
    CHECK(fixture.record.installed.empty());
    CHECK(!mb::fileExists(fixture.paths.extractDirectory));
    // Another size is refused before anything is extracted.
    CHECK(writeWholeFile(fixture.data(L"TestMod - Main.ba2"), "short"));
    outcome = fixture.install(8, 1, 0, L"ba2_only.zip");
    CHECK(outcome.error.find("was not installed by the mod browser") != std::string::npos);
    CHECK(readWholeFile(fixture.data(L"TestMod - Main.ba2")) == "short");
}

void testReadOnlyFiles()
{
    Fixture fixture{L"_readonly"};
    CHECK(fixture.install(9, 1, 3, L"ba2_only.zip").error.empty());
    for (const wchar_t* name : {L"TestMod - Main.ba2", L"Big - Textures.BA2", L"Caf\u00e9 Mod.ba2"})
        CHECK(SetFileAttributesW(fixture.data(name).c_str(), FILE_ATTRIBUTE_READONLY) != 0);
    // The read-only file is replaced and a read-only obsolete file is deleted.
    const mb::InstallOutcome outcome = fixture.install(9, 2, 3, L"update.zip");
    CHECK(outcome.error.empty() && outcome.stagedReplaces.empty());
    CHECK(readWholeFile(fixture.data(L"TestMod - Main.ba2")) == kUpdatedMain);
    CHECK(!mb::fileExists(fixture.data(L"Big - Textures.BA2")) && !mb::fileExists(fixture.data(L"Caf\u00e9 Mod.ba2")));
    CHECK(hasNoSideFiles(fixture.paths.dataDirectory));
    CHECK(fixture.record.pendingRemoval.empty());

    CHECK(SetFileAttributesW(fixture.data(L"TestMod - Main.ba2").c_str(), FILE_ATTRIBUTE_READONLY) != 0);
    const mb::UninstallOutcome uninstall = mb::uninstallMod(fixture.paths, fixture.record, 9, fixture.addLog);
    CHECK(uninstall.error.empty() && uninstall.deleted.size() == 1 && uninstall.pendingRemoval.empty());
    CHECK(!mb::fileExists(fixture.data(L"TestMod - Main.ba2")));
}

void testObsoleteArchiveInUse()
{
    Fixture fixture{L"_obsolete"};
    CHECK(fixture.install(30, 1, 5, L"ba2_only.zip").error.empty());
    const std::wstring bigPath = fixture.data(L"Big - Textures.BA2");
    HANDLE held = CreateFileW(bigPath.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL, nullptr);
    CHECK(held != INVALID_HANDLE_VALUE);
    // A replace of the held file is staged for the next start.
    mb::InstallOutcome outcome = fixture.install(30, 2, 5, L"ba2_only.zip");
    CHECK(outcome.error.empty());
    CHECK(outcome.stagedReplaces.size() == 1 && outcome.stagedReplaces[0] == "Big - Textures.BA2");
    CHECK(fixture.record.pendingReplace.size() == 1);
    CHECK(mb::fileExists(fixture.paths.pendingDirectory + L"\\Big - Textures.BA2"));
    CHECK(fixture.record.installed[0].pendingRestart);

    // The update no longer has that archive. It cannot be deleted while it is open, but the staged
    // copy is dropped so it does not come back.
    outcome = fixture.install(30, 3, 5, L"update.zip");
    CHECK(outcome.error.empty());
    CHECK(fixture.record.pendingReplace.empty());
    CHECK(!mb::fileExists(fixture.paths.pendingDirectory + L"\\Big - Textures.BA2"));
    CHECK(fixture.record.pendingRemoval.size() == 1 && fixture.record.pendingRemoval[0].modId == 30);
    CHECK((fixture.record.pendingRemoval[0].archives == std::vector<std::string>{"Big - Textures.BA2"}));
    CHECK(mb::fileExists(bigPath));
    CHECK(!mb::containsArchive(fixture.iniList(), "Big - Textures.BA2"));
    CHECK(!mb::fileExists(fixture.data(L"Caf\u00e9 Mod.ba2")));
    CHECK(hasNoSideFiles(fixture.paths.dataDirectory));
    const mb::InstallRecordParse saved = mb::loadInstallRecord(fixture.paths.recordPath);
    CHECK(saved.record.pendingRemoval.size() == 1 && saved.record.pendingReplace.empty());

    // At the next start the open file is still there; once it is closed it goes and nothing is swapped in.
    mb::PendingWorkOutcome pending = mb::applyPendingFileWork(fixture.paths, fixture.record, fixture.addLog);
    CHECK(pending.removalsKept == 1 && pending.replacesDone == 0);
    CHECK(fixture.hasLogLine("is still in use (error 32)") || fixture.hasLogLine("is still in use (error 5)"));
    CloseHandle(held);
    pending = mb::applyPendingFileWork(fixture.paths, fixture.record, fixture.addLog);
    CHECK(pending.removalsDone == 1);
    CHECK(!mb::fileExists(bigPath));
    CHECK(fixture.record.pendingRemoval.empty() && fixture.record.pendingReplace.empty());
}

void testPendingWork()
{
    Fixture fixture{L"_pending"};
    CHECK(fixture.install(40, 1, 0, L"ba2_only.zip").error.empty());
    CHECK(fixture.install(41, 1, 0, L"optional.zip").error.empty());
    const std::wstring mainPath = fixture.data(L"TestMod - Main.ba2");
    HANDLE held = CreateFileW(mainPath.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL, nullptr);
    CHECK(held != INVALID_HANDLE_VALUE);
    CHECK(mb::createDirectories(fixture.paths.pendingDirectory));
    CHECK(writeWholeFile(fixture.paths.pendingDirectory + L"\\TestMod - Main.ba2", "new main"));
    fixture.record.pendingReplace.push_back(mb::makePendingReplace("TestMod - Main.ba2"));
    CHECK(fixture.record.installed[0].pendingRestart && fixture.record.installed[1].pendingRestart);

    // The replace cannot run while the file is open. Its mod keeps the restart flag, the other one loses it.
    mb::PendingWorkOutcome pending = mb::applyPendingFileWork(fixture.paths, fixture.record, fixture.addLog);
    CHECK(pending.replacesKept == 1 && pending.replacesDone == 0 && pending.recordChanged);
    CHECK(fixture.record.pendingReplace.size() == 1);
    CHECK(fixture.record.installed[0].modId == 40 && fixture.record.installed[0].pendingRestart);
    CHECK(fixture.record.installed[1].modId == 41 && !fixture.record.installed[1].pendingRestart);
    CHECK(mb::loadInstallRecord(fixture.paths.recordPath).record.installed[0].pendingRestart);
    CHECK(fixture.hasLogLine("pending replace of TestMod - Main.ba2: could not replace the Data file (error "));
    CloseHandle(held);
    pending = mb::applyPendingFileWork(fixture.paths, fixture.record, fixture.addLog);
    CHECK(pending.replacesDone == 1);
    CHECK(readWholeFile(mainPath) == "new main");
    CHECK(!fixture.record.installed[0].pendingRestart && fixture.record.pendingReplace.empty());

    // Files of an install that was cut short, for recorded archives only.
    const std::wstring optional = fixture.data(L"Optional - Main.ba2");
    const std::wstring unrecorded = fixture.data(L"Stranger.ba2");
    CHECK(writeWholeFile(optional + L".modbrowser-tmp", "partial"));
    CHECK(writeWholeFile(optional + L".modbrowser-old", "previous"));
    CHECK(writeWholeFile(unrecorded + L".modbrowser-tmp", "keep"));
    CHECK(writeWholeFile(unrecorded + L".modbrowser-old", "keep"));
    // A recorded archive that is missing while its previous version exists: the previous one comes back.
    const std::wstring bigPath = fixture.data(L"Big - Textures.BA2");
    const std::string bigBytes = readWholeFile(bigPath);
    CHECK(MoveFileExW(bigPath.c_str(), (bigPath + L".modbrowser-old").c_str(), 0) != 0);
    fixture.record.installed[0].pendingRestart = true;
    mb::applyPendingFileWork(fixture.paths, fixture.record, fixture.addLog);
    CHECK(!mb::fileExists(optional + L".modbrowser-tmp") && !mb::fileExists(optional + L".modbrowser-old"));
    CHECK(mb::fileExists(optional) && readWholeFile(optional) != "previous");
    CHECK(readWholeFile(unrecorded + L".modbrowser-tmp") == "keep");
    CHECK(readWholeFile(unrecorded + L".modbrowser-old") == "keep");
    CHECK(readWholeFile(bigPath) == bigBytes && !mb::fileExists(bigPath + L".modbrowser-old"));
}

void testUninstallRecordChanged()
{
    Fixture fixture{L"_uninstall"};
    CHECK(fixture.install(50, 1, 0, L"ba2_only.zip").error.empty());
    const std::string before = mb::writeInstallRecord(fixture.record);
    // An unknown mod changes nothing.
    mb::UninstallOutcome outcome = mb::uninstallMod(fixture.paths, fixture.record, 99, fixture.addLog);
    CHECK(!outcome.error.empty() && !outcome.recordChanged);
    // An INI that cannot be edited restores the record.
    const std::string ini = readWholeFile(fixture.paths.customIniPath);
    CHECK(mb::writeFileViaTemp(fixture.paths.customIniPath, std::string{"\xFF\xFE"} + std::string{"[\0A\0", 4}));
    outcome = mb::uninstallMod(fixture.paths, fixture.record, 50, fixture.addLog);
    CHECK(!outcome.error.empty() && !outcome.recordChanged);
    CHECK(mb::writeInstallRecord(fixture.record) == before);
    CHECK(mb::writeInstallRecord(mb::loadInstallRecord(fixture.paths.recordPath).record) == before);
    CHECK(mb::writeFileViaTemp(fixture.paths.customIniPath, ini));
    outcome = mb::uninstallMod(fixture.paths, fixture.record, 50, fixture.addLog);
    CHECK(outcome.error.empty() && outcome.recordChanged && fixture.record.installed.empty());
}

void testInstallAcrossVolumes()
{
    // Wine maps Z: to the root of the host; the temp folder of the test is on C:.
    const std::wstring other = L"Z:\\tmp\\mod_browser_test_" + std::to_wstring(GetCurrentProcessId()) + L"_vault";
    if (!mb::createDirectories(other)) {
        std::printf("skipped the cross-volume install test: %ls cannot be created\n", other.c_str());
        return;
    }
    Fixture fixture{L"_volumes"};
    fixture.paths.extractDirectory = other + L"\\_extract";
    CHECK(fixture.install(60, 1, 0, L"ba2_only.zip").error.empty());
    CHECK(mb::fileSize(fixture.data(L"TestMod - Main.ba2")) == 3012);
    CHECK(fixture.install(60, 2, 0, L"update.zip").error.empty());
    CHECK(readWholeFile(fixture.data(L"TestMod - Main.ba2")) == kUpdatedMain);
    CHECK(hasNoSideFiles(fixture.paths.dataDirectory));
    CHECK(!mb::fileExists(fixture.paths.extractDirectory));
    removeRoot(other);
}

// ---------------------------------------------------------------- update check

void testUpdateAvailableWithRecord()
{
    CHECK(mb::parseIsoUtc("2026-03-17T20:04:30Z") == 1773777870);
    CHECK(mb::parseIsoUtc("2000-02-29T00:00:00Z") == 951782400);
    CHECK(mb::parseIsoUtc("1969-12-31T23:59:59Z") == -1);
    CHECK(mb::parseIsoUtc("2026-03-17 20:04:30") == 0);
    CHECK(mb::parseIsoUtc("") == 0);
    CHECK(mb::parseIsoUtc("2026-13-17T20:04:30Z") == 0);

    std::vector<mb::ModFile> files(3);
    files[0] = {10, "Main", "MAIN", "2", 20, 1800000000, 5, "main.zip"};
    files[1] = {9, "Old", "ARCHIVED", "1", 10, 1700000000, 5, "old.zip"};
    files[2] = {12, "Opt", "OPTIONAL", "1", 10, 1900000000, 9, "opt.zip"};

    // The installed file 7 is gone from the list. Its group has a MAIN file: update.
    CHECK(mb::isUpdateAvailable(7, 5, 0, files));
    // A group without MAIN or UPDATE files is no update, and an OPTIONAL file never is.
    CHECK(!mb::isUpdateAvailable(7, 9, 0, files));
    CHECK(!mb::isUpdateAvailable(7, 6, 0, files));
    // Group unknown: a MAIN file uploaded after the install counts, an older one does not.
    CHECK(mb::isUpdateAvailable(7, 0, 1773777870, files));
    CHECK(!mb::isUpdateAvailable(7, 0, 1850000000, files));
    // Nothing known about the installed file.
    CHECK(!mb::isUpdateAvailable(7, 0, 0, files));
    CHECK(!mb::isUpdateAvailable(7, files));
    // The file is still in the list: the chain rule applies, using the group ID from the list.
    CHECK(mb::isUpdateAvailable(9, 0, 0, files));
    CHECK(!mb::isUpdateAvailable(10, 5, 1, files));

    mb::InstalledMod installed;
    installed.modId = 1;
    installed.fileId = 7;
    installed.groupId = 5;
    CHECK(mb::isUpdateAvailable(installed, files));
    installed.groupId = 0;
    installed.installedAt = "2026-03-17T20:04:30Z";
    CHECK(mb::isUpdateAvailable(installed, files));
    installed.installedAt = "2030-01-01T00:00:00Z";
    CHECK(!mb::isUpdateAvailable(installed, files));
    installed.installedAt = "not a time";
    CHECK(!mb::isUpdateAvailable(installed, files));
    installed.fileId = 9;
    CHECK(mb::isUpdateAvailable(installed, files));
}

// ---------------------------------------------------------------- worker

struct FakeNetwork final {
    int linkRequests{};
    int downloads{};
    std::wstring source;
    std::string urlName = "Sample%20Mod-287-1.zip";
};

void testWorkerVaultNamesAndGroup()
{
    const std::wstring root = makeRoot(L"_worker");
    const mb::InstallPaths paths = mb::makeInstallPaths(root + L"\\game", root + L"\\docs");
    CHECK(mb::writeFileViaTemp(paths.customIniPath, "[Archive]\r\nsResourceArchive2List=\r\n"));
    auto network = std::make_shared<FakeNetwork>();
    network->source = archivePath(L"ba2_only.zip");
    const std::int64_t size = mb::fileSize(network->source);
    CHECK(size > 0);
    std::uint64_t now = 0;
    mb::InstallWorker worker{paths,
        [network](const mb::RestRequest&) {
            ++network->linkRequests;
            mb::RestResponse response;
            response.httpStatus = 200;
            response.body = R"([{"name":"CDN","short_name":"CDN","URI":"https://supporter-files.nexus-cdn.com/2590/1/)" +
                network->urlName + R"(?md5=a&expires=1"}])";
            return response;
        },
        [network, size](std::string_view, const std::wstring& partPath, std::int64_t, const std::atomic<bool>&,
            const mb::DownloadProgress&) {
            ++network->downloads;
            mb::FileDownloadResult result;
            if (CopyFileW(network->source.c_str(), partPath.c_str(), FALSE) == 0) {
                result.error = "copy failed";
                return result;
            }
            result.httpStatus = 200;
            result.bytes = static_cast<std::uint64_t>(size);
            return result;
        },
        [&now] { return now; }, [] { return std::int64_t{1773777870}; }};
    worker.loadRecordAndApplyPending();

    mb::InstallJob job;
    job.modId = 287;
    job.fileId = 11;
    job.groupId = 77;
    job.version = "1.0";
    job.sizeBytes = size;
    worker.queueInstall(job);
    CHECK(worker.runNextJob());
    std::vector<mb::InstallProgress> events = worker.takeProgress();
    CHECK(!events.empty() && events.back().stage == "done");
    // The vault name starts with the mod and file ID, and the record keeps the group ID.
    CHECK(mb::fileSize(paths.vaultDirectory + L"\\287-11-Sample Mod-287-1.zip") == size);
    mb::InstallRecord record = worker.recordSnapshot();
    CHECK(record.installed.size() == 1 && record.installed[0].fileName == "287-11-Sample Mod-287-1.zip");
    CHECK(!record.installed.empty() && record.installed[0].groupId == 77);
    CHECK(network->linkRequests == 1 && network->downloads == 1);

    // The file name hint is cleaned and prefixed before it is looked up. The copy in ModsVault is used.
    const struct {
        const char* hint;
        const wchar_t* vaultName;
    } hints[] = {{"a:b.zip", L"288-1-a_b.zip"}, {"CON.zip", L"288-1-_CON.zip"}, {"..\\x.zip", L"288-1-.._x.zip"}};
    for (const auto& hint : hints) {
        CHECK(CopyFileW(network->source.c_str(), (paths.vaultDirectory + L"\\" + hint.vaultName).c_str(), FALSE) != 0);
        mb::InstallJob hinted;
        hinted.modId = 288;
        hinted.fileId = 1;
        hinted.version = "1.0";
        hinted.sizeBytes = size;
        hinted.fileNameHint = hint.hint;
        const int before = network->linkRequests;
        worker.queueInstall(hinted);
        CHECK(worker.runNextJob());
        events = worker.takeProgress();
        CHECK(network->linkRequests == before);
        CHECK(!events.empty());
        // Mod 288 cannot install the archives of mod 287; the point here is that the vault file was found.
        CHECK(!events.empty() && events.back().error.find("belongs to mod 287") != std::string::npos);
    }

    // The same hint for another mod is another vault file, so the download runs.
    mb::InstallJob other;
    other.modId = 289;
    other.fileId = 1;
    other.version = "1.0";
    other.sizeBytes = size;
    other.fileNameHint = "Sample Mod-287-1.zip";
    const int before = network->linkRequests;
    worker.queueInstall(other);
    CHECK(worker.runNextJob());
    (void)worker.takeProgress();
    CHECK(network->linkRequests == before + 1);
    CHECK(mb::fileExists(paths.vaultDirectory + L"\\289-1-Sample Mod-287-1.zip"));

    // A download link name with a device name or a colon is cleaned.
    network->urlName = "CON.zip";
    mb::InstallJob device;
    device.modId = 290;
    device.fileId = 2;
    device.version = "1.0";
    device.sizeBytes = size;
    worker.queueInstall(device);
    CHECK(worker.runNextJob());
    (void)worker.takeProgress();
    CHECK(mb::fileExists(paths.vaultDirectory + L"\\290-2-_CON.zip"));
    removeRoot(root);
}

void testWorkerUnreadableRecord()
{
    Fixture fixture{L"_workerlock"};
    mb::InstallRecord record;
    record.installed.push_back({287, 1, "1.0", "x.zip", {"A.ba2"}, "2026-10-17T12:00:00Z", false, 0});
    CHECK(mb::saveInstallRecord(fixture.paths.recordDirectory, fixture.paths.recordPath, record));
    const std::string json = readWholeFile(fixture.paths.recordPath);
    HANDLE held = CreateFileW(fixture.paths.recordPath.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr,
        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    CHECK(held != INVALID_HANDLE_VALUE);
    int linkRequests = 0;
    mb::InstallWorker worker{fixture.paths,
        [&linkRequests](const mb::RestRequest&) {
            ++linkRequests;
            return mb::RestResponse{};
        },
        [](std::string_view, const std::wstring&, std::int64_t, const std::atomic<bool>&, const mb::DownloadProgress&) {
            return mb::FileDownloadResult{};
        },
        [] { return std::uint64_t{0}; }, [] { return std::int64_t{0}; }};
    worker.loadRecordAndApplyPending();
    mb::InstallJob job;
    job.modId = 5;
    job.fileId = 1;
    worker.queueInstall(job);
    worker.queueUninstall(287);
    CHECK(worker.runNextJob());
    CHECK(worker.runNextJob());
    const std::vector<mb::InstallProgress> events = worker.takeProgress();
    CHECK(events.size() == 1 && events[0].stage == "error");
    CHECK(!events.empty() && events[0].error.find("could not be read") != std::string::npos);
    const std::vector<mb::UninstallResult> results = worker.takeUninstallResults();
    CHECK(results.size() == 1 && !results[0].error.empty());
    CHECK(linkRequests == 0);
    CloseHandle(held);
    // The record file was not renamed or overwritten.
    CHECK(readWholeFile(fixture.paths.recordPath) == json);
    CHECK(!mb::fileExists(fixture.paths.recordPath + L".bad"));
}

}

void runInstallTests()
{
    testRecordGroupId();
    testRecordReadFailure();
    testIniUtf16AndEncoding();
    testAppleDoubleAndBadHeaders();
    testSevenZipMemoryLimit();
    testExtractCancel();
    testFreeSpace();
    testMergeAndReplaceByGroup();
    testFailedInstallPutsFilesBack();
    testInterruptedInstallIsAdopted();
    testReadOnlyFiles();
    testObsoleteArchiveInUse();
    testPendingWork();
    testUninstallRecordChanged();
    testInstallAcrossVolumes();
    testUpdateAvailableWithRecord();
    testWorkerVaultNamesAndGroup();
    testWorkerUnreadableRecord();
}
