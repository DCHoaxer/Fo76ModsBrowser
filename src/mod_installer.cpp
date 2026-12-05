#include "mod_installer.hpp"

#include "file_io.hpp"
#include "ini_edit.hpp"
#include "mod_archive.hpp"
#include "ui_text.hpp"

#include <Windows.h>

#include <algorithm>

namespace fallout76::modBrowser {
namespace {

constexpr wchar_t kTemporarySuffix[] = L".modbrowser-tmp";
constexpr wchar_t kPreviousSuffix[] = L".modbrowser-old";
// Free space that must remain after the extracted files are written.
constexpr std::uint64_t kFreeSpaceMargin = 64ull << 20;

std::wstring dataFile(const InstallPaths& paths, const std::string& name)
{
    return paths.dataDirectory + L"\\" + toWide(name);
}

std::wstring pendingFile(const InstallPaths& paths, const std::string& name)
{
    return paths.pendingDirectory + L"\\" + toWide(name);
}

std::string describeNames(const std::vector<std::string>& names)
{
    std::string text;
    for (const std::string& name : names) {
        if (!text.empty())
            text += ", ";
        text += name;
    }
    return text.empty() ? std::string{"none"} : text;
}

// A path ending in ".txt", without case.
bool isTextFile(std::string_view path) noexcept
{
    constexpr std::string_view kExtension = ".txt";
    if (path.size() <= kExtension.size())
        return false;
    for (std::size_t i = 0; i < kExtension.size(); ++i) {
        const char c = path[path.size() - kExtension.size() + i];
        if ((c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c) != kExtension[i])
            return false;
    }
    return true;
}

// The first kListedNames names and how many more there are: "a, b, c and 4 more".
std::string describeFirstNames(const std::vector<std::string>& names)
{
    constexpr std::size_t kListedNames = 3;
    std::string text;
    for (std::size_t i = 0; i < names.size() && i < kListedNames; ++i) {
        if (i > 0)
            text += ", ";
        text += names[i];
    }
    if (names.size() > kListedNames)
        text = uiText("msg_names_more", "{0} and {1} more", {text, std::to_string(names.size() - kListedNames)});
    return text;
}

std::string prefix(const InstallRequest& request)
{
    return "mod " + std::to_string(request.modId) + " file " + std::to_string(request.fileId) + ": ";
}

void removePendingReplace(InstallRecord& record, const std::string& name)
{
    std::erase_if(record.pendingReplace,
        [&](const PendingReplace& replace) { return equalsArchiveName(pendingReplaceName(replace), name); });
}

// Takes the name out of the pending removals of every mod and drops entries that become empty.
void removePendingRemoval(InstallRecord& record, std::int64_t modId, const std::string& name)
{
    for (PendingRemoval& removal : record.pendingRemoval) {
        if (removal.modId != modId)
            continue;
        std::erase_if(removal.archives, [&](const std::string& archive) { return equalsArchiveName(archive, name); });
    }
    std::erase_if(record.pendingRemoval, [](const PendingRemoval& removal) { return removal.archives.empty(); });
}

void addPendingRemoval(InstallRecord& record, std::int64_t modId, const std::string& name)
{
    for (PendingRemoval& removal : record.pendingRemoval) {
        if (removal.modId != modId)
            continue;
        if (!containsArchive(removal.archives, name))
            removal.archives.push_back(name);
        return;
    }
    record.pendingRemoval.push_back(PendingRemoval{modId, {name}});
}

bool isOwnedBy(const InstallRecord& record, std::int64_t modId, const std::string& name)
{
    if (const InstalledMod* installed = findInstalled(record, modId);
        installed != nullptr && containsArchive(installed->archives, name))
        return true;
    return std::any_of(record.pendingRemoval.begin(), record.pendingRemoval.end(),
        [&](const PendingRemoval& removal) { return removal.modId == modId && containsArchive(removal.archives, name); });
}

void clearReadOnly(const std::wstring& path)
{
    SetFileAttributesW(path.c_str(), FILE_ATTRIBUTE_NORMAL);
}

// Deletes a Data file, also when it is read-only. A missing file counts as deleted. On failure the
// Windows error goes to `error` (read right after the failing call).
bool deleteDataFile(const std::wstring& path, DWORD* error = nullptr)
{
    clearReadOnly(path);
    if (DeleteFileW(path.c_str()) != 0)
        return true;
    const DWORD code = GetLastError();
    if (error != nullptr)
        *error = code;
    return code == ERROR_FILE_NOT_FOUND || code == ERROR_PATH_NOT_FOUND;
}

// The errors Windows gives for a file that another process has open without delete sharing. Other
// errors (a missing folder, a full disk) are not "in use".
bool isInUseError(DWORD error) noexcept
{
    return error == ERROR_SHARING_VIOLATION || error == ERROR_ACCESS_DENIED || error == ERROR_LOCK_VIOLATION;
}

// Moves a file to a path on any volume and replaces the target. Returns 0 or the Windows error.
DWORD moveFile(const std::wstring& from, const std::wstring& to)
{
    if (MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED) != 0)
        return 0;
    return GetLastError();
}

// Puts a file in Data under a temporary name first, so the game never sees a half-written archive under
// the real name. The source is moved (renamed, or copied and deleted across volumes). Returns 0 or the
// Windows error.
DWORD putFile(const std::wstring& source, const std::wstring& destination)
{
    const std::wstring temporary = destination + kTemporarySuffix;
    if (const DWORD code = moveFile(source, temporary); code != 0) {
        DeleteFileW(temporary.c_str());
        return code;
    }
    if (MoveFileExW(temporary.c_str(), destination.c_str(), 0) == 0) {
        const DWORD code = GetLastError();
        DeleteFileW(temporary.c_str());
        return code;
    }
    return 0;
}

// True when the file is at least 4 bytes long and starts with "BTDX", the header of a BA2 archive.
bool hasBa2Header(const std::wstring& path)
{
    const HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return false;
    char header[4] = {};
    DWORD count = 0;
    const bool read = ReadFile(file, header, sizeof(header), &count, nullptr) != 0 && count == sizeof(header);
    CloseHandle(file);
    return read && std::string_view{header, sizeof(header)} == "BTDX";
}

std::string formatMegabytes(std::uint64_t bytes)
{
    return std::to_string((bytes + (1u << 20) - 1) >> 20) + " MB";
}

// What an install changed in Data and ModsVault\_pending, so a failed install can put it back.
struct DataChanges final {
    struct Replaced final {
        // Holds the new file.
        std::wstring path;
        // Holds the file that was at `path` before.
        std::wstring previousPath;
    };
    std::vector<std::wstring> created;
    std::vector<Replaced> replaced;
    std::vector<std::wstring> staged;

