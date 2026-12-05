#pragma once

#include "nexus_credentials.hpp"

#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace fallout76::modBrowser {

// How long the listener waits for the browser before the login fails.
inline constexpr std::uint32_t kLoginTimeoutMs = 5 * 60 * 1000;

// The outside world of one login. The plugin passes CallbackListener, ShellExecute and a
// RestConnection to kOAuthHost; the tests pass fakes. All are called on the login thread.
struct LoginEnvironment final {
    // Binds the callback port. Returns an empty string, or the error text.
    std::function<std::string()> openListener;
    // Waits for the request line of the callback. Nothing on cancel or timeout; error is set when
    // the listener failed.
    std::function<std::optional<std::string>(const std::atomic<bool>& cancel, std::string& error)> waitForCallback;
    std::function<void()> closeListener;
    // Opens the URL in the default browser. Returns false when that failed.
    std::function<bool(const std::string& url)> openBrowser;
    RestExecutor sendTokenRequest;
    std::function<std::string(std::size_t count)> randomBytes;
    UnixClock clock;
};

// What the window shows about a login: pending while the browser login runs, and the error of the
// last login that failed (cleared when the next one starts).
struct LoginState final {
    bool pending{};
    std::string error;

    friend bool operator==(const LoginState&, const LoginState&) = default;
};

// Runs the OAuth login (PKCE, loopback callback, code exchange) on a thread of its own and stores
// the tokens in NexusCredentials. Only one login runs at a time. The movie thread reads the state
// with takeStateIfChanged() and takeLogLines(); the class never calls the host log itself.
class NexusLogin final {
public:
    NexusLogin(NexusCredentials& credentials, std::string clientId, LoginEnvironment environment);
    // Cancels a running login and waits for its thread.
    ~NexusLogin();
    NexusLogin(const NexusLogin&) = delete;
    NexusLogin& operator=(const NexusLogin&) = delete;

    // False while the plugin has no OAuth client ID (kOAuthClientId is empty).
    [[nodiscard]] bool isAvailable() const noexcept;
    [[nodiscard]] bool isPending();

    // Starts a login thread. Does nothing while a login runs or without a client ID.
    void beginLogin();
    // Makes the running login stop at its next check; the state goes back to not pending.
    void cancelLogin();
    // Forgets the saved login, on the login thread, because NexusCredentials can be busy with a
    // token refresh. Does nothing while a login runs.
    void logout();

    // The login itself, on the calling thread. beginLogin() runs it on the login thread; the tests
    // call it directly.
    void runLogin();

    // Returns the state when its version differs from lastSeenVersion, and sets lastSeenVersion to it.
    [[nodiscard]] std::optional<LoginState> takeStateIfChanged(std::uint64_t& lastSeenVersion);
    [[nodiscard]] std::vector<std::string> takeLogLines();

private:
    void setState(LoginState state);
    void failLogin(std::string error);
    void logLine(std::string line);

    NexusCredentials& credentials_;
    const std::string clientId_;
    const LoginEnvironment environment_;

    std::mutex mutex_;
    std::thread thread_;
    std::atomic<bool> cancel_{};
    std::uint64_t stateVersion_{1};
    LoginState state_;
    std::vector<std::string> logLines_;
};

}
