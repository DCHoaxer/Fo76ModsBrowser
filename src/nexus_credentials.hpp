#pragma once

#include "account_client.hpp"
#include "oauth.hpp"

#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace fallout76::modBrowser {

// Seconds since 1970 on the wall clock.
using UnixClock = std::function<std::int64_t()>;

// A failed refresh that was not a rejection (network error, server error) is tried again after
// this many seconds; until then the old access token is sent.
inline constexpr std::int64_t kRefreshRetrySeconds = 60;

// The credential of the v1 REST requests. The OAuth login of the user comes first; the apiKey from
// ModBrowser.json is used only while no login is saved (testing, before Nexus Mods registers the
// application).
//
// The login is saved in tokenPath, encrypted with DPAPI for the current Windows user. An access
// token that expires within kTokenRefreshMarginSeconds is refreshed by authorizationHeader() before
// it returns, on the thread that called it. A refresh that Nexus Mods rejects deletes the login.
//
// All members can be called from any thread. hasCredential(), hasLogin(), changeCount() and
// takeLogLines() never wait for a refresh, so the movie thread can call them.
class NexusCredentials final {
public:
    NexusCredentials(std::string apiKey, std::wstring tokenPath, std::string clientId,
        RestExecutor tokenExecutor, UnixClock clock);
    NexusCredentials(const NexusCredentials&) = delete;
    NexusCredentials& operator=(const NexusCredentials&) = delete;

    // Reads the saved login. Does nothing when the file is missing.
    void loadSavedLogin();

    // "Authorization: Bearer <token>\r\n" with a login, "apikey: <key>\r\n" with only an apiKey,
    // and an empty string with neither. Can block for a token refresh; never call it on the
    // movie thread.
    [[nodiscard]] std::string authorizationHeader();

    [[nodiscard]] bool hasCredential();
    // An OAuth login is saved, as opposed to only an apiKey.
    [[nodiscard]] bool hasLogin();

    // Stores and saves the tokens of a finished login.
    void setLogin(const OAuthTokens& tokens);
    // Forgets the login and deletes the file.
    void clearLogin();

    // Increases with every setLogin(), clearLogin() and rejected refresh. The plugin compares it
    // with the value it saw last and reloads the account when it changed.
    [[nodiscard]] std::uint64_t changeCount();

    [[nodiscard]] std::vector<std::string> takeLogLines();

private:
    // Called with mutex_ held.
    void refreshLogin();
    void saveLogin();
    void deleteLoginFile();
    void forgetLogin();

    void logLine(std::string line);

    const std::string apiKey_;
    const std::wstring tokenPath_;
    const std::string clientId_;
    const RestExecutor tokenExecutor_;
    const UnixClock clock_;

    // Held during a refresh request, so other requests wait for the new token.
    std::mutex mutex_;
    std::optional<OAuthTokens> login_;
    // When the last refresh failed without a rejection; 0 when it did not fail.
    std::int64_t refreshFailedAt_{};
    // Copies of what login_ holds, written with mutex_ held and read without it.
    std::atomic<bool> hasLogin_{};
    std::atomic<std::uint64_t> changeCount_{};

    std::mutex logMutex_;
    std::vector<std::string> logLines_;
};

// DPAPI with CRYPTPROTECT_UI_FORBIDDEN for the current user. Return false when the call fails.
[[nodiscard]] bool protectForUser(std::string_view plain, std::string& encrypted);
[[nodiscard]] bool unprotectForUser(std::string_view encrypted, std::string& plain);

}
