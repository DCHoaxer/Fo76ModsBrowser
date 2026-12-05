#include "oauth.hpp"

#include "mod_page.hpp"
#include "ui_text.hpp"

#include "xscal/json.hpp"

#include <Windows.h>
#include <bcrypt.h>

#include <memory>

namespace fallout76::modBrowser {
namespace {

constexpr std::size_t kMaxErrorCharacters = 200;

std::string readString(xscal::json::Value object, std::string_view key)
{
    return std::string{object[key].getString()};
}

// Nexus Mods sends numbers; a string holding digits is accepted as well.
std::int64_t readInteger(xscal::json::Value object, std::string_view key)
{
    const xscal::json::Value value = object[key];
    if (value.isInt())
        return value.getSint();
    if (value.isReal())
        return static_cast<std::int64_t>(value.getReal());
    if (value.isString()) {
        std::int64_t number = 0;
        const char* text = value.getCString();
        if (*text == '\0')
            return 0;
        for (; *text != '\0'; ++text) {
            if (*text < '0' || *text > '9')
                return 0;
            number = number * 10 + (*text - '0');
        }
        return number;
    }
    return 0;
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
    std::string output;
    output.reserve(text.size());
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        if (c == '+') {
            output += ' ';
        } else if (c == '%' && i + 2 < text.size() && hexValue(text[i + 1]) >= 0 && hexValue(text[i + 2]) >= 0) {
            output += static_cast<char>(hexValue(text[i + 1]) * 16 + hexValue(text[i + 2]));
            i += 2;
        } else {
            output += c;
        }
    }
    return output;
}

std::string cutErrorText(std::string text)
{
    if (text.size() > kMaxErrorCharacters)
        text.resize(kMaxErrorCharacters);
    return text;
}

}

std::string encodeBase64Url(std::string_view bytes)
{
    static constexpr char kAlphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    std::string output;
    output.reserve((bytes.size() + 2) / 3 * 4);
    std::size_t i = 0;
    for (; i + 3 <= bytes.size(); i += 3) {
        const auto value = static_cast<std::uint32_t>(static_cast<unsigned char>(bytes[i]) << 16 |
            static_cast<unsigned char>(bytes[i + 1]) << 8 | static_cast<unsigned char>(bytes[i + 2]));
        output += kAlphabet[value >> 18 & 63];
        output += kAlphabet[value >> 12 & 63];
        output += kAlphabet[value >> 6 & 63];
        output += kAlphabet[value & 63];
    }
    const std::size_t rest = bytes.size() - i;
    if (rest == 1) {
        const auto value = static_cast<std::uint32_t>(static_cast<unsigned char>(bytes[i]) << 16);
        output += kAlphabet[value >> 18 & 63];
        output += kAlphabet[value >> 12 & 63];
    } else if (rest == 2) {
        const auto value = static_cast<std::uint32_t>(
            static_cast<unsigned char>(bytes[i]) << 16 | static_cast<unsigned char>(bytes[i + 1]) << 8);
        output += kAlphabet[value >> 18 & 63];
        output += kAlphabet[value >> 12 & 63];
        output += kAlphabet[value >> 6 & 63];
    }
    return output;
}

std::string sha256(std::string_view bytes)
{
    std::string digest(32, '\0');
    const NTSTATUS status = BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0,
        reinterpret_cast<PUCHAR>(const_cast<char*>(bytes.data())), static_cast<ULONG>(bytes.size()),
        reinterpret_cast<PUCHAR>(digest.data()), static_cast<ULONG>(digest.size()));
    if (!BCRYPT_SUCCESS(status))
        return {};
    return digest;
}

std::string randomBytes(std::size_t count)
{
    std::string bytes(count, '\0');
    const NTSTATUS status = BCryptGenRandom(nullptr, reinterpret_cast<PUCHAR>(bytes.data()),
        static_cast<ULONG>(bytes.size()), BCRYPT_USE_SYSTEM_PREFERRED_RNG);
    if (!BCRYPT_SUCCESS(status))
        return {};
    return bytes;
}

PkceValues makePkceValues(std::string_view verifierBytes, std::string_view stateBytes)
{
    PkceValues pkce;
    pkce.verifier = encodeBase64Url(verifierBytes);
    pkce.challenge = encodeBase64Url(sha256(pkce.verifier));
    pkce.state = encodeBase64Url(stateBytes);
    return pkce;
}

std::string buildAuthorizeUrl(std::string_view clientId, const PkceValues& pkce)
{
    std::string url = kOAuthAuthorizeUrl;
    url += "?response_type=code&client_id=";
    url += formUrlEncode(clientId);
    url += "&redirect_uri=";
    url += formUrlEncode(kOAuthRedirectUri);
    url += "&scope=";
    url += formUrlEncode(kOAuthScope);
    url += "&code_challenge=";
    url += pkce.challenge;
    url += "&code_challenge_method=S256&state=";
    url += pkce.state;
    return url;
}

RestRequest buildCodeExchangeRequest(std::string_view clientId, std::string_view code, std::string_view verifier)
{
    RestRequest request{RestMethod::Post, kOAuthTokenTarget, {}};
    request.body = "grant_type=authorization_code&client_id=" + formUrlEncode(clientId) +
        "&redirect_uri=" + formUrlEncode(kOAuthRedirectUri) + "&code=" + formUrlEncode(code) +
        "&code_verifier=" + formUrlEncode(verifier);
    return request;
}

