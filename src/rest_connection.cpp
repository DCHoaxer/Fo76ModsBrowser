#include "rest_connection.hpp"

#include <Windows.h>
#include <winhttp.h>

#include <cstdlib>

namespace fallout76::modBrowser {
namespace {

constexpr int kConnectTimeoutMs = 5'000;
constexpr int kIoTimeoutMs = 15'000;
// The endorsements list covers every game of the account.
constexpr std::size_t kMaxResponseBytes = 8 * 1024 * 1024;

std::wstring widenAscii(std::string_view text)
{
    return std::wstring{text.begin(), text.end()};
}

std::string describeFailure(const char* call, DWORD error)
{
    return std::string{call} + " failed with error " + std::to_string(error);
}

// Returns -1 when the response has no such header or its value is not a number.
std::int64_t readNumberHeader(HINTERNET request, const wchar_t* name)
{
    wchar_t buffer[32];
    DWORD size = sizeof(buffer);
    if (!WinHttpQueryHeaders(request, WINHTTP_QUERY_CUSTOM, name, buffer, &size, WINHTTP_NO_HEADER_INDEX))
        return -1;
    wchar_t* end = nullptr;
    const long long value = std::wcstoll(buffer, &end, 10);
    return end == buffer ? -1 : static_cast<std::int64_t>(value);
}

const wchar_t* methodVerb(RestMethod method) noexcept
{
    switch (method) {
    case RestMethod::Get: return L"GET";
    case RestMethod::Post: return L"POST";
    case RestMethod::Delete: return L"DELETE";
    }
    return L"GET";
}

}

RestConnection::RestConnection(
    std::wstring host, AuthHeaderSource authorizationHeader, std::string applicationVersion)
    : host_(std::move(host)),
      authorizationHeader_(std::move(authorizationHeader)),
      applicationVersion_(std::move(applicationVersion))
{
}

RestConnection::~RestConnection()
{
    closeHandles();
}

void RestConnection::closeHandles() noexcept
{
    if (connection_ != nullptr)
        WinHttpCloseHandle(static_cast<HINTERNET>(connection_));
    if (session_ != nullptr)
        WinHttpCloseHandle(static_cast<HINTERNET>(session_));
    connection_ = nullptr;
    session_ = nullptr;
}

bool canRetryRequest(RestMethod method, bool connectionWasReused, const RestResponse& response) noexcept
{
    return method == RestMethod::Get && connectionWasReused && response.httpStatus == 0 &&
        !response.networkError.empty();
}

RestResponse RestConnection::send(const RestRequest& restRequest)
{
    const bool connectionWasReused = connection_ != nullptr;
    RestResponse result = sendOnce(restRequest);
    // A keep-alive connection that the server closed fails before any status is read. POST and
    // DELETE are not repeated, because the server may have processed them.
    if (canRetryRequest(restRequest.method, connectionWasReused, result))
        result = sendOnce(restRequest);
    return result;
}

RestResponse RestConnection::sendOnce(const RestRequest& restRequest)
{
    RestResponse result;
    if (session_ == nullptr) {
        const std::wstring agent = L"xScal ModBrowser/" + widenAscii(applicationVersion_);
        session_ = WinHttpOpen(agent.c_str(), WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
            WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
        if (session_ == nullptr) {
            result.networkError = describeFailure("WinHttpOpen", GetLastError());
            return result;
        }
        WinHttpSetTimeouts(static_cast<HINTERNET>(session_), kConnectTimeoutMs, kConnectTimeoutMs,
            kIoTimeoutMs, kIoTimeoutMs);
        connection_ = WinHttpConnect(static_cast<HINTERNET>(session_), host_.c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0);
        if (connection_ == nullptr) {
            result.networkError = describeFailure("WinHttpConnect", GetLastError());
            closeHandles();
            return result;
        }
    }

    HINTERNET request = WinHttpOpenRequest(static_cast<HINTERNET>(connection_),
        methodVerb(restRequest.method), widenAscii(restRequest.target).c_str(), nullptr,
        WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
    if (request == nullptr) {
        result.networkError = describeFailure("WinHttpOpenRequest", GetLastError());
        closeHandles();
        return result;
    }

    DWORD redirectPolicy = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
    WinHttpSetOption(request, WINHTTP_OPTION_REDIRECT_POLICY, &redirectPolicy, sizeof(redirectPolicy));
    // Older WinHTTP and Wine builds refuse this option; the response then arrives uncompressed.
    DWORD decompression = WINHTTP_DECOMPRESSION_FLAG_ALL;
    WinHttpSetOption(request, WINHTTP_OPTION_DECOMPRESSION, &decompression, sizeof(decompression));

    const std::string credential = authorizationHeader_ ? authorizationHeader_() : std::string{};
    const std::wstring headers =
        widenAscii(buildRestHeaders(credential, applicationVersion_, !restRequest.body.empty()));
    const DWORD bodySize = static_cast<DWORD>(restRequest.body.size());
    bool received = WinHttpSendRequest(request, headers.c_str(), static_cast<DWORD>(headers.size()),
                        bodySize == 0 ? WINHTTP_NO_REQUEST_DATA : const_cast<char*>(restRequest.body.data()),
                        bodySize, bodySize, 0) != 0;
    if (!received)
        result.networkError = describeFailure("WinHttpSendRequest", GetLastError());
    else if (!WinHttpReceiveResponse(request, nullptr)) {
        result.networkError = describeFailure("WinHttpReceiveResponse", GetLastError());
        received = false;
    }

    if (received) {
        DWORD status = 0;
        DWORD statusSize = sizeof(status);
        if (!WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                WINHTTP_HEADER_NAME_BY_INDEX, &status, &statusSize, WINHTTP_NO_HEADER_INDEX)) {
            result.networkError = describeFailure("WinHttpQueryHeaders", GetLastError());
            received = false;
        } else {
            result.httpStatus = static_cast<int>(status);
            result.dailyRemaining = readNumberHeader(request, L"X-RL-Daily-Remaining");
            result.hourlyRemaining = readNumberHeader(request, L"X-RL-Hourly-Remaining");
        }
    }

    while (received) {
        DWORD available = 0;
        if (!WinHttpQueryDataAvailable(request, &available)) {
            result.networkError = describeFailure("WinHttpQueryDataAvailable", GetLastError());
            break;
        }
        if (available == 0)
            break;
        if (result.body.size() + available > kMaxResponseBytes) {
            result.networkError = "Response is larger than " + std::to_string(kMaxResponseBytes) + " bytes";
            break;
        }
        const std::size_t offset = result.body.size();
        result.body.resize(offset + available);
        DWORD read = 0;
        if (!WinHttpReadData(request, result.body.data() + offset, available, &read)) {
            result.networkError = describeFailure("WinHttpReadData", GetLastError());
            result.body.resize(offset);
            break;
        }
        result.body.resize(offset + read);
    }

    WinHttpCloseHandle(request);
    // After a failure the connection may be in an unknown state.
    if (!result.networkError.empty())
        closeHandles();
    return result;
}

}
