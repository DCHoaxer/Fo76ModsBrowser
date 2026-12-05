#include "download_link.hpp"

#include "file_io.hpp"
#include "ui_text.hpp"

#include "xscal/json.hpp"

#include <memory>

namespace fallout76::modBrowser {
namespace {

constexpr std::size_t kMaxFileNameBytes = 150;
constexpr std::size_t kMaxExtensionBytes = 16;

char lowerAscii(char c) noexcept
{
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
}

bool isHostCharacter(char c) noexcept
{
    return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '.';
}

bool endsWith(std::string_view text, std::string_view suffix) noexcept
{
    return text.size() >= suffix.size() && text.substr(text.size() - suffix.size()) == suffix;
}

int hexValue(char c) noexcept
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return -1;
}

std::string percentDecode(std::string_view text)
{
    std::string decoded;
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '%' && i + 2 < text.size() && hexValue(text[i + 1]) >= 0 &&
            hexValue(text[i + 2]) >= 0) {
            decoded += static_cast<char>(hexValue(text[i + 1]) * 16 + hexValue(text[i + 2]));
            i += 2;
        } else {
            decoded += text[i];
        }
    }
    return decoded;
}

bool isDeviceName(std::string_view name)
{
    std::string stem;
    for (const char c : name.substr(0, name.find('.')))
        stem += lowerAscii(c);
    static const char* const devices[] = {"con", "prn", "aux", "nul", "com1", "com2", "com3", "com4",
        "com5", "com6", "com7", "com8", "com9", "lpt1", "lpt2", "lpt3", "lpt4", "lpt5", "lpt6", "lpt7",
        "lpt8", "lpt9"};
    for (const char* device : devices) {
        if (stem == device)
            return true;
    }
    return false;
}

bool isContinuationByte(char c) noexcept
{
    return (static_cast<unsigned char>(c) & 0xC0) == 0x80;
}

}

RestRequest buildDownloadLinkRequest(std::int64_t modId, std::int64_t fileId)
{
    RestRequest request;
    request.method = RestMethod::Get;
    request.target = "/v1/games/fallout76/mods/" + std::to_string(modId) + "/files/" +
        std::to_string(fileId) + "/download_link.json";
    return request;
}

bool isAllowedDownloadHost(std::string_view host) noexcept
{
    if (host.empty() || host.front() == '.')
        return false;
    for (const char c : host) {
        if (!isHostCharacter(c))
            return false;
    }
    for (const std::string_view suffix : {std::string_view{".nexusmods.com"}, std::string_view{".nexus-cdn.com"}}) {
        if (host.size() > suffix.size() && endsWith(host, suffix))
            return true;
    }
    return false;
}

bool parseDownloadUrl(std::string_view url, std::string& host, std::string& target)
{
    constexpr std::string_view kScheme = "https://";
    if (url.size() < kScheme.size())
        return false;
    for (std::size_t i = 0; i < kScheme.size(); ++i) {
        if (lowerAscii(url[i]) != kScheme[i])
            return false;
    }

    std::string escaped;
    escaped.reserve(url.size());
    for (const char c : url) {
        const unsigned char byte = static_cast<unsigned char>(c);
        if (c == ' ')
            escaped += "%20";
        else if (byte < 0x20 || byte >= 0x7F || c == '\\')
            return false;
        else
            escaped += c;
    }

    std::string_view rest = std::string_view{escaped}.substr(kScheme.size());
    const std::size_t authorityEnd = rest.find_first_of("/?#");
    std::string_view authority = rest.substr(0, authorityEnd);
    std::string_view afterAuthority =
        authorityEnd == std::string_view::npos ? std::string_view{} : rest.substr(authorityEnd);

    if (authority.find('@') != std::string_view::npos)
        return false;
    const std::size_t colon = authority.find(':');
    if (colon != std::string_view::npos) {
        if (authority.substr(colon + 1) != "443")
            return false;
        authority = authority.substr(0, colon);
    }
    std::string lowered;
    for (const char c : authority)
        lowered += lowerAscii(c);
    if (!isAllowedDownloadHost(lowered))
        return false;

    const std::size_t fragment = afterAuthority.find('#');
    if (fragment != std::string_view::npos)
        afterAuthority = afterAuthority.substr(0, fragment);
    host = std::move(lowered);
    target = afterAuthority.empty() || afterAuthority.front() != '/'
        ? "/" + std::string{afterAuthority}
        : std::string{afterAuthority};
    return true;
}

