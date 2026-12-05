#include "account_client.hpp"

#include "mod_page.hpp"
#include "ui_text.hpp"
#include "viewer_state.hpp"

#include "xscal/json.hpp"

#include <memory>

namespace fallout76::modBrowser {
namespace {

constexpr std::size_t kMaxErrorCharacters = 200;

std::string gameModsTarget(std::int64_t modId, const char* operation)
{
    return "/v1/games/" + std::string{kFallout76Domain} + "/mods/" + std::to_string(modId) + "/" +
        operation + ".json";
}

bool isSpace(char c) noexcept
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

// Removes surrounding whitespace and keeps at most kMaxErrorCharacters UTF-8 characters.
std::string trimErrorText(std::string_view text)
{
    while (!text.empty() && isSpace(text.front()))
        text.remove_prefix(1);
    while (!text.empty() && isSpace(text.back()))
        text.remove_suffix(1);

    std::size_t characters = 0;
    std::size_t end = 0;
    while (end < text.size()) {
        // A byte that is not a UTF-8 continuation byte starts a character.
        if ((static_cast<unsigned char>(text[end]) & 0xC0) != 0x80) {
            if (characters == kMaxErrorCharacters)
                break;
            ++characters;
        }
        ++end;
    }
    return std::string{text.substr(0, end)};
}

// The "message" string, or the "error" string, of a Nexus error body. Empty when the body is
// not a JSON object with one of them.
std::string readErrorMessage(std::string_view body)
{
    if (body.empty())
        return {};
    const xscal::json::Document doc = xscal::json::Document::parse(body);
    if (!doc)
        return {};
    const xscal::json::Value root = doc.root();
    for (const char* key : {"message", "error"}) {
        const xscal::json::Value text = root[key];
        if (text.isString()) {
            std::string trimmed = trimErrorText(text.getString());
            if (!trimmed.empty())
                return trimmed;
        }
    }
    return {};
}

}

std::string_view actionName(ModAction action) noexcept
{
    switch (action) {
    case ModAction::Endorse: return "endorse";
    case ModAction::Abstain: return "abstain";
    case ModAction::Track: return "track";
    case ModAction::Untrack: return "untrack";
    }
    return "endorse";
}

std::string_view methodName(RestMethod method) noexcept
{
    switch (method) {
    case RestMethod::Get: return "GET";
    case RestMethod::Post: return "POST";
    case RestMethod::Delete: return "DELETE";
    }
    return "GET";
}

RestRequest buildValidateRequest()
{
    return {RestMethod::Get, "/v1/users/validate.json", {}};
}

RestRequest buildEndorsementsRequest()
{
    return {RestMethod::Get, "/v1/user/endorsements.json", {}};
}

RestRequest buildTrackedModsRequest()
{
    return {RestMethod::Get, "/v1/user/tracked_mods.json", {}};
}

RestRequest buildEndorsementRequest(std::int64_t modId, bool endorse, std::string_view version)
{
    RestRequest request{RestMethod::Post, gameModsTarget(modId, endorse ? "endorse" : "abstain"), {}};
    if (!version.empty())
        request.body = "version=" + formUrlEncode(version);
    return request;
}

RestRequest buildTrackingRequest(std::int64_t modId, bool track)
{
    return {track ? RestMethod::Post : RestMethod::Delete,
        "/v1/user/tracked_mods.json?domain_name=" + std::string{kFallout76Domain},
        "mod_id=" + std::to_string(modId)};
}

std::string formUrlEncode(std::string_view text)
{
    constexpr char kHex[] = "0123456789ABCDEF";
    std::string output;
    for (const char c : text) {
        const bool plain = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '.' || c == '_' || c == '~';
        if (plain) {
            output += c;
        } else {
            const auto byte = static_cast<unsigned char>(c);
            output += '%';
            output += kHex[byte >> 4];
            output += kHex[byte & 0x0F];
        }
    }
    return output;
}

std::string buildRestHeaders(
    std::string_view authorizationHeader, std::string_view applicationVersion, bool hasBody)
{
    std::string headers = "Accept: application/json\r\n"
                          "Application-Name: xScal ModBrowser\r\n"
                          "Application-Version: ";
    headers += applicationVersion;
    headers += "\r\n";
    headers += authorizationHeader;
    if (hasBody)
        headers += "Content-Type: application/x-www-form-urlencoded\r\n";
    return headers;
}

std::string apiKeyHeader(std::string_view apiKey)
{
    if (apiKey.empty())
        return {};
    return "apikey: " + std::string{apiKey} + "\r\n";
}

std::string bearerHeader(std::string_view accessToken)
{
    return "Authorization: Bearer " + std::string{accessToken} + "\r\n";
}

std::string describeRequest(const RestRequest& request)
{
    std::string text{methodName(request.method)};
    text += ' ';
    text += request.target;
    if (!request.body.empty())
        text += " (" + std::to_string(request.body.size()) + " body bytes)";
    return text;
}

AccountInfo readValidateResponse(const RestResponse& response)
{
    AccountInfo account;
    if (!response.networkError.empty() || response.httpStatus != 200) {
        account.error = mapRestError(response);
        return account;
    }
    const xscal::json::Document doc = xscal::json::Document::parse(response.body);
    const xscal::json::Value root = doc.root();
    const xscal::json::Value name = root["name"];
    if (!name.isString()) {
        account.error = "Nexus returned no user name";
        return account;
    }
    account.loggedIn = true;
    account.name.assign(name.getString());
    account.premium = root["is_premium"].getBool();
    return account;
}

AccountInfo accountWithoutKey()
{
    return {};
}

std::string writeAccountJson(const AccountInfo& account, const LoginView& login)
{
    std::string output = "{\"loggedIn\":";
    output += account.loggedIn ? "true" : "false";
    output += ",\"name\":";
    appendJsonString(output, account.name);
    output += ",\"premium\":";
    output += account.premium ? "true" : "false";
    output += ",\"error\":";
    appendJsonString(output, login.error.empty() ? account.error : login.error);
    output += ",\"loginAvailable\":";
    output += login.available ? "true" : "false";
    output += ",\"loginPending\":";
    output += login.pending ? "true" : "false";
    output += ",\"canLogOut\":";
    output += login.canLogOut ? "true" : "false";
    output += '}';
    return output;
}

bool isSuccessStatus(int httpStatus) noexcept
{
    return httpStatus == 200 || httpStatus == 201;
}

std::string mapRestError(const RestResponse& response)
{
    if (!response.networkError.empty())
        return trimErrorText(uiText("msg_request_failed", "Nexus request failed: {0}", {response.networkError}));
    if (response.httpStatus == 401)
        return uiText("msg_api_key_rejected", "API key rejected by Nexus");
    if (response.httpStatus == 429)
        return uiText("msg_rate_limit", "Nexus rate limit reached");
    std::string message = readErrorMessage(response.body);
    if (!message.empty())
        return message;
    return uiText("msg_nexus_http", "Nexus returned HTTP {0}", {std::to_string(response.httpStatus)});
}

std::string writeActionResultJson(
    std::int64_t modId, ModAction action, bool ok, std::string_view error)
{
    std::string output = "{\"modId\":" + std::to_string(modId) + ",\"action\":";
    appendJsonString(output, actionName(action));
    output += ",\"ok\":";
    output += ok ? "true" : "false";
    output += ",\"error\":";
    appendJsonString(output, error);
    output += '}';
    return output;
}

}
