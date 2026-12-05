#include "install_record.hpp"

#include "file_io.hpp"
#include "mod_page.hpp"

#include "xscal/json.hpp"

#include <Windows.h>

#include <algorithm>
#include <memory>

namespace fallout76::modBrowser {
namespace {

constexpr std::string_view kPendingFolder = "ModsVault\\_pending\\";
constexpr std::string_view kDataFolder = "Data\\";

char lowerAscii(char c) noexcept
{
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
}

std::string readString(xscal::json::Value object, std::string_view key)
{
    return std::string{object[key].getString()};
}

// Reads an array of archive names. Returns false when it is not an array of safe names.
bool readArchiveNames(xscal::json::Value array, std::vector<std::string>& names)
{
    if (!array.isArray())
        return false;
    for (xscal::json::Value item : array.items()) {
        if (!item.isString())
            return false;
        std::string name{item.getString()};
        if (!isRecordableArchiveName(name))
            return false;
        if (!containsArchive(names, name))
            names.push_back(std::move(name));
    }
    return true;
}

void appendNames(std::string& json, const std::vector<std::string>& names)
{
    json += '[';
    for (std::size_t i = 0; i < names.size(); ++i) {
        if (i > 0)
            json += ',';
        appendJsonString(json, names[i]);
    }
    json += ']';
}

}

bool isRecordableArchiveName(std::string_view name) noexcept
{
    if (name.size() <= 4 || name == "." || name == "..")
        return false;
    for (const char c : name) {
        const unsigned char byte = static_cast<unsigned char>(c);
        if (byte < 0x20 || byte == 0x7F || std::string_view{"<>:\"/\\|?*"}.find(c) != std::string_view::npos)
            return false;
    }
    constexpr std::string_view kGamePrefix = "seventysix";
    if (name.size() >= kGamePrefix.size()) {
        bool isGameArchive = true;
        for (std::size_t i = 0; i < kGamePrefix.size(); ++i) {
            if (lowerAscii(name[i]) != kGamePrefix[i]) {
                isGameArchive = false;
                break;
            }
        }
        if (isGameArchive)
            return false;
    }
    const std::string_view extension = name.substr(name.size() - 4);
    return lowerAscii(extension[0]) == '.' && lowerAscii(extension[1]) == 'b' &&
        lowerAscii(extension[2]) == 'a' && extension[3] == '2';
}

bool equalsArchiveName(std::string_view a, std::string_view b) noexcept
{
    if (a.size() != b.size())
        return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (lowerAscii(a[i]) != lowerAscii(b[i]))
            return false;
    }
    return true;
}

bool containsArchive(const std::vector<std::string>& archives, std::string_view name) noexcept
{
    return std::any_of(archives.begin(), archives.end(),
        [&](const std::string& archive) { return equalsArchiveName(archive, name); });
}

PendingReplace makePendingReplace(std::string_view archiveName)
{
    return PendingReplace{std::string{kPendingFolder} + std::string{archiveName},
        std::string{kDataFolder} + std::string{archiveName}};
}

std::string pendingReplaceName(const PendingReplace& replace)
{
    if (!replace.from.starts_with(kPendingFolder) || !replace.to.starts_with(kDataFolder))
        return {};
    const std::string name = replace.from.substr(kPendingFolder.size());
    if (!isRecordableArchiveName(name) || replace.to.substr(kDataFolder.size()) != name)
        return {};
    return name;
}

