#pragma once

#include "account_client.hpp"

#include <cstdint>
#include <string>
#include <string_view>

namespace fallout76::modBrowser {

// Nexus Mods OAuth 2.0 with PKCE, as the Nexus Mods App uses it: authorize in the system browser,
// then exchange the code at the token endpoint. Nexus Mods gives the client ID when the application
// is registered; until then kOAuthClientId is empty and the login is not offered.
inline constexpr char kOAuthClientId[] = "";
inline constexpr char kOAuthAuthorizeUrl[] = "https://users.nexusmods.com/oauth/authorize";
inline constexpr wchar_t kOAuthHost[] = L"users.nexusmods.com";
inline constexpr char kOAuthTokenTarget[] = "/oauth/token";
// The scope of the Nexus Mods App; Nexus Mods has not said which scopes other clients get.
inline constexpr char kOAuthScope[] = "openid profile email";
// The callback is a one-request HTTP listener on the loopback address (RFC 8252, section 7.3).
// The URI is registered with Nexus Mods as it is, so the port cannot change.
inline constexpr std::uint16_t kOAuthCallbackPort = 41876;
inline constexpr char kOAuthCallbackPath[] = "/callback";
inline constexpr char kOAuthRedirectUri[] = "http://127.0.0.1:41876/callback";
// An access token is refreshed when it expires within this many seconds.
inline constexpr std::int64_t kTokenRefreshMarginSeconds = 5 * 60;

// The verifier, its S256 challenge and the state value of one login.
struct PkceValues final {
    std::string verifier;
    std::string challenge;
    std::string state;
};

// Base64url without padding (RFC 4648, section 5).
[[nodiscard]] std::string encodeBase64Url(std::string_view bytes);

// SHA-256 with BCrypt. Returns 32 bytes, or an empty string when BCrypt fails.
[[nodiscard]] std::string sha256(std::string_view bytes);

// Bytes from BCryptGenRandom. Returns an empty string when it fails.
[[nodiscard]] std::string randomBytes(std::size_t count);

// verifier: base64url of the 32 bytes of verifierBytes (43 characters, RFC 7636 section 4.1).
// challenge: base64url of the SHA-256 of the verifier. state: base64url of stateBytes.
[[nodiscard]] PkceValues makePkceValues(std::string_view verifierBytes, std::string_view stateBytes);

// The authorize URL that the browser opens.
[[nodiscard]] std::string buildAuthorizeUrl(std::string_view clientId, const PkceValues& pkce);

// POST /oauth/token with grant_type=authorization_code. No client secret: the client is public.
[[nodiscard]] RestRequest buildCodeExchangeRequest(
    std::string_view clientId, std::string_view code, std::string_view verifier);
// POST /oauth/token with grant_type=refresh_token.
[[nodiscard]] RestRequest buildTokenRefreshRequest(std::string_view clientId, std::string_view refreshToken);

struct OAuthTokens final {
    std::string accessToken;
    std::string refreshToken;
    // Unix time in seconds.
    std::int64_t expiresAt{};

    friend bool operator==(const OAuthTokens&, const OAuthTokens&) = default;
};

struct TokenResponse final {
    OAuthTokens tokens;
    // Empty on success.
    std::string error;
    // The server refused the code or the refresh token (HTTP 400 or 401). A network error or a
    // server error leaves it false, because the same refresh token can work later.
    bool rejected{};
};

// Reads {"access_token","refresh_token","expires_in","created_at",...}. expiresAt is created_at plus
// expires_in, or nowUnix plus expires_in when created_at is missing. On an error the "error_description"
// or "error" of the body is used when present.
[[nodiscard]] TokenResponse readTokenResponse(const RestResponse& response, std::int64_t nowUnix);

// What the browser sent to the callback listener.
struct CallbackRequest final {
    // False when the request target is not kOAuthCallbackPath, for example /favicon.ico.
    bool isCallback{};
    std::string code;
    std::string state;
    // The "error" parameter, for example "access_denied" when the user declined.
    std::string error;
};

// Reads the target of an HTTP request line such as "GET /callback?code=a&state=b HTTP/1.1".
// Query values are percent-decoded and "+" becomes a space.
[[nodiscard]] CallbackRequest readCallbackRequest(std::string_view requestLine);

// The full HTTP response the listener sends back for the callback: a short page that tells the
// user to go back to the game. Any other path gets 404.
[[nodiscard]] std::string buildCallbackHttpResponse(bool isCallback);

// The saved login file before encryption: {"accessToken":"","refreshToken":"","expiresAt":0}.
[[nodiscard]] std::string writeTokensJson(const OAuthTokens& tokens);
// Returns false when the text is not that object or a token is empty.
[[nodiscard]] bool readTokensJson(std::string_view json, OAuthTokens& tokens);

}