    void rollBack()
    {
        for (const std::wstring& path : created)
            deleteDataFile(path);
        for (const Replaced& replace : replaced) {
            deleteDataFile(replace.path);
            MoveFileExW(replace.previousPath.c_str(), replace.path.c_str(), MOVEFILE_REPLACE_EXISTING);
        }
        for (const std::wstring& path : staged)
            deleteDataFile(path);
        created.clear();
        replaced.clear();
        staged.clear();
    }

    // The install is recorded; the files it replaced are not needed any more. A file the game still
    // has open stays as "<name>.modbrowser-old" and is deleted at a later start.
    void deletePreviousFiles()
    {
        for (const Replaced& replace : replaced)
            deleteDataFile(replace.previousPath);
        replaced.clear();
    }
};

enum class ReplaceResult { Replaced, InUse, Failed };

// Replaces a Data file of this mod. The old file is renamed to "<name>.modbrowser-old" first and put
// back when the new file cannot be moved in. InUse means the game holds the old file open.
ReplaceResult replaceDataFile(
    const std::wstring& source, const std::wstring& destination, DataChanges& changes, DWORD& code)
{
    clearReadOnly(destination);
    const std::wstring previous = destination + kPreviousSuffix;
    deleteDataFile(previous);
    if (MoveFileExW(destination.c_str(), previous.c_str(), 0) == 0) {
        code = GetLastError();
        if (isInUseError(code))
            return ReplaceResult::InUse;
        // Not a sharing problem, for example a different volume: try again with a copy.
        if (MoveFileExW(destination.c_str(), previous.c_str(), MOVEFILE_COPY_ALLOWED) == 0) {
            code = GetLastError();
            return isInUseError(code) ? ReplaceResult::InUse : ReplaceResult::Failed;
        }
    }
    code = putFile(source, destination);
    if (code != 0) {
        MoveFileExW(previous.c_str(), destination.c_str(), MOVEFILE_REPLACE_EXISTING);
        return ReplaceResult::Failed;
    }
    changes.replaced.push_back({destination, previous});
    return ReplaceResult::Replaced;
}

// Deletes "<name>.modbrowser-tmp" and "<name>.modbrowser-old" next to a Data file.
void deleteSideFiles(const std::wstring& dataPath)
{
    deleteDataFile(dataPath + kTemporarySuffix);
    deleteDataFile(dataPath + kPreviousSuffix);
}

}