InstallRecordParse parseInstallRecord(std::string_view json)
{
    InstallRecordParse parse;
    XScalJsonReadError readError{};
    const xscal::json::Document doc = xscal::json::Document::parse(json, 0, &readError);
    if (!doc) {
        parse.error = std::string{"The install record is not valid JSON: "} + readError.message;
        return parse;
    }
    const xscal::json::Value root = doc.root();
    if (!root.isObject()) {
        parse.error = "The install record is not a JSON object";
        return parse;
    }
    const xscal::json::Value version = root["version"];
    if (!version.isInt() || version.getSint() != 1) {
        parse.error = "The install record has an unknown format version";
        return parse;
    }

    const xscal::json::Value installed = root["installed"];
    if (installed.isArray()) {
        for (xscal::json::Value item : installed.items()) {
            InstalledMod mod;
            const xscal::json::Value modId = item["modId"];
            const xscal::json::Value fileId = item["fileId"];
            if (!item.isObject() || !modId.isInt() || !fileId.isInt() ||
                modId.getSint() <= 0 || !readArchiveNames(item["archives"], mod.archives) ||
                mod.archives.empty() || findInstalled(parse.record, modId.getSint()) != nullptr) {
                ++parse.skippedEntries;
                continue;
            }
            mod.modId = modId.getSint();
            mod.fileId = fileId.getSint();
            mod.version = readString(item, "version");
            mod.fileName = readString(item, "fileName");
            mod.installedAt = readString(item, "installedAt");
            mod.pendingRestart = item["pendingRestart"].getBool();
            const xscal::json::Value groupId = item["groupId"];
            mod.groupId = groupId.isInt() ? groupId.getSint() : 0;
            parse.record.installed.push_back(std::move(mod));
        }
    }
    const xscal::json::Value removals = root["pendingRemoval"];
    if (removals.isArray()) {
        for (xscal::json::Value item : removals.items()) {
            PendingRemoval removal;
            const xscal::json::Value modId = item["modId"];
            if (!item.isObject() || !modId.isInt() ||
                !readArchiveNames(item["archives"], removal.archives) || removal.archives.empty()) {
                ++parse.skippedEntries;
                continue;
            }
            removal.modId = modId.getSint();
            parse.record.pendingRemoval.push_back(std::move(removal));
        }
    }
    const xscal::json::Value replaces = root["pendingReplace"];
    if (replaces.isArray()) {
        for (xscal::json::Value item : replaces.items()) {
            PendingReplace replace{readString(item, "from"), readString(item, "to")};
            if (pendingReplaceName(replace).empty()) {
                ++parse.skippedEntries;
                continue;
            }
            parse.record.pendingReplace.push_back(std::move(replace));
        }
    }
    return parse;
}

std::string writeInstallRecord(const InstallRecord& record)
{
    std::string json = "{\"version\":1,\"installed\":[";
    for (std::size_t i = 0; i < record.installed.size(); ++i) {
        const InstalledMod& mod = record.installed[i];
        if (i > 0)
            json += ',';
        json += "{\"modId\":" + std::to_string(mod.modId) + ",\"fileId\":" + std::to_string(mod.fileId) +
            ",\"version\":";
        appendJsonString(json, mod.version);
        json += ",\"fileName\":";
        appendJsonString(json, mod.fileName);
        json += ",\"archives\":";
        appendNames(json, mod.archives);
        json += ",\"installedAt\":";
        appendJsonString(json, mod.installedAt);
        json += mod.pendingRestart ? ",\"pendingRestart\":true" : ",\"pendingRestart\":false";
        json += ",\"groupId\":" + std::to_string(mod.groupId) + "}";
    }
    json += "],\"pendingRemoval\":[";
    for (std::size_t i = 0; i < record.pendingRemoval.size(); ++i) {
        if (i > 0)
            json += ',';
        json += "{\"modId\":" + std::to_string(record.pendingRemoval[i].modId) + ",\"archives\":";
        appendNames(json, record.pendingRemoval[i].archives);
        json += '}';
    }
    json += "],\"pendingReplace\":[";
    for (std::size_t i = 0; i < record.pendingReplace.size(); ++i) {
        if (i > 0)
            json += ',';
        json += "{\"from\":";
        appendJsonString(json, record.pendingReplace[i].from);
        json += ",\"to\":";
        appendJsonString(json, record.pendingReplace[i].to);
        json += '}';
    }
    json += "]}";
    return json;
}

InstalledMod* findInstalled(InstallRecord& record, std::int64_t modId) noexcept
{
    const auto found = std::find_if(record.installed.begin(), record.installed.end(),
        [&](const InstalledMod& mod) { return mod.modId == modId; });
    return found == record.installed.end() ? nullptr : &*found;
}

