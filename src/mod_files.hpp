#pragma once

#include "install_record.hpp"

#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace fallout76::modBrowser {

// One file of a mod as the GraphQL modFiles query returns it.
struct ModFile final {
    std::int64_t fileId{};
    std::string name;
    // "MAIN", "OPTIONAL", "UPDATE", "MISCELLANEOUS", "ARCHIVED", "REMOVED", ...
    std::string category;
    std::string version;
    // 0 when Nexus Mods sends no size or 0.
    std::int64_t sizeBytes{};
    // Unix time of the upload; 0 when absent.
    std::int64_t date{};
    // Files of one upload chain share a group ID; 0 when absent.
    std::int64_t groupId{};
    // The file name or storage path Nexus Mods keeps for the file. Newer files have a hashed path
    // without an extension.
    std::string uri;
};

struct ModFileList final {
    std::vector<ModFile> files;
    // Empty when the response was read without a problem.
    std::string error;
};

// {"query":"...modFiles(gameId: \"2590\", modId: \"<id>\") { fileId name category version
// sizeInBytes uri date groupId }"}. Anonymous requests work.
[[nodiscard]] std::string buildModFilesRequestBody(std::int64_t modId);

// Reads data.modFiles. sizeInBytes is a string in the response and is read from a string or a
// number. A response with a GraphQL "errors" entry, a network error or an HTTP status other than 200
// gives the error text.
[[nodiscard]] ModFileList readModFilesResponse(
    int httpStatus, std::string_view body, std::string_view networkError);

// The files the window may offer: MAIN, then OPTIONAL, then UPDATE; newest upload first inside a
// category (by date, then by file ID).
[[nodiscard]] std::vector<ModFile> selectInstallableFiles(const std::vector<ModFile>& files);

// A file name for the window: the uri when it is a plain file name with an extension (as for old
// uploads, "SFE-287-0-0-116-1555240851.zip"), otherwise an empty string.
[[nodiscard]] std::string fileNameFromUri(std::string_view uri);

// The JSON for ModBrowser.swf setModFiles():
// {"modId":287,"canDownload":true,"files":[{"fileId":1,"name":"SFE","version":"0.0.116",
// "category":"MAIN","sizeBytes":1450579,"fileName":"SFE-287-0-0-116.zip"}],"error":""}
[[nodiscard]] std::string writeModFilesJson(std::int64_t modId, bool canDownload,
    const std::vector<ModFile>& files, std::string_view error);

// One request for the files of several mods: an alias per mod ("m<modId>"), each a modFiles field
// with fileId, category, date and groupId. This is one HTTP request for the update check.
[[nodiscard]] std::string buildUpdateCheckRequestBody(const std::vector<std::int64_t>& modIds);

struct UpdateCheckResult final {
    // The files of each requested mod; a mod Nexus Mods does not know has an empty list.
    std::map<std::int64_t, std::vector<ModFile>> filesByMod;
    std::string error;
};

[[nodiscard]] UpdateCheckResult readUpdateCheckResponse(
    int httpStatus, std::string_view body, std::string_view networkError);

// True when the mod has a newer file in the chain of the installed one: a MAIN or UPDATE file with the
// same group ID and a higher file ID. When the installed file has no group ID, a MAIN file
// uploaded after it (by date) counts instead. When the installed file is not in the list at all,
// there is no update.
[[nodiscard]] bool isUpdateAvailable(std::int64_t installedFileId, const std::vector<ModFile>& files);

// The same, with what the install record knows about the installed file. When the installed file is
// no longer in the list (archived or removed), an update is available if a MAIN or UPDATE file has the
// installed group ID (when it is not 0), or a MAIN file was uploaded after installedAtUnix (when it is not
// 0). Otherwise as above, using the group ID from the list or, if that is 0, the installed one.
[[nodiscard]] bool isUpdateAvailable(std::int64_t installedFileId, std::int64_t installedGroupId,
    std::int64_t installedAtUnix, const std::vector<ModFile>& files);

// Same as the call above with the file ID, group ID and install time ("installedAt", ISO 8601 UTC;
// an unreadable time counts as unknown) of an install record entry.
[[nodiscard]] bool isUpdateAvailable(const InstalledMod& installed, const std::vector<ModFile>& files);

// Seconds since 1970-01-01 UTC of "2026-10-17T12:00:00Z"; 0 for any other text.
[[nodiscard]] std::int64_t parseIsoUtc(std::string_view text);

}