std::string checkFreeSpace(const InstallPaths& paths, const std::wstring& extractDirectory, std::uint64_t neededBytes)
{
    const std::uint64_t required = neededBytes > UINT64_MAX - kFreeSpaceMargin ? UINT64_MAX : neededBytes + kFreeSpaceMargin;
    std::uint64_t free = 0;
    if (freeDiskSpace(extractDirectory, free) && free < required) {
        return "Not enough free disk space in ModsVault: " + formatMegabytes(required) + " needed, " +
            formatMegabytes(free) + " free";
    }
    // On the same volume the files are moved into Data and need no second copy.
    if (!isSameVolume(extractDirectory, paths.dataDirectory) && freeDiskSpace(paths.dataDirectory, free) &&
        free < required) {
        return "Not enough free disk space for Data: " + formatMegabytes(required) + " needed, " +
            formatMegabytes(free) + " free";
    }
    return {};
}

bool isIniSafeArchiveName(std::string_view name) noexcept
{
    if (!isRecordableArchiveName(name) || name.find(',') != std::string_view::npos)
        return false;
    return name.front() != ' ' && name.front() != '\t' && name.back() != ' ' && name.back() != '\t';
}

InstallOutcome installArchive(const InstallPaths& paths, InstallRecord& record, const InstallRequest& request,
    const std::atomic<bool>& cancel, const InstallStageCallback& onStage, const InstallLog& log)
{
    InstallOutcome outcome;
    if (paths.dataDirectory.empty() || paths.customIniPath.empty()) {
        outcome.error = paths.dataDirectory.empty()
            ? uiText("msg_no_game_folder", "Could not find the game folder")
            : uiText("msg_no_documents", "Could not find the Documents folder");
        return outcome;
    }

    const ArchiveListing listing = listArchive(request.archivePath);
    if (!listing.error.empty()) {
        outcome.error = listing.error;
        return outcome;
    }
    const Ba2Plan plan = planBa2Install(listing);
    outcome.skipped = plan.skipped;
    if (!plan.error.empty()) {
        outcome.error = plan.error;
        return outcome;
    }
    if (plan.ba2Names.empty()) {
        outcome.error = uiText("msg_no_ba2", "This file has no .ba2 archive; install it manually");
        return outcome;
    }
    // Only archives that hold nothing but .ba2 files and .txt files (readmes, which are not installed)
    // are installed; a mod with a DLL, an INI or other files needs more than a line in
    // sResourceArchive2List.
    std::vector<std::string> blocking;
    for (const std::string& path : plan.skipped) {
        if (!isTextFile(path))
            blocking.push_back(path);
    }
    if (!blocking.empty()) {
        outcome.error = uiText("msg_other_files", "This file has files other than .ba2 archives ({0}); install it manually",
            {describeFirstNames(blocking)});
        return outcome;
    }
    log(prefix(request) + "archive has " + std::to_string(plan.ba2Names.size()) + " .ba2 files (" +
        describeNames(plan.ba2Names) + "), " + std::to_string(plan.skipped.size()) + " skipped");

    for (const std::string& name : plan.ba2Names) {
        if (!isIniSafeArchiveName(name)) {
            outcome.error = "The archive name \"" + name + "\" cannot be listed in Fallout76Custom.ini";
            return outcome;
        }
    }
    // Nothing in Data is touched before every name is checked.
    std::uint64_t extractedBytes = 0;
    // Data files that exist but are not recorded for this mod. An install that the game closed in the
    // middle leaves such files; they are accepted below when they equal the extracted file.
    std::vector<std::string> unrecorded;
    for (std::size_t i = 0; i < plan.ba2Names.size(); ++i) {
        const std::string& name = plan.ba2Names[i];
        const std::uint64_t entrySize = listing.entries[plan.ba2Indexes[i]].size;
        extractedBytes += entrySize;
        if (const std::int64_t owner = findArchiveOwner(record, name, request.modId); owner != 0) {
            outcome.error = findInstalled(record, owner) != nullptr
                ? uiText("msg_owned_by_mod", "Data\\{0} belongs to mod {1}", {name, std::to_string(owner)})
                : uiText("msg_owned_pending",
                      "Data\\{0} belongs to mod {1} and is waiting to be removed; restart the game first",
                      {name, std::to_string(owner)});
            return outcome;
        }
        const std::wstring existing = dataFile(paths, name);
        if (fileExists(existing) && !isOwnedBy(record, request.modId, name)) {
            if (fileSize(existing) != static_cast<std::int64_t>(entrySize)) {
                outcome.error = uiText(
                    "msg_not_ours", "Data\\{0} already exists and was not installed by the mod browser", {name});
                return outcome;
            }
            unrecorded.push_back(name);
        }
    }
    if (cancel.load(std::memory_order_acquire)) {
        outcome.cancelled = true;
        return outcome;
    }

    const std::wstring extractDirectory = paths.extractDirectory + L"\\" + std::to_wstring(request.modId) +
        L"-" + std::to_wstring(request.fileId);
    // The extract folder is emptied when this function returns. ModsVault\_extract goes too when
    // nothing else is in it.
    struct ExtractCleanup final {
        const std::wstring& root;
        const std::wstring& parent;
        ~ExtractCleanup()
        {
            emptyDirectory(root);
            RemoveDirectoryW(root.c_str());
            RemoveDirectoryW(parent.c_str());
        }
    } extractCleanup{extractDirectory, paths.extractDirectory};

    onStage("extract");
    if (!createDirectories(extractDirectory) || !emptyDirectory(extractDirectory)) {
        outcome.error = "Could not prepare " + toUtf8(extractDirectory);
        return outcome;
    }
    if (std::string error = checkFreeSpace(paths, extractDirectory, extractedBytes); !error.empty()) {
        outcome.error = std::move(error);
        return outcome;
    }
    std::vector<std::wstring> extracted;
    if (std::string error = extractArchiveFiles(request.archivePath, plan.ba2Indexes, extractDirectory, extracted, &cancel);
        !error.empty()) {
        if (error == kExtractCancelled)
            outcome.cancelled = true;
        else
            outcome.error = std::move(error);
        return outcome;
    }
    log(prefix(request) + "extracted " + std::to_string(extracted.size()) + " files");
    for (const std::string& name : plan.ba2Names) {
        const std::wstring source = extractDirectory + L"\\" + toWide(name);
        if (!fileExists(source)) {
            outcome.error = "The extracted file " + name + " is missing";
            return outcome;
        }
        if (!hasBa2Header(source)) {
            outcome.error = "The extracted file " + name + " is empty or is not a BA2 archive";
            return outcome;
        }
    }
    std::vector<std::string> adopted;
    for (const std::string& name : unrecorded) {
        if (!fileContentsEqual(extractDirectory + L"\\" + toWide(name), dataFile(paths, name))) {
            outcome.error = uiText(
                "msg_not_ours", "Data\\{0} already exists and was not installed by the mod browser", {name});
            return outcome;
        }
        adopted.push_back(name);
    }
    if (cancel.load(std::memory_order_acquire)) {
        outcome.cancelled = true;
        return outcome;
    }

    onStage("install");
    InstallRecord updated = record;
    DataChanges changes;
    // Staged files of an earlier pending replace that this install makes obsolete.
    std::vector<std::wstring> stalePending;
    const auto fail = [&](std::string error) {
        changes.rollBack();
        outcome.error = std::move(error);
        return outcome;
    };
    for (const std::string& name : plan.ba2Names) {
        const std::wstring source = extractDirectory + L"\\" + toWide(name);
        const std::wstring destination = dataFile(paths, name);
        // UnRAR and some ZIP tools carry the read-only attribute of the archived file along.
        clearReadOnly(source);
        bool staged = false;
        if (containsArchive(adopted, name)) {
            log(prefix(request) + "Data\\" + name + " is already the extracted file");
        } else if (!fileExists(destination)) {
            if (const DWORD code = putFile(source, destination); code != 0)
                return fail("Could not move " + name + " to Data (error " + std::to_string(code) + ")");
            changes.created.push_back(destination);
            log(prefix(request) + "moved " + name + " to Data");
        } else {
            DWORD code = 0;
            const ReplaceResult result = replaceDataFile(source, destination, changes, code);
            if (result == ReplaceResult::Failed)
                return fail("Could not replace Data\\" + name + " (error " + std::to_string(code) + ")");
            if (result == ReplaceResult::Replaced) {
                log(prefix(request) + "replaced Data\\" + name);
            } else {
                // The game has the old file open. Keep the new one until the next start.
                const std::wstring target = pendingFile(paths, name);
                if (!createDirectories(paths.pendingDirectory)) {
                    return fail("Could not replace Data\\" + name + " (error " + std::to_string(code) + ")");
                }
                if (const DWORD moveCode = moveFile(source, target); moveCode != 0) {
                    return fail("Could not replace Data\\" + name + " (error " + std::to_string(moveCode) + ")");
                }
                changes.staged.push_back(target);
                staged = true;
                outcome.stagedReplaces.push_back(name);
                log(prefix(request) + "Data\\" + name + " is in use (error " + std::to_string(code) +
                    "); the new file waits in ModsVault\\_pending for the next start");
            }
        }
        removePendingReplace(updated, name);
        if (staged)
            updated.pendingReplace.push_back(makePendingReplace(name));
        else
            stalePending.push_back(pendingFile(paths, name));
        removePendingRemoval(updated, request.modId, name);
    }

    // A file of the same upload chain (same file ID, or the same group ID) replaces the earlier install:
    // its archives that the new file lacks are obsolete. Another file of the mod (an optional file next
    // to the main file) adds to the archives of the mod.
    std::vector<std::string> obsolete;
    std::vector<std::string> archives = plan.ba2Names;
    if (const InstalledMod* earlier = findInstalled(record, request.modId)) {
        const bool replacesEarlier = earlier->fileId == request.fileId ||
            (earlier->groupId != 0 && earlier->groupId == request.groupId);
        if (replacesEarlier) {
            for (const std::string& name : earlier->archives) {
                if (!containsArchive(plan.ba2Names, name))
                    obsolete.push_back(name);
            }
        } else {
            archives = earlier->archives;
            for (const std::string& name : plan.ba2Names) {
                if (!containsArchive(archives, name))
                    archives.push_back(name);
            }
            log(prefix(request) + "keeps the " + std::to_string(earlier->archives.size()) +
                " archives of file " + std::to_string(earlier->fileId) + " of the same mod");
        }
    }
    const IniFileUpdate ini =
        updateArchiveListFile(paths.customIniPath, paths.customIniBackupPath, plan.ba2Names, obsolete);
    if (!ini.error.empty())
        return fail(ini.error);
    log(prefix(request) + "Fallout76Custom.ini: added " + std::to_string(ini.added.size()) + " (" +
        describeNames(ini.added) + "), removed " + std::to_string(ini.removed.size()) + " (" +
        describeNames(ini.removed) + ")");

    // The obsolete archives are listed as pending removals in the record that is saved first. Their
    // files are deleted only after that save, so a failed save leaves them in Data.
    for (const std::string& name : obsolete) {
        removePendingReplace(updated, name);
        addPendingRemoval(updated, request.modId, name);
    }
    InstalledMod entry;
    entry.modId = request.modId;
    entry.fileId = request.fileId;
    entry.version = request.version;
    entry.fileName = request.archiveFileName;
    entry.archives = std::move(archives);
    entry.installedAt = request.installedAt;
    entry.pendingRestart = true;
    entry.groupId = request.groupId;
    if (InstalledMod* existing = findInstalled(updated, request.modId))
        *existing = std::move(entry);
    else
        updated.installed.push_back(std::move(entry));

    if (!saveInstallRecord(paths.recordDirectory, paths.recordPath, updated)) {
        // Put the INI and Data back as far as possible so no unrecorded archive stays listed.
        const IniFileUpdate undo = updateArchiveListFile(
            paths.customIniPath, paths.customIniBackupPath, ini.removed, ini.added);
        return fail(uiText("msg_record_write", "Could not write the install record") +
            std::string{undo.error.empty() ? "" : "; Fallout76Custom.ini could not be restored"});
    }
    record = std::move(updated);
    outcome.archives = plan.ba2Names;

    changes.deletePreviousFiles();
    for (const std::wstring& path : stalePending)
        deleteDataFile(path);
    bool pendingRemovalsChanged = false;
    for (const std::string& name : obsolete) {
        // A staged new version of the obsolete archive would bring it back at the next start.
        deleteDataFile(pendingFile(paths, name));
        DWORD code = 0;
        if (deleteDataFile(dataFile(paths, name), &code)) {
            removePendingRemoval(record, request.modId, name);
            pendingRemovalsChanged = true;
            deleteSideFiles(dataFile(paths, name));
            log(prefix(request) + "deleted the old archive Data\\" + name);
        } else {
            log(prefix(request) + "Data\\" + name + " is in use (error " + std::to_string(code) +
                "); it is deleted at the next start");
        }
    }
    // If this save fails the record still lists the deleted files as pending removals; the next start
    // finds them missing and drops the entries.
    if (pendingRemovalsChanged && !saveInstallRecord(paths.recordDirectory, paths.recordPath, record))
        log(prefix(request) + "could not write the install record after deleting the old archives");
    return outcome;
}