const InstalledMod* findInstalled(const InstallRecord& record, std::int64_t modId) noexcept
{
    const auto found = std::find_if(record.installed.begin(), record.installed.end(),
        [&](const InstalledMod& mod) { return mod.modId == modId; });
    return found == record.installed.end() ? nullptr : &*found;
}

std::int64_t findArchiveOwner(const InstallRecord& record, std::string_view name, std::int64_t exceptModId) noexcept
{
    for (const InstalledMod& mod : record.installed) {
        if (mod.modId != exceptModId && containsArchive(mod.archives, name))
            return mod.modId;
    }
    for (const PendingRemoval& removal : record.pendingRemoval) {
        if (removal.modId != exceptModId && containsArchive(removal.archives, name))
            return removal.modId;
    }
    return 0;
}

std::string writeInstallStateJson(const InstallRecord& record, const std::set<std::int64_t>& updateAvailable)
{
    std::string json = "{\"installed\":[";
    for (std::size_t i = 0; i < record.installed.size(); ++i) {
        const InstalledMod& mod = record.installed[i];
        if (i > 0)
            json += ',';
        json += "{\"modId\":" + std::to_string(mod.modId) + ",\"fileId\":" + std::to_string(mod.fileId) +
            ",\"version\":";
        appendJsonString(json, mod.version);
        json += ",\"archives\":";
        appendNames(json, mod.archives);
        json += mod.pendingRestart ? ",\"pendingRestart\":true" : ",\"pendingRestart\":false";
        json += updateAvailable.count(mod.modId) != 0 ? ",\"updateAvailable\":true}" : ",\"updateAvailable\":false}";
    }
    json += "],\"pendingRemoval\":[";
    bool first = true;
    for (const PendingRemoval& removal : record.pendingRemoval) {
        if (findInstalled(record, removal.modId) != nullptr)
            continue;
        if (!first)
            json += ',';
        first = false;
        json += std::to_string(removal.modId);
    }
    json += "]}";
    return json;
}

std::vector<std::int64_t> listRecordedModIds(const InstallRecord& record)
{
    std::vector<std::int64_t> ids;
    for (const InstalledMod& mod : record.installed)
        ids.push_back(mod.modId);
    for (const PendingRemoval& removal : record.pendingRemoval) {
        if (std::find(ids.begin(), ids.end(), removal.modId) == ids.end())
            ids.push_back(removal.modId);
    }
    return ids;
}

InstallRecordParse loadInstallRecord(const std::wstring& path)
{
    InstallRecordParse parse;
    if (!fileExists(path))
        return parse;
    // The file can be open in another process for a moment (a backup tool, a virus scanner). Only a
    // file that was read and does not parse is renamed; one that cannot be read stays in place.
    constexpr int kReadAttempts = 5;
    constexpr DWORD kReadRetryMs = 100;
    const std::int64_t size = fileSize(path);
    std::string text;
    bool read = false;
    if (size > static_cast<std::int64_t>(kMaxRecordBytes)) {
        parse.error = "The install record is larger than " + std::to_string(kMaxRecordBytes) + " bytes";
    } else {
        for (int attempt = 0; attempt < kReadAttempts && !read; ++attempt) {
            if (attempt > 0)
                Sleep(kReadRetryMs);
            read = readFileBytes(path, kMaxRecordBytes, text);
        }
        if (!read) {
            parse.error = "The install record cannot be read";
            InstallRecordParse empty;
            empty.error = parse.error;
            empty.unreadable = true;
            return empty;
        }
        parse = parseInstallRecord(text);
        if (parse.error.empty())
            return parse;
    }
    // Keep the unparseable file for the user and start with an empty record.
    MoveFileExW(path.c_str(), (path + L".bad").c_str(), MOVEFILE_REPLACE_EXISTING);
    InstallRecordParse empty;
    empty.error = parse.error;
    return empty;
}

bool saveInstallRecord(const std::wstring& directory, const std::wstring& path, const InstallRecord& record)
{
    const std::string json = writeInstallRecord(record);
    if (json.size() > kMaxRecordBytes || !createDirectories(directory))
        return false;
    return writeFileViaTemp(path, json);
}

}
