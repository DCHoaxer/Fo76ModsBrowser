#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>

namespace fallout76::modBrowser {

// The Nexus Mods v1 REST API. Requests are plain values; the credential header is added by
// the transport (buildRestHeaders), so a request can be logged as it is.
enum class RestMethod {
    Get,
    Post,
    Delete,
};

struct RestRequest final {
    RestMethod method{RestMethod::Get};
    // Path and query on api.nexusmods.com, for example "/v1/users/validate.json".
    std::string target;
    // application/x-www-form-urlencoded text; empty for a request without a body.
    std::string body;
};

struct RestResponse final {
    // 0 when no HTTP response was received.
    int httpStatus{};
    std::string body;
    // Not empty when the request failed before an HTTP status was read.
    std::string networkError;
    // X-RL-Daily-Remaining and X-RL-Hourly-Remaining; -1 when the header is absent.
    std::int64_t dailyRemaining{-1};
    std::int64_t hourlyRemaining{-1};
};

// Sends one request and returns the response. Called on the worker thread that owns the connection.
using RestExecutor = std::function<RestResponse(const RestRequest&)>;

// Returns the credential header line of the next request, ended by CRLF, or an empty string for a
// request without one (see NexusCredentials::authorizationHeader).
using AuthHeaderSource = std::function<std::string()>;

// The four things the window can do to a mod.
enum class ModAction {
    Endorse,
    Abstain,
    Track,
    Untrack,
};

// "endorse", "abstain", "track" or "untrack"; the text used in setActionResult.
[[nodiscard]] std::string_view actionName(ModAction action) noexcept;

// "GET", "POST" or "DELETE".
[[nodiscard]] std::string_view methodName(RestMethod method) noexcept;

// GET /v1/users/validate.json
[[nodiscard]] RestRequest buildValidateRequest();
// GET /v1/user/endorsements.json
[[nodiscard]] RestRequest buildEndorsementsRequest();
// GET /v1/user/tracked_mods.json
[[nodiscard]] RestRequest buildTrackedModsRequest();
// POST /v1/games/fallout76/mods/{modId}/endorse.json or .../abstain.json with the form
// field version=<version>. The field is left out when version is empty.
[[nodiscard]] RestRequest buildEndorsementRequest(std::int64_t modId, bool endorse, std::string_view version);
// POST (track) or DELETE (untrack) /v1/user/tracked_mods.json?domain_name=fallout76 with the
// form field mod_id=<modId>.
[[nodiscard]] RestRequest buildTrackingRequest(std::int64_t modId, bool track);

// Percent-encodes everything except letters, digits and "-._~", as form field values need.
[[nodiscard]] std::string formUrlEncode(std::string_view text);

// The header lines of every request, each ended by CRLF: Accept, Application-Name,
// Application-Version, the credential line as given (from an AuthHeaderSource, may be empty),
// and Content-Type when hasBody is true. Callers must not log its result.
[[nodiscard]] std::string buildRestHeaders(
    std::string_view authorizationHeader, std::string_view applicationVersion, bool hasBody);

// "apikey: <key>\r\n", or an empty string for an empty key.
[[nodiscard]] std::string apiKeyHeader(std::string_view apiKey);
// "Authorization: Bearer <token>\r\n".
[[nodiscard]] std::string bearerHeader(std::string_view accessToken);

// "GET /v1/users/validate.json", "POST /v1/user/tracked_mods.json?domain_name=fallout76 (11 body
// bytes)". Safe for the log: it names the method and target only.
[[nodiscard]] std::string describeRequest(const RestRequest& request);

// The state of the account for the window.
struct AccountInfo final {
    bool loggedIn{};
    std::string name;
    bool premium{};
    // Shown by the window when loggedIn is false and a key was given; empty otherwise.
    std::string error;

    friend bool operator==(const AccountInfo&, const AccountInfo&) = default;
};

// Reads the response of GET /v1/users/validate.json: user_id, name, is_premium, ... A
// network error, an HTTP status other than 200 or a body without a string "name" gives
// loggedIn false and the error text from mapRestError().
[[nodiscard]] AccountInfo readValidateResponse(const RestResponse& response);

// The account for a plugin start without a key.
[[nodiscard]] AccountInfo accountWithoutKey();

// The login part of the account the window shows.
struct LoginView final {
    // The plugin has an OAuth client ID, so the window offers to log in and out.
    bool available{};
    // The browser login runs.
    bool pending{};
    // The credential is an OAuth login, which the window can log out (an apiKey cannot).
    bool canLogOut{};
    // The error of the last failed login; shown in place of the account error.
    std::string error;
};

// {"loggedIn":true,"name":"...","premium":false,"error":"","loginAvailable":false,
//  "loginPending":false,"canLogOut":false}
[[nodiscard]] std::string writeAccountJson(const AccountInfo& account, const LoginView& login = {});

// Whether the status is a success for a POST or DELETE: 200 or 201 (the tracking POST
// answers 201 for a new entry and 200 for one that exists).
[[nodiscard]] bool isSuccessStatus(int httpStatus) noexcept;

// The text for a failed exchange. In this order: the network error; "API key rejected by
// Nexus" for 401; "Nexus rate limit reached" for 429; the "message" (or "error") string of
// a JSON error body, trimmed and cut to 200 characters; "Nexus returned HTTP <status>".
[[nodiscard]] std::string mapRestError(const RestResponse& response);

// {"modId":287,"action":"endorse","ok":true,"error":""}
[[nodiscard]] std::string writeActionResultJson(
    std::int64_t modId, ModAction action, bool ok, std::string_view error);

}
