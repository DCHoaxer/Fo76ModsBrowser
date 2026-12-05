#pragma once

#include <atomic>
#include <cstdint>
#include <optional>
#include <string>

namespace fallout76::modBrowser {

// The one-shot HTTP listener on 127.0.0.1 that receives the OAuth redirect from the browser. It
// answers every request itself (buildCallbackHttpResponse) and returns the request line of the
// first request whose path is the callback path. Requests for other paths, such as the browser's
// /favicon.ico, get 404 and the wait goes on.
//
// One instance belongs to one thread.
class CallbackListener final {
public:
    CallbackListener() = default;
    ~CallbackListener();
    CallbackListener(const CallbackListener&) = delete;
    CallbackListener& operator=(const CallbackListener&) = delete;

    // Binds 127.0.0.1:port and listens. Returns an empty string on success, otherwise the error
    // text (for example when another program uses the port).
    [[nodiscard]] std::string open(std::uint16_t port);
    // Waits until the callback request arrives, cancel becomes true or timeoutMs passes. Returns the
    // request line, or nothing on cancel or timeout; error is set when the socket failed.
    [[nodiscard]] std::optional<std::string> waitForCallback(
        std::uint32_t timeoutMs, const std::atomic<bool>& cancel, std::string& error);
    void close() noexcept;

private:
    std::uintptr_t socket_{~std::uintptr_t{0}};
    bool winsockStarted_{};
};

}