UninstallOutcome uninstallMod(const InstallPaths& paths, InstallRecord& record, std::int64_t modId, const InstallLog& log)
{
    UninstallOutcome outcome;
    const InstalledMod* installed = findInstalled(record, modId);
    if (installed == nullptr) {
        outcome.error = uiText("msg_not_installed", "Mod {0} is not installed", {std::to_string(modId)});
        return outcome;
    }
    if (paths.dataDirectory.empty() || paths.customIniPath.empty()) {
        outcome.error = paths.dataDirectory.empty()
            ? uiText("msg_no_game_folder", "Could not find the game folder")
            : uiText("msg_no_documents", "Could not find the Documents folder");
        return outcome;
    }
    const std::vector<std::string> archives = installed->archives;
    const std::string where = "mod " + std::to_string(modId) + ": ";

    // First the record, with every archive as a pending removal, so a crash later leaves the files
    // to be deleted at the next start. The previous record is restored if the INI cannot be edited.
    InstallRecord updated = record;
    std::erase_if(updated.installed, [&](const InstalledMod& mod) { return mod.modId == modId; });
    for (const std::string& name : archives) {
        removePendingReplace(updated, name);
        addPendingRemoval(updated, modId, name);
    }
    if (!saveInstallRecord(paths.recordDirectory, paths.recordPath, updated)) {
        outcome.error = uiText("msg_record_write", "Could not write the install record");
        return outcome;
    }
    const IniFileUpdate ini = updateArchiveListFile(paths.customIniPath, paths.customIniBackupPath, {}, archives);
    if (!ini.error.empty()) {
        (void)saveInstallRecord(paths.recordDirectory, paths.recordPath, record);
        outcome.error = ini.error;
        return outcome;
    }
    outcome.removedFromIni = ini.removed;
    log(where + "Fallout76Custom.ini: removed " + std::to_string(ini.removed.size()) + " (" +
        describeNames(ini.removed) + ")");

    for (const std::string& name : archives) {
        deleteDataFile(pendingFile(paths, name));
        if (deleteDataFile(dataFile(paths, name))) {
            deleteSideFiles(dataFile(paths, name));
            removePendingRemoval(updated, modId, name);
            outcome.deleted.push_back(name);
        } else {
            outcome.pendingRemoval.push_back(name);
        }
    }
    log(where + "deleted " + std::to_string(outcome.deleted.size()) + " archives (" + describeNames(outcome.deleted) +
        "), pending removal " + std::to_string(outcome.pendingRemoval.size()) + " (" +
        describeNames(outcome.pendingRemoval) + ")");
    // The first record already lists every file as pending, so a failure here costs nothing: the
    // next start finds the deleted files missing and clears the entries.
    if (!saveInstallRecord(paths.recordDirectory, paths.recordPath, updated))
        outcome.error = uiText("msg_record_write", "Could not write the install record");
    record = std::move(updated);
    outcome.recordChanged = true;
    return outcome;
}

