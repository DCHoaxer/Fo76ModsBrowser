#include "nexus_client.hpp"

#include <Windows.h>
#include <winhttp.h>

#include <utility>

namespace fallout76::modBrowser {
namespace {

// The same timeouts as the chat relay connection.
constexpr int kConnectTimeoutMs = 5'000;
constexpr int kIoTimeoutMs = 15'000;
constexpr std::size_t kMaxResponseBytes = 2 * 1024 * 1024;

constexpr wchar_t kHost[] = L"api.nexusmods.com";
constexpr wchar_t kTarget[] = L"/v2/graphql";

std::wstring widenAscii(std::string_view text)
{
    return std::wstring{text.begin(), text.end()};
}

void closeSlot(std::atomic<void*>& slot) noexcept
{
    void* const handle = slot.exchange(nullptr, std::memory_order_acq_rel);
    if (handle != nullptr)
        WinHttpCloseHandle(static_cast<HINTERNET>(handle));
}

std::string describeWinHttpFailure(const char* call, DWORD error)
{
    return std::string{call} + " failed with error " + std::to_string(error);
}

}

NexusClient::NexusClient(std::string applicationVersion)
    : applicationVersion_(std::move(applicationVersion))
{
}

NexusClient::~NexusClient()
{
    shutdown();
}

std::uint64_t NexusClient::request(const ModQuery& query)
{
    return send(buildRequestBody(query), query);
}

std::uint64_t NexusClient::send(std::string body, const ModQuery& query)
{
    std::uint64_t sequence = 0;
    {
        const std::lock_guard lock{mutex_};
        if (stopping_)
            return 0;
        sequence = ++latestSequence_;
        queued_ = Pending{sequence, query, std::move(body)};
        finished_.reset();
        if (inFlight_)
            abortInFlight();
        if (!worker_.joinable())
            worker_ = std::thread{[this] { runWorker(); }};
    }
    wake_.notify_one();
    return sequence;
}

void NexusClient::cancelRequests()
{
    const std::lock_guard lock{mutex_};
    ++latestSequence_;
    queued_.reset();
    finished_.reset();
    if (inFlight_)
        abortInFlight();
}

// The exchange in closeSlot() makes this safe against the worker closing the same handle.
// The closes run under mutex_, so the worker cannot take the next request and open a handle
// that these calls would then close.
void NexusClient::abortInFlight() noexcept
{
    closeSlot(handles_.request);
    closeSlot(handles_.connection);
}

bool NexusClient::isObsolete(const Pending& pending)
{
    const std::lock_guard lock{mutex_};
    return stopping_ || pending.sequence != latestSequence_;
}

bool NexusClient::takeResult(NexusResult& result)
{
    const std::lock_guard lock{mutex_};
    if (!finished_)
        return false;
    result = std::move(*finished_);
    finished_.reset();
    return true;
}

void NexusClient::shutdown()
{
    {
        const std::lock_guard lock{mutex_};
        stopping_ = true;
        queued_.reset();
    }
    wake_.notify_one();
    closeHandles();
    if (worker_.joinable())
        worker_.join();
    closeHandles();
}

void NexusClient::closeHandles() noexcept
{
    closeSlot(handles_.request);
    closeSlot(handles_.connection);
    closeSlot(handles_.session);
}

void NexusClient::runWorker()
{
    for (;;) {
        Pending pending;
        {
            std::unique_lock lock{mutex_};
            wake_.wait(lock, [this] { return stopping_ || queued_.has_value(); });
            if (stopping_)
                return;
            pending = std::move(*queued_);
            queued_.reset();
            inFlight_ = true;
        }

        NexusResult result = sendRequest(pending);

        const std::lock_guard lock{mutex_};
        inFlight_ = false;
        if (stopping_)
            return;
        // A newer request() or cancelRequests() made this result obsolete. A request that was
        // aborted for that reason lands here with a network error and is dropped.
        if (result.sequence == latestSequence_)
            finished_ = std::move(result);
    }
}

NexusResult NexusClient::sendRequest(const Pending& pending)
{
    const bool connectionWasReused = handles_.connection.load(std::memory_order_acquire) != nullptr;
    NexusResult result = sendOnce(pending);
    if (connectionWasReused && result.httpStatus == 0 && !result.networkError.empty() &&
        !isObsolete(pending))
        result = sendOnce(pending);
    return result;
}

NexusResult NexusClient::sendOnce(const Pending& pending)
{
    NexusResult result;
    result.sequence = pending.sequence;
    result.query = pending.query;
    const std::string& body = pending.body;

    if (handles_.session.load(std::memory_order_acquire) == nullptr) {
        const std::wstring agent = L"xScal ModBrowser/" + widenAscii(applicationVersion_);
        HINTERNET session = WinHttpOpen(agent.c_str(), WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
            WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
        if (session == nullptr) {
            result.networkError = describeWinHttpFailure("WinHttpOpen", GetLastError());
            return result;
        }
        handles_.session.store(session, std::memory_order_release);
        if (!WinHttpSetTimeouts(session, kConnectTimeoutMs, kConnectTimeoutMs, kIoTimeoutMs,
                kIoTimeoutMs)) {
            result.networkError = describeWinHttpFailure("WinHttpSetTimeouts", GetLastError());
            closeHandles();
            return result;
        }
    }
    // The connection is missing on its own after abortInFlight() closed it.
    if (handles_.connection.load(std::memory_order_acquire) == nullptr) {
        HINTERNET connection = WinHttpConnect(
            static_cast<HINTERNET>(handles_.session.load(std::memory_order_acquire)), kHost,
            INTERNET_DEFAULT_HTTPS_PORT, 0);
        if (connection == nullptr) {
            result.networkError = describeWinHttpFailure("WinHttpConnect", GetLastError());
            closeHandles();
            return result;
        }
        handles_.connection.store(connection, std::memory_order_release);
    }

    HINTERNET request = WinHttpOpenRequest(
        static_cast<HINTERNET>(handles_.connection.load(std::memory_order_acquire)), L"POST",
        kTarget, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
    if (request == nullptr) {
        result.networkError = describeWinHttpFailure("WinHttpOpenRequest", GetLastError());
        closeHandles();
        return result;
    }
    handles_.request.store(request, std::memory_order_release);
    // A newer request may have called abortInFlight() before the handle was stored above.
    if (isObsolete(pending)) {
        result.networkError = "Request was replaced";
        closeHandles();
        return result;
    }

    // The request carries the apikey header, so it must not follow a redirect to another host.
    DWORD redirectPolicy = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
    WinHttpSetOption(request, WINHTTP_OPTION_REDIRECT_POLICY, &redirectPolicy, sizeof(redirectPolicy));
    // Older WinHTTP and Wine builds refuse this option; the response then arrives uncompressed.
    DWORD decompression = WINHTTP_DECOMPRESSION_FLAG_ALL;
    WinHttpSetOption(request, WINHTTP_OPTION_DECOMPRESSION, &decompression, sizeof(decompression));
    std::wstring headers = L"Content-Type: application/json\r\n"
                           L"Application-Name: xScal ModBrowser\r\n"
                           L"Application-Version: ";
    headers += widenAscii(applicationVersion_);
    headers += L"\r\n";

    if (!WinHttpSendRequest(request, headers.c_str(), static_cast<DWORD>(headers.size()),
            const_cast<char*>(body.data()), static_cast<DWORD>(body.size()),
            static_cast<DWORD>(body.size()), 0)) {
        result.networkError = describeWinHttpFailure("WinHttpSendRequest", GetLastError());
        closeHandles();
        return result;
    }
    if (!WinHttpReceiveResponse(request, nullptr)) {
        result.networkError = describeWinHttpFailure("WinHttpReceiveResponse", GetLastError());
        closeHandles();
        return result;
    }

    DWORD status = 0;
    DWORD statusSize = sizeof(status);
    if (!WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
            WINHTTP_HEADER_NAME_BY_INDEX, &status, &statusSize, WINHTTP_NO_HEADER_INDEX)) {
        result.networkError = describeWinHttpFailure("WinHttpQueryHeaders", GetLastError());
        closeHandles();
        return result;
    }
    result.httpStatus = static_cast<int>(status);

    for (;;) {
        DWORD available = 0;
        if (!WinHttpQueryDataAvailable(request, &available)) {
            result.networkError = describeWinHttpFailure("WinHttpQueryDataAvailable", GetLastError());
            closeHandles();
            return result;
        }
        if (available == 0)
            break;
        if (result.body.size() + available > kMaxResponseBytes) {
            result.networkError = "Response is larger than " + std::to_string(kMaxResponseBytes) + " bytes";
            closeHandles();
            return result;
        }
        const std::size_t offset = result.body.size();
        result.body.resize(offset + available);
        DWORD read = 0;
        if (!WinHttpReadData(request, result.body.data() + offset, available, &read)) {
            result.networkError = describeWinHttpFailure("WinHttpReadData", GetLastError());
            closeHandles();
            return result;
        }
        result.body.resize(offset + read);
    }
    // Only the request is closed; the session and connection serve the next one.
    closeSlot(handles_.request);
    return result;
}

}
