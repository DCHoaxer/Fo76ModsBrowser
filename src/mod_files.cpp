#include "mod_files.hpp"

#include "mod_page.hpp"
#include "ui_text.hpp"

#include "xscal/json.hpp"

#include <algorithm>
#include <charconv>
#include <memory>

namespace fallout76::modBrowser {
namespace {

constexpr char kGameId[] = "2590";

// Parses a GraphQL response and returns its "data" object. Returns null and sets the error for
// text that is not JSON, a GraphQL "errors" entry or a missing data object.
xscal::json::Value openData(std::string_view json, xscal::json::Document& doc, std::string& error)
{
    XScalJsonReadError readError{};
    doc = xscal::json::Document::parse(json, 0, &readError);
    if (!doc) {
        error = std::string{"Response is not valid JSON: "} + readError.message;
        return {};
    }
    const xscal::json::Value root = doc.root();
    if (!root.isObject()) {
        error = "Response is not a JSON object";
        return {};
    }
    const xscal::json::Value errors = root["errors"];
    if (errors && !errors.isNull()) {
        std::string message;
        if (errors.isArray() && errors.length() > 0) {
            const xscal::json::Value text = errors.at(0)["message"];
            if (text.isString())
                message.assign(text.getString());
        }
        error = "Nexus Mods: " + (message.empty() ? std::string{"unreadable errors entry"} : message);
        return {};
    }
    const xscal::json::Value data = root["data"];
    if (!data.isObject()) {
        error = "Response has no data object";
        return {};
    }
    return data;
}

void applyHttpStatus(int httpStatus, std::string& error)
{
    if (httpStatus != 200 && (error.empty() || error.starts_with("Response ")))
        error = uiText("msg_nexus_http", "Nexus Mods returned HTTP {0}", {std::to_string(httpStatus)});
}

std::int64_t readNumber(xscal::json::Value value)
{
    if (value.isInt())
        return value.getSint();
    if (value.isString()) {
        std::int64_t number = 0;
        const std::string_view text = value.getString();
        const auto parsed = std::from_chars(text.data(), text.data() + text.size(), number);
        if (parsed.ec == std::errc{} && parsed.ptr == text.data() + text.size())
            return number;
    }
    return 0;
}

std::string readString(xscal::json::Value value)
{
    return std::string{value.getString()};
}

bool readFile(xscal::json::Value node, ModFile& file)
{
    if (!node.isObject() || !node["fileId"].isInt())
        return false;
    file.fileId = node["fileId"].getSint();
    file.name = readString(node["name"]);
    file.category = readString(node["category"]);
    file.version = readString(node["version"]);
    file.uri = readString(node["uri"]);
    file.sizeBytes = std::max<std::int64_t>(0, readNumber(node["sizeInBytes"]));
    file.date = readNumber(node["date"]);
    file.groupId = readNumber(node["groupId"]);
    return true;
}

bool readFileArray(xscal::json::Value array, std::vector<ModFile>& files, std::string& error)
{
    if (!array.isArray()) {
        error = "modFiles is missing or not an array";
        return false;
    }
    std::size_t index = 0;
    for (xscal::json::Value node : array.items()) {
        ModFile file;
        if (!readFile(node, file)) {
            error = "modFiles entry " + std::to_string(index) + " has no fileId";
            files.clear();
            return false;
        }
        files.push_back(std::move(file));
        ++index;
    }
    return true;
}

int categoryRank(std::string_view category) noexcept
{
    if (category == "MAIN")
        return 0;
    if (category == "OPTIONAL")
        return 1;
    if (category == "UPDATE")
        return 2;
    return -1;
}

bool isPlainFileName(std::string_view uri) noexcept
{
    if (uri.empty() || uri.find_first_of("/\\") != std::string_view::npos)
        return false;
    const std::size_t dot = uri.rfind('.');
    return dot != std::string_view::npos && dot > 0 && dot + 1 < uri.size();
}

}

std::int64_t parseIsoUtc(std::string_view text)
{
    // "2026-10-17T12:00:00Z"; 0 for any other text.
    if (text.size() != 20 || text[4] != '-' || text[7] != '-' || text[10] != 'T' || text[13] != ':' ||
        text[16] != ':' || text[19] != 'Z')
        return 0;
    const auto number = [&](std::size_t start, std::size_t length, std::int64_t& value) {
        const auto parsed = std::from_chars(text.data() + start, text.data() + start + length, value);
        return parsed.ec == std::errc{} && parsed.ptr == text.data() + start + length;
    };
    std::int64_t year = 0;
    std::int64_t month = 0;
    std::int64_t day = 0;
    std::int64_t hour = 0;
    std::int64_t minute = 0;
    std::int64_t second = 0;
    if (!number(0, 4, year) || !number(5, 2, month) || !number(8, 2, day) || !number(11, 2, hour) ||
        !number(14, 2, minute) || !number(17, 2, second) || month < 1 || month > 12 || day < 1 || day > 31)
        return 0;
    // Days since 1970-01-01 (Howard Hinnant's days_from_civil).
    const std::int64_t y = month <= 2 ? year - 1 : year;
    const std::int64_t era = (y >= 0 ? y : y - 399) / 400;
    const std::int64_t yearOfEra = y - era * 400;
    const std::int64_t dayOfYear = (153 * (month > 2 ? month - 3 : month + 9) + 2) / 5 + day - 1;
    const std::int64_t dayOfEra = yearOfEra * 365 + yearOfEra / 4 - yearOfEra / 100 + dayOfYear;
    return (era * 146097 + dayOfEra - 719468) * 86400 + hour * 3600 + minute * 60 + second;
}

std::string buildModFilesRequestBody(std::int64_t modId)
{
    std::string query = "{ modFiles(gameId: \"";
    query += kGameId;
    query += "\", modId: \"" + std::to_string(modId) + "\") { fileId name category version sizeInBytes uri date groupId } }";
    std::string body = "{\"query\":";
    appendJsonString(body, query);
    body += '}';
    return body;
}

ModFileList readModFilesResponse(int httpStatus, std::string_view body, std::string_view networkError)
{
    ModFileList list;
    if (!networkError.empty()) {
        list.error = std::string{networkError};
        return list;
    }
    xscal::json::Document doc;
    const xscal::json::Value data = openData(body, doc, list.error);
    if (data)
        readFileArray(data["modFiles"], list.files, list.error);
    applyHttpStatus(httpStatus, list.error);
    if (!list.error.empty())
        list.files.clear();
    return list;
}

std::vector<ModFile> selectInstallableFiles(const std::vector<ModFile>& files)
{
    std::vector<ModFile> selected;
    for (const ModFile& file : files) {
        if (categoryRank(file.category) >= 0)
            selected.push_back(file);
    }
    std::stable_sort(selected.begin(), selected.end(), [](const ModFile& a, const ModFile& b) {
        const int rankA = categoryRank(a.category);
        const int rankB = categoryRank(b.category);
        if (rankA != rankB)
            return rankA < rankB;
        if (a.date != b.date)
            return a.date > b.date;
        return a.fileId > b.fileId;
    });
    return selected;
}

std::string fileNameFromUri(std::string_view uri)
{
    return isPlainFileName(uri) ? std::string{uri} : std::string{};
}

std::string writeModFilesJson(std::int64_t modId, bool canDownload, const std::vector<ModFile>& files,
    std::string_view error)
{
    std::string json = "{\"modId\":" + std::to_string(modId);
    json += canDownload ? ",\"canDownload\":true" : ",\"canDownload\":false";
    json += ",\"files\":[";
    for (std::size_t i = 0; i < files.size(); ++i) {
        const ModFile& file = files[i];
        if (i > 0)
            json += ',';
        json += "{\"fileId\":" + std::to_string(file.fileId) + ",\"name\":";
        appendJsonString(json, file.name);
        json += ",\"version\":";
        appendJsonString(json, file.version);
        json += ",\"category\":";
        appendJsonString(json, file.category);
        json += ",\"sizeBytes\":" + std::to_string(file.sizeBytes) + ",\"fileName\":";
        appendJsonString(json, fileNameFromUri(file.uri));
        json += '}';
    }
    json += "],\"error\":";
    appendJsonString(json, error);
    json += '}';
    return json;
}

std::string buildUpdateCheckRequestBody(const std::vector<std::int64_t>& modIds)
{
    std::string query = "{";
    for (const std::int64_t modId : modIds) {
        const std::string id = std::to_string(modId);
        query += " m" + id + ": modFiles(gameId: \"" + kGameId + "\", modId: \"" + id +
            "\") { fileId category date groupId }";
    }
    query += " }";
    std::string body = "{\"query\":";
    appendJsonString(body, query);
    body += '}';
    return body;
}

UpdateCheckResult readUpdateCheckResponse(int httpStatus, std::string_view body, std::string_view networkError)
{
    UpdateCheckResult result;
    if (!networkError.empty()) {
        result.error = std::string{networkError};
        return result;
    }
    xscal::json::Document doc;
    const xscal::json::Value data = openData(body, doc, result.error);
    if (data) {
        for (auto [alias, value] : data.members()) {
            std::int64_t modId = 0;
            if (alias.size() < 2 || alias.front() != 'm' ||
                std::from_chars(alias.data() + 1, alias.data() + alias.size(), modId).ec != std::errc{})
                continue;
            std::vector<ModFile> files;
            // A mod that Nexus Mods does not know comes back as an empty array or null.
            if (!value.isNull() && !readFileArray(value, files, result.error))
                break;
            result.filesByMod[modId] = std::move(files);
        }
    }
    applyHttpStatus(httpStatus, result.error);
    if (!result.error.empty())
        result.filesByMod.clear();
    return result;
}

bool isUpdateAvailable(std::int64_t installedFileId, const std::vector<ModFile>& files)
{
    return isUpdateAvailable(installedFileId, 0, 0, files);
}

bool isUpdateAvailable(std::int64_t installedFileId, std::int64_t installedGroupId,
    std::int64_t installedAtUnix, const std::vector<ModFile>& files)
{
    const auto installed = std::find_if(files.begin(), files.end(),
        [&](const ModFile& file) { return file.fileId == installedFileId; });
    if (installed == files.end()) {
        // The installed file was archived or removed. Its replacement is a MAIN or UPDATE file of the
        // same upload chain, or a MAIN file uploaded after the install.
        for (const ModFile& file : files) {
            if (file.category != "MAIN" && file.category != "UPDATE")
                continue;
            if (installedGroupId != 0 && file.groupId == installedGroupId)
                return true;
            if (file.category == "MAIN" && installedAtUnix != 0 && file.date > installedAtUnix)
                return true;
        }
        return false;
    }
    const std::int64_t groupId = installed->groupId != 0 ? installed->groupId : installedGroupId;
    for (const ModFile& file : files) {
        if (file.category != "MAIN" && file.category != "UPDATE")
            continue;
        if (groupId != 0) {
            if (file.groupId == groupId && file.fileId > installed->fileId)
                return true;
        } else if (file.category == "MAIN" && installed->date != 0 && file.date > installed->date) {
            return true;
        }
    }
    return false;
}

bool isUpdateAvailable(const InstalledMod& installed, const std::vector<ModFile>& files)
{
    return isUpdateAvailable(installed.fileId, installed.groupId, parseIsoUtc(installed.installedAt), files);
}

}