DownloadLink readDownloadLinkResponse(const RestResponse& response)
{
    DownloadLink link;
    if (response.networkError.empty() && response.httpStatus == 403) {
        link.error = uiText("msg_premium_needed", "Nexus Premium is needed to download in game");
        return link;
    }
    if (!response.networkError.empty() || response.httpStatus != 200) {
        link.error = mapRestError(response);
        return link;
    }

    XScalJsonReadError readError{};
    const xscal::json::Document doc = xscal::json::Document::parse(response.body, 0, &readError);
    if (!doc) {
        link.error = std::string{"Download link response is not valid JSON: "} + readError.message;
        return link;
    }
    const xscal::json::Value root = doc.root();
    if (!root.isArray() || root.length() == 0) {
        link.error = uiText("msg_no_download_link", "Nexus Mods returned no download link");
        return link;
    }
    const xscal::json::Value uri = root.at(0)["URI"];
    if (!uri.isString()) {
        link.error = "The first download link has no URI";
        return link;
    }
    std::string host;
    std::string target;
    const std::string_view text = uri.getString();
    if (!parseDownloadUrl(text, host, target)) {
        link.error = "The download link is not an https URL on a nexusmods.com or nexus-cdn.com host";
        return link;
    }
    link.url.assign(text);
    link.host = std::move(host);
    return link;
}

std::string resolveRedirectLocation(std::string_view location, std::string_view currentHost)
{
    if (location.empty() || location[0] != '/' || (location.size() > 1 && location[1] == '/'))
        return std::string{location};
    std::string url = "https://";
    url += currentHost;
    url += location;
    return url;
}

std::string sanitizeFileName(std::string_view name)
{
    std::string cleaned;
    cleaned.reserve(name.size());
    for (const char c : name) {
        const unsigned char byte = static_cast<unsigned char>(c);
        if (byte < 0x20 || byte == 0x7F || std::string_view{"<>:\"/\\|?*"}.find(c) != std::string_view::npos)
            cleaned += '_';
        else
            cleaned += c;
    }
    while (!cleaned.empty() && (cleaned.back() == '.' || cleaned.back() == ' '))
        cleaned.pop_back();
    std::size_t start = 0;
    while (start < cleaned.size() && cleaned[start] == ' ')
        ++start;
    cleaned.erase(0, start);
    if (cleaned.empty())
        return {};
    if (isDeviceName(cleaned))
        cleaned.insert(cleaned.begin(), '_');

    if (cleaned.size() > kMaxFileNameBytes) {
        std::string extension;
        const std::size_t dot = cleaned.rfind('.');
        if (dot != std::string::npos && cleaned.size() - dot <= kMaxExtensionBytes)
            extension = cleaned.substr(dot);
        std::size_t stemLength = kMaxFileNameBytes - extension.size();
        while (stemLength > 0 && isContinuationByte(cleaned[stemLength]))
            --stemLength;
        cleaned = cleaned.substr(0, stemLength) + extension;
        while (!cleaned.empty() && cleaned.back() == ' ')
            cleaned.pop_back();
    }
    return cleaned;
}

std::string fileNameFromTarget(std::string_view target)
{
    const std::size_t queryStart = target.find('?');
    std::string_view path = target.substr(0, queryStart);
    const std::size_t slash = path.rfind('/');
    if (slash != std::string_view::npos)
        path.remove_prefix(slash + 1);
    const std::string decoded = percentDecode(path);
    if (toWide(decoded).empty())
        return {};
    return sanitizeFileName(decoded);
}

}
