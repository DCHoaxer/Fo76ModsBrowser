#include "oauth_callback.hpp"

#include "oauth.hpp"

#include <WinSock2.h>
#include <WS2tcpip.h>

#include <Windows.h>

namespace fallout76::modBrowser {
namespace {

// select() returns at least this often, so a cancel is seen within this time.
constexpr long kPollMs = 200;
// A browser sends the request line right after it connects; a client that sends nothing for this
// long is dropped.
constexpr long kReadTimeoutMs = 5'000;
constexpr std::size_t kMaxRequestHeadBytes = 16 * 1024;

std::string describeSocketFailure(const char* call)
{
    return std::string{call} + " failed with error " + std::to_string(WSAGetLastError());
}

// Reads until the end of the request line. Returns an empty string when the client sends no full
// line in time.
std::string readRequestLine(SOCKET client)
{
    std::string head;
    char buffer[2048];
    const ULONGLONG deadline = GetTickCount64() + kReadTimeoutMs;
    while (head.find("\r\n") == std::string::npos && head.size() < kMaxRequestHeadBytes) {
        const ULONGLONG now = GetTickCount64();
        if (now >= deadline)
            return {};
        fd_set readable;
        FD_ZERO(&readable);
        FD_SET(client, &readable);
        const long waitMs = static_cast<long>(deadline - now);
        timeval timeout{waitMs / 1000, (waitMs % 1000) * 1000};
        if (select(0, &readable, nullptr, nullptr, &timeout) <= 0)
            return {};
        const int received = recv(client, buffer, sizeof(buffer), 0);
        if (received <= 0)
            return {};
        head.append(buffer, static_cast<std::size_t>(received));
    }
    const std::size_t lineEnd = head.find("\r\n");
    return lineEnd == std::string::npos ? std::string{} : head.substr(0, lineEnd);
}

void sendAll(SOCKET client, const std::string& bytes)
{
    std::size_t sent = 0;
    while (sent < bytes.size()) {
        const int written = send(client, bytes.data() + sent, static_cast<int>(bytes.size() - sent), 0);
        if (written <= 0)
            return;
        sent += static_cast<std::size_t>(written);
    }
}

}

CallbackListener::~CallbackListener()
{
    close();
}

std::string CallbackListener::open(std::uint16_t port)
{
    close();
    WSADATA data{};
    if (const int startError = WSAStartup(MAKEWORD(2, 2), &data); startError != 0)
        return "WSAStartup failed with error " + std::to_string(startError);
    winsockStarted_ = true;

    const SOCKET listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (listener == INVALID_SOCKET) {
        std::string error = describeSocketFailure("socket");
        close();
        return error;
    }
    socket_ = static_cast<std::uintptr_t>(listener);
    // Without it a second program could bind the same port and take the code.
    BOOL exclusive = TRUE;
    setsockopt(listener, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char*>(&exclusive),
        sizeof(exclusive));

    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(port);
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(listener, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) == SOCKET_ERROR) {
        std::string error = WSAGetLastError() == WSAEADDRINUSE
            ? "Port " + std::to_string(port) + " is in use by another program"
            : describeSocketFailure("bind");
        close();
        return error;
    }
    if (listen(listener, 4) == SOCKET_ERROR) {
        std::string error = describeSocketFailure("listen");
        close();
        return error;
    }
    return {};
}

std::optional<std::string> CallbackListener::waitForCallback(
    std::uint32_t timeoutMs, const std::atomic<bool>& cancel, std::string& error)
{
    error.clear();
    const SOCKET listener = static_cast<SOCKET>(socket_);
    if (listener == INVALID_SOCKET) {
        error = "The callback listener is not open";
        return std::nullopt;
    }
    const ULONGLONG deadline = GetTickCount64() + timeoutMs;
    while (!cancel.load() && GetTickCount64() < deadline) {
        fd_set readable;
        FD_ZERO(&readable);
        FD_SET(listener, &readable);
        timeval timeout{0, kPollMs * 1000};
        const int ready = select(0, &readable, nullptr, nullptr, &timeout);
        if (ready == SOCKET_ERROR) {
            error = describeSocketFailure("select");
            return std::nullopt;
        }
        if (ready == 0)
            continue;
        const SOCKET client = accept(listener, nullptr, nullptr);
        if (client == INVALID_SOCKET)
            continue;
        const std::string requestLine = readRequestLine(client);
        const bool isCallback = readCallbackRequest(requestLine).isCallback;
        sendAll(client, buildCallbackHttpResponse(isCallback));
        shutdown(client, SD_SEND);
        closesocket(client);
        if (isCallback)
            return requestLine;
    }
    return std::nullopt;
}

void CallbackListener::close() noexcept
{
    if (static_cast<SOCKET>(socket_) != INVALID_SOCKET)
        closesocket(static_cast<SOCKET>(socket_));
    socket_ = static_cast<std::uintptr_t>(INVALID_SOCKET);
    if (winsockStarted_)
        WSACleanup();
    winsockStarted_ = false;
}

}
