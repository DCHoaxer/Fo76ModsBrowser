#pragma once

#include "account_client.hpp"

#include <cstdint>
#include <string>
#include <string_view>

namespace fallout76::modBrowser {

// GET /v1/games/fallout76/mods/{modId}/files/{fileId}/download_link.json
[[nodiscard]] RestRequest buildDownloadLinkRequest(std::int64_t modId, std::int64_t fileId);

// Whether a download may come from this host: lower case, ending in ".nexusmods.com" or
// ".nexus-cdn.com" with at least one label before the suffix. Nexus Mods serves premium downloads
// from hosts such as supporter-files.nexus-cdn.com and cf-files.nexusmods.com.
[[nodiscard]] bool isAllowedDownloadHost(std::string_view host) noexcept;

// Splits an absolute URL into host (lower case) and the path with query, the part after the host.
// Accepts only https on port 443 without credentials on an allowed host. Spaces are turned into
// %20; other characters outside printable ASCII, and backslashes, are refused. A fragment is cut off.
[[nodiscard]] bool parseDownloadUrl(std::string_view url, std::string& host, std::string& target);

// Turns the Location header of a redirect into an absolute URL. A location that starts with a
// single "/" is a path on the same host and becomes "https://<currentHost><location>". Anything
// else, including "//host/path", is returned unchanged for parseDownloadUrl() to accept or refuse.
[[nodiscard]] std::string resolveRedirectLocation(std::string_view location, std::string_view currentHost);

struct DownloadLink final {
    // Empty when the response held no usable link.
    std::string url;
    // Short name of the CDN, for the log; not a secret.
    std::string host;
    std::string error;
};

// Reads the response to buildDownloadLinkRequest(): an array of {"name","short_name","URI"} with the
// preferred server first. Takes the first entry. HTTP 403 gives "Nexus Premium is needed to download
// in game". Other failures use mapRestError(). A link that parseDownloadUrl() refuses is an error.
// The error text never holds the link, which carries a download token.
[[nodiscard]] DownloadLink readDownloadLinkResponse(const RestResponse& response);

// Makes a Windows file name out of text from Nexus Mods: path separators, ':', '*', '?', '"', '<', '>',
// '|' and control characters become '_'; trailing dots and spaces are cut; a Windows device name gets
// a '_' in front; the result is cut to 150 bytes (the extension is kept). Returns an empty string
// when nothing usable is left.
[[nodiscard]] std::string sanitizeFileName(std::string_view name);

// The last path segment of a download target (before '?'), percent-decoded and sanitized. Empty
// when the target has no usable file name.
[[nodiscard]] std::string fileNameFromTarget(std::string_view target);

}
