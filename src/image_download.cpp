#include "image_download.hpp"

#include "thumbnail_data.hpp"

#include <Windows.h>
#include <winhttp.h>

#include <algorithm>

namespace fallout76::modBrowser {
namespace {

constexpr int kConnectTimeoutMs = 5'000;
constexpr int kIoTimeoutMs = 15'000;
// The timeouts above apply to each call, so a server that sends a few bytes
// every few seconds could keep one download open for minutes. This is the
// limit for the whole download, from the request to the last byte.
constexpr ULONGLONG kTotalTimeoutMs = 20'000;
constexpr std::size_t kMaxImageBytes = 4 * 1024 * 1024;

std::wstring widenAscii(std::string_view text)
{
    return std::wstring{text.begin(), text.end()};
}

std::string describeFailure(const char* call, DWORD error)
{
    return std::string{call} + " failed with error " + std::to_string(error);
}

// Sets the receive timeout of the request to the time left before the deadline,
// at most kIoTimeoutMs. Returns false when the deadline has passed.
bool limitReceiveTimeout(HINTERNET request, ULONGLONG deadline)
{
    const ULONGLONG now = GetTickCount64();
    if (now >= deadline)
        return false;
    DWORD timeout = static_cast<DWORD>(std::min<ULONGLONG>(deadline - now, kIoTimeoutMs));
    WinHttpSetOption(request, WINHTTP_OPTION_RECEIVE_TIMEOUT, &timeout, sizeof(timeout));
    return true;
}

std::string describeDeadline()
{
    return "download took longer than " + std::to_string(kTotalTimeoutMs / 1000) + " seconds";
}

std::string readContentType(HINTERNET request)
{
    wchar_t buffer[128];
    DWORD size = sizeof(buffer);
    if (!WinHttpQueryHeaders(request, WINHTTP_QUERY_CONTENT_TYPE, WINHTTP_HEADER_NAME_BY_INDEX, buffer,
            &size, WINHTTP_NO_HEADER_INDEX))
        return {};
    std::string type;
    for (DWORD i = 0; i < size / sizeof(wchar_t) && buffer[i] != L'\0'; ++i)
        type += buffer[i] < 0x80 ? static_cast<char>(buffer[i]) : '?';
    return type;
}

}

ImageDownloader::ImageDownloader(std::string applicationVersion)
    : applicationVersion_(std::move(applicationVersion))
{
}

ImageDownloader::~ImageDownloader()
{
    closeConnection();
    if (session_ != nullptr)
        WinHttpCloseHandle(static_cast<HINTERNET>(session_));
}

void ImageDownloader::closeConnection() noexcept
{
    if (connection_ != nullptr)
        WinHttpCloseHandle(static_cast<HINTERNET>(connection_));
    connection_ = nullptr;
    connectedHost_.clear();
}

ImageDownload ImageDownloader::download(std::string_view url)
{
    ImageDownload result;
    const ULONGLONG deadline = GetTickCount64() + kTotalTimeoutMs;
    std::string host;
    std::string target;
    if (!parseThumbnailUrl(url, host, target)) {
        result.error = "URL is not an https URL on a nexusmods.com host";
        return result;
    }

    if (session_ == nullptr) {
        const std::wstring agent = L"xScal ModBrowser/" + widenAscii(applicationVersion_);
        session_ = WinHttpOpen(agent.c_str(), WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
            WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
        if (session_ == nullptr) {
            result.error = describeFailure("WinHttpOpen", GetLastError());
            return result;
        }
        WinHttpSetTimeouts(static_cast<HINTERNET>(session_), kConnectTimeoutMs, kConnectTimeoutMs,
            kIoTimeoutMs, kIoTimeoutMs);
    }
    if (connection_ == nullptr || connectedHost_ != host) {
        closeConnection();
        connection_ = WinHttpConnect(static_cast<HINTERNET>(session_), widenAscii(host).c_str(),
            INTERNET_DEFAULT_HTTPS_PORT, 0);
        if (connection_ == nullptr) {
            result.error = describeFailure("WinHttpConnect", GetLastError());
            return result;
        }
        connectedHost_ = host;
    }

    HINTERNET request = WinHttpOpenRequest(static_cast<HINTERNET>(connection_), L"GET",
        widenAscii(target).c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
        WINHTTP_FLAG_SECURE);
    if (request == nullptr) {
        result.error = describeFailure("WinHttpOpenRequest", GetLastError());
        closeConnection();
        return result;
    }

    // A redirect could lead to a host that parseThumbnailUrl() would refuse.
    DWORD redirectPolicy = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
    WinHttpSetOption(request, WINHTTP_OPTION_REDIRECT_POLICY, &redirectPolicy, sizeof(redirectPolicy));

    limitReceiveTimeout(request, deadline);
    bool received = WinHttpSendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
                        WINHTTP_NO_REQUEST_DATA, 0, 0, 0) != 0;
    if (!received) {
        result.error = describeFailure("WinHttpSendRequest", GetLastError());
    } else if (!limitReceiveTimeout(request, deadline)) {
        result.error = describeDeadline();
        received = false;
    } else if (!WinHttpReceiveResponse(request, nullptr)) {
        result.error = describeFailure("WinHttpReceiveResponse", GetLastError());
        received = false;
    }

    if (received) {
        DWORD status = 0;
        DWORD statusSize = sizeof(status);
        if (!WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                WINHTTP_HEADER_NAME_BY_INDEX, &status, &statusSize, WINHTTP_NO_HEADER_INDEX)) {
            result.error = describeFailure("WinHttpQueryHeaders", GetLastError());
            received = false;
        } else {
            result.httpStatus = static_cast<int>(status);
            result.contentType = readContentType(request);
        }
    }

    while (received && result.httpStatus == 200) {
        if (!limitReceiveTimeout(request, deadline)) {
            result.error = describeDeadline();
            break;
        }
        DWORD available = 0;
        if (!WinHttpQueryDataAvailable(request, &available)) {
            result.error = describeFailure("WinHttpQueryDataAvailable", GetLastError());
            break;
        }
        if (available == 0)
            break;
        if (result.body.size() + available > kMaxImageBytes) {
            result.error = "image is larger than " + std::to_string(kMaxImageBytes) + " bytes";
            break;
        }
        const std::size_t offset = result.body.size();
        result.body.resize(offset + available);
        DWORD read = 0;
        if (!WinHttpReadData(request, result.body.data() + offset, available, &read)) {
            result.error = describeFailure("WinHttpReadData", GetLastError());
            result.body.resize(offset);
            break;
        }
        result.body.resize(offset + read);
    }

    // A connection that closes early ends the loop like the end of the body does.
    if (received && result.httpStatus == 200 && result.error.empty()) {
        DWORD declaredLength = 0;
        DWORD lengthSize = sizeof(declaredLength);
        if (WinHttpQueryHeaders(request, WINHTTP_QUERY_CONTENT_LENGTH | WINHTTP_QUERY_FLAG_NUMBER,
                WINHTTP_HEADER_NAME_BY_INDEX, &declaredLength, &lengthSize, WINHTTP_NO_HEADER_INDEX) &&
            declaredLength != result.body.size())
            result.error = "body has " + std::to_string(result.body.size()) + " bytes, Content-Length is " +
                std::to_string(declaredLength);
    }

    WinHttpCloseHandle(request);
    // After a failure the connection may be in an unknown state.
    if (!result.error.empty())
        closeConnection();
    return result;
}

}