RestRequest buildTokenRefreshRequest(std::string_view clientId, std::string_view refreshToken)
{
    RestRequest request{RestMethod::Post, kOAuthTokenTarget, {}};
    request.body = "grant_type=refresh_token&client_id=" + formUrlEncode(clientId) +
        "&refresh_token=" + formUrlEncode(refreshToken);
    return request;
}

TokenResponse readTokenResponse(const RestResponse& response, std::int64_t nowUnix)
{
    TokenResponse result;
    if (!response.networkError.empty()) {
        result.error = cutErrorText(
            uiText("msg_request_failed", "Nexus request failed: {0}", {response.networkError}));
        return result;
    }
    const xscal::json::Document doc = xscal::json::Document::parse(response.body);
    const xscal::json::Value root = doc.root();
    if (response.httpStatus != 200) {
        result.rejected = response.httpStatus == 400 || response.httpStatus == 401;
        std::string message;
        if (root.isObject()) {
            message = readString(root, "error_description");
            if (message.empty())
                message = readString(root, "error");
        }
        result.error = message.empty()
            ? uiText("msg_nexus_http", "Nexus returned HTTP {0}", {std::to_string(response.httpStatus)})
            : cutErrorText(uiText("msg_login_refused", "Nexus refused the login: {0}", {message}));
        return result;
    }
    if (!root.isObject()) {
        result.error = uiText("msg_login_unreadable", "The Nexus login response could not be read");
        return result;
    }
    result.tokens.accessToken = readString(root, "access_token");
    result.tokens.refreshToken = readString(root, "refresh_token");
    const std::int64_t createdAt = readInteger(root, "created_at");
    const std::int64_t expiresIn = readInteger(root, "expires_in");
    result.tokens.expiresAt = (createdAt > 0 ? createdAt : nowUnix) + expiresIn;
    if (result.tokens.accessToken.empty() || expiresIn <= 0)
        result.error = uiText("msg_login_unreadable", "The Nexus login response could not be read");
    return result;
}

CallbackRequest readCallbackRequest(std::string_view requestLine)
{
    CallbackRequest request;
    const std::size_t targetStart = requestLine.find(' ');
    if (targetStart == std::string_view::npos || requestLine.substr(0, targetStart) != "GET")
        return request;
    std::string_view target = requestLine.substr(targetStart + 1);
    const std::size_t targetEnd = target.find(' ');
    if (targetEnd != std::string_view::npos)
        target = target.substr(0, targetEnd);

    const std::size_t queryStart = target.find('?');
    if (target.substr(0, queryStart) != kOAuthCallbackPath)
        return request;
    request.isCallback = true;
    if (queryStart == std::string_view::npos)
        return request;

    std::string_view query = target.substr(queryStart + 1);
    while (!query.empty()) {
        const std::size_t end = query.find('&');
        const std::string_view pair = query.substr(0, end);
        const std::size_t equals = pair.find('=');
        const std::string_view name = pair.substr(0, equals);
        const std::string value = equals == std::string_view::npos ? std::string{} : percentDecode(pair.substr(equals + 1));
        if (name == "code")
            request.code = value;
        else if (name == "state")
            request.state = value;
        else if (name == "error")
            request.error = value;
        if (end == std::string_view::npos)
            break;
        query.remove_prefix(end + 1);
    }
    return request;
}

std::string buildCallbackHttpResponse(bool isCallback)
{
    if (!isCallback)
        return "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
    const std::string page =
        "<!doctype html><html><head><meta charset=\"utf-8\"><title>xScal ModBrowser</title></head>"
        "<body style=\"font-family:sans-serif;background:#1d1d1d;color:#ddd;text-align:center;padding-top:15%\">"
        "<p>You can close this tab and return to Fallout 76.</p>"
        "<p>The mod browser shows whether the Nexus Mods login worked.</p></body></html>";
    return "HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\nCache-Control: no-store\r\n"
           "Connection: close\r\nContent-Length: " +
        std::to_string(page.size()) + "\r\n\r\n" + page;
}

std::string writeTokensJson(const OAuthTokens& tokens)
{
    std::string output = "{\"accessToken\":";
    appendJsonString(output, tokens.accessToken);
    output += ",\"refreshToken\":";
    appendJsonString(output, tokens.refreshToken);
    output += ",\"expiresAt\":";
    output += std::to_string(tokens.expiresAt);
    output += '}';
    return output;
}

bool readTokensJson(std::string_view json, OAuthTokens& tokens)
{
    const xscal::json::Document doc = xscal::json::Document::parse(json);
    const xscal::json::Value root = doc.root();
    if (!root.isObject())
        return false;
    OAuthTokens read;
    read.accessToken = readString(root, "accessToken");
    read.refreshToken = readString(root, "refreshToken");
    read.expiresAt = readInteger(root, "expiresAt");
    if (read.accessToken.empty() || read.refreshToken.empty())
        return false;
    tokens = std::move(read);
    return true;
}

}
