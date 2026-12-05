#include "nexus_login.hpp"

#include "ui_text.hpp"

#include <utility>

namespace fallout76::modBrowser {
namespace {

// RFC 7636 asks for at least 32 bytes of randomness in the verifier.
constexpr std::size_t kVerifierBytes = 32;
constexpr std::size_t kStateBytes = 16;

}

NexusLogin::NexusLogin(NexusCredentials& credentials, std::string clientId, LoginEnvironment environment)
    : credentials_(credentials), clientId_(std::move(clientId)), environment_(std::move(environment))
{
}

NexusLogin::~NexusLogin()
{
    cancel_ = true;
    if (thread_.joinable())
        thread_.join();
}

bool NexusLogin::isAvailable() const noexcept
{
    return !clientId_.empty();
}

bool NexusLogin::isPending()
{
    const std::lock_guard lock{mutex_};
    return state_.pending;
}

void NexusLogin::beginLogin()
{
    if (!isAvailable())
        return;
    {
        const std::lock_guard lock{mutex_};
        if (state_.pending)
            return;
    }
    // The previous login thread has finished: it clears pending as its last step.
    if (thread_.joinable())
        thread_.join();
    cancel_ = false;
    setState(LoginState{true, {}});
    thread_ = std::thread{[this] { runLogin(); }};
}

void NexusLogin::cancelLogin()
{
    cancel_ = true;
}

void NexusLogin::logout()
{
    {
        const std::lock_guard lock{mutex_};
        if (state_.pending)
            return;
    }
    if (thread_.joinable())
        thread_.join();
    thread_ = std::thread{[this] {
        credentials_.clearLogin();
        setState(LoginState{});
        logLine("[login] logged out");
    }};
}

void NexusLogin::runLogin()
{
    setState(LoginState{true, {}});
    const PkceValues pkce =
        makePkceValues(environment_.randomBytes(kVerifierBytes), environment_.randomBytes(kStateBytes));
    if (pkce.verifier.empty() || pkce.challenge.empty() || pkce.state.empty()) {
        failLogin(uiText("msg_login_random", "Could not create the login values"));
        return;
    }

    if (std::string error = environment_.openListener(); !error.empty()) {
        failLogin(uiText("msg_login_port", "Could not receive the login on port {0}: {1}",
            {std::to_string(kOAuthCallbackPort), error}));
        return;
    }
    if (!environment_.openBrowser(buildAuthorizeUrl(clientId_, pkce))) {
        environment_.closeListener();
        failLogin(uiText("msg_login_browser", "Could not open the browser for the Nexus login"));
        return;
    }
    logLine("[login] browser opened; waiting for the callback on 127.0.0.1:" + std::to_string(kOAuthCallbackPort));

    std::string listenerError;
    const std::optional<std::string> requestLine = environment_.waitForCallback(cancel_, listenerError);
    environment_.closeListener();
    if (!requestLine) {
        if (!listenerError.empty()) {
            failLogin(uiText("msg_login_listener", "The login callback failed: {0}", {listenerError}));
        } else if (cancel_) {
            logLine("[login] cancelled");
            setState(LoginState{});
        } else {
            failLogin(uiText("msg_login_timeout", "The Nexus login timed out"));
        }
        return;
    }

    const CallbackRequest callback = readCallbackRequest(*requestLine);
    // A different state is not the answer to this login (an old tab, or another program).
    if (callback.state != pkce.state) {
        failLogin(uiText("msg_login_state", "The login answer did not belong to this login; try again"));
        return;
    }
    if (!callback.error.empty()) {
        failLogin(callback.error == "access_denied"
                ? uiText("msg_login_declined", "The Nexus login was declined")
                : uiText("msg_login_refused", "Nexus refused the login: {0}", {callback.error}));
        return;
    }
    if (callback.code.empty()) {
        failLogin(uiText("msg_login_unreadable", "The Nexus login response could not be read"));
        return;
    }

    const TokenResponse response = readTokenResponse(
        environment_.sendTokenRequest(buildCodeExchangeRequest(clientId_, callback.code, pkce.verifier)),
        environment_.clock());
    if (!response.error.empty()) {
        failLogin(response.error);
        return;
    }
    credentials_.setLogin(response.tokens);
    logLine("[login] logged in to Nexus");
    setState(LoginState{});
}

void NexusLogin::failLogin(std::string error)
{
    logLine("[login] failed: " + error);
    setState(LoginState{false, std::move(error)});
}

void NexusLogin::setState(LoginState state)
{
    const std::lock_guard lock{mutex_};
    if (state == state_)
        return;
    state_ = std::move(state);
    ++stateVersion_;
}

std::optional<LoginState> NexusLogin::takeStateIfChanged(std::uint64_t& lastSeenVersion)
{
    const std::lock_guard lock{mutex_};
    if (stateVersion_ == lastSeenVersion)
        return std::nullopt;
    lastSeenVersion = stateVersion_;
    return state_;
}

void NexusLogin::logLine(std::string line)
{
    const std::lock_guard lock{mutex_};
    logLines_.push_back(std::move(line));
}

std::vector<std::string> NexusLogin::takeLogLines()
{
    const std::lock_guard lock{mutex_};
    return std::exchange(logLines_, {});
}

}