PendingWorkOutcome applyPendingFileWork(const InstallPaths& paths, InstallRecord& record, const InstallLog& log)
{
    PendingWorkOutcome outcome;
    if (paths.dataDirectory.empty())
        return outcome;

    // Files an install left behind when the game closed in the middle of it. Only archives named in the
    // record are looked at. A previous version whose replacement never arrived is put back; one whose
    // replacement is in place is deleted.
    for (const InstalledMod& mod : record.installed) {
        for (const std::string& name : mod.archives) {
            const std::wstring path = dataFile(paths, name);
            deleteDataFile(path + kTemporarySuffix);
            const std::wstring previous = path + kPreviousSuffix;
            if (!fileExists(previous))
                continue;
            if (!fileExists(path)) {
                if (MoveFileExW(previous.c_str(), path.c_str(), 0) != 0)
                    log("restored Data\\" + name + " from the .modbrowser-old file of an interrupted install");
                continue;
            }
            deleteDataFile(previous);
        }
    }
    for (const PendingRemoval& removal : record.pendingRemoval) {
        for (const std::string& name : removal.archives)
            deleteSideFiles(dataFile(paths, name));
    }

    for (PendingRemoval& removal : record.pendingRemoval) {
        std::vector<std::string> kept;
        for (const std::string& name : removal.archives) {
            // An archive that an installed mod lists again must stay.
            const bool installedAgain = std::any_of(record.installed.begin(), record.installed.end(),
                [&](const InstalledMod& mod) { return containsArchive(mod.archives, name); });
            DWORD code = 0;
            const bool deleted = !installedAgain && deleteDataFile(dataFile(paths, name), &code);
            if (installedAgain || deleted) {
                ++outcome.removalsDone;
                log("pending removal of mod " + std::to_string(removal.modId) + ": " +
                    (installedAgain ? "kept " : "deleted ") + "Data\\" + name);
            } else {
                kept.push_back(name);
                ++outcome.removalsKept;
                log("pending removal of mod " + std::to_string(removal.modId) + ": Data\\" + name +
                    " is still in use (error " + std::to_string(code) + ")");
            }
        }
        if (kept.size() != removal.archives.size())
            outcome.recordChanged = true;
        removal.archives = std::move(kept);
    }
    std::erase_if(record.pendingRemoval, [](const PendingRemoval& removal) { return removal.archives.empty(); });

    std::vector<PendingReplace> keptReplaces;
    for (const PendingReplace& replace : record.pendingReplace) {
        const std::string name = pendingReplaceName(replace);
        const std::wstring source = pendingFile(paths, name);
        if (!fileExists(source)) {
            ++outcome.replacesDone;
            log("pending replace of " + name + ": the staged file is gone; entry dropped");
            continue;
        }
        clearReadOnly(source);
        clearReadOnly(dataFile(paths, name));
        const DWORD code = moveFile(source, dataFile(paths, name));
        if (code == 0) {
            ++outcome.replacesDone;
            log("pending replace of " + name + ": swapped into Data");
        } else {
            keptReplaces.push_back(replace);
            ++outcome.replacesKept;
            log("pending replace of " + name + ": could not replace the Data file (error " +
                std::to_string(code) + (isInUseError(code) ? ", in use)" : ")"));
        }
    }
    if (keptReplaces.size() != record.pendingReplace.size())
        outcome.recordChanged = true;
    record.pendingReplace = std::move(keptReplaces);

    for (InstalledMod& mod : record.installed) {
        // A mod whose new archive is still waiting in ModsVault\_pending still needs a restart.
        const bool replaceWaiting = std::any_of(record.pendingReplace.begin(), record.pendingReplace.end(),
            [&](const PendingReplace& replace) { return containsArchive(mod.archives, pendingReplaceName(replace)); });
        if (mod.pendingRestart && !replaceWaiting) {
            mod.pendingRestart = false;
            outcome.recordChanged = true;
        }
    }
    if (outcome.recordChanged && !saveInstallRecord(paths.recordDirectory, paths.recordPath, record))
        log("could not write the install record after the pending work");
    return outcome;
}

}
