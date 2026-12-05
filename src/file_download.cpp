#include "file_download.hpp"

#include "download_link.hpp"
#include "file_io.hpp"
#include "ui_text.hpp"

#include <Windows.h>
#include <winhttp.h>

#include <cstdlib>
#include <vector>

namespace fallout76::modBrowser {
namespace {

constexpr int kConnectTimeoutMs = 10'000;
// A stalled connection holds the worker for this long before a cancel takes effect.
constexpr int kIoTimeoutMs = 15'000;
constexpr int kMaxRedirects = 3;
constexpr std::size_t kChunkBytes = 256 * 1024;

class WinHttpHandle final {
public:
    WinHttpHandle() = default;
    explicit WinHttpHandle(HINTERNET handle) : handle_(handle) {}
    WinHttpHandle(const WinHttpHandle&) = delete;
    WinHttpHandle& operator=(const WinHttpHandle&) = delete;
    ~WinHttpHandle()
    {
        if (handle_ != nullptr)
            WinHttpCloseHandle(handle_);
    }
    [[nodiscard]] HINTERNET get() const noexcept { return handle_; }
    [[nodiscard]] explicit operator bool() const noexcept { return handle_ != nullptr; }
    void reset(HINTERNET handle = nullptr) noexcept
    {
        if (handle_ != nullptr)
            WinHttpCloseHandle(handle_);
        handle_ = handle;
    }

private:
    HINTERNET handle_{};
};

class OutputFile final {
public:
    OutputFile() = default;
    OutputFile(const OutputFile&) = delete;
    OutputFile& operator=(const OutputFile&) = delete;
    ~OutputFile() { close(); }
    bool open(const std::wstring& path)
    {
        handle_ = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
            FILE_ATTRIBUTE_NORMAL, nullptr);
        return handle_ != INVALID_HANDLE_VALUE;
    }
    bool write(const char* data, DWORD size)
    {
        DWORD written = 0;
        return WriteFile(handle_, data, size, &written, nullptr) != 0 && written == size;
    }
    void close() noexcept
    {
        if (handle_ != INVALID_HANDLE_VALUE)
            CloseHandle(handle_);
        handle_ = INVALID_HANDLE_VALUE;
    }

private:
    HANDLE handle_{INVALID_HANDLE_VALUE};
};

std::string describeFailure(const char* call, DWORD error)
{
    return std::string{call} + " failed with error " + std::to_string(error);
}

std::wstring widenAscii(std::string_view text)
{
    return std::wstring{text.begin(), text.end()};
}

std::int64_t readContentLength(HINTERNET request)
{
    wchar_t buffer[32];
    DWORD size = sizeof(buffer);
    if (!WinHttpQueryHeaders(request, WINHTTP_QUERY_CONTENT_LENGTH, WINHTTP_HEADER_NAME_BY_INDEX,
            buffer, &size, WINHTTP_NO_HEADER_INDEX))
        return -1;
    wchar_t* end = nullptr;
    const long long value = std::wcstoll(buffer, &end, 10);
    return end == buffer || value < 0 ? -1 : static_cast<std::int64_t>(value);
}

// Returns the Location header of a redirect, or an empty string.
std::string readLocation(HINTERNET request)
{
    DWORD size = 0;
    WinHttpQueryHeaders(request, WINHTTP_QUERY_LOCATION, WINHTTP_HEADER_NAME_BY_INDEX,
        WINHTTP_NO_OUTPUT_BUFFER, &size, WINHTTP_NO_HEADER_INDEX);
    if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || size == 0)
        return {};
    std::wstring wide(size / sizeof(wchar_t) + 1, L'\0');
    if (!WinHttpQueryHeaders(request, WINHTTP_QUERY_LOCATION, WINHTTP_HEADER_NAME_BY_INDEX,
            wide.data(), &size, WINHTTP_NO_HEADER_INDEX))
        return {};
    wide.resize(size / sizeof(wchar_t));
    std::string location;
    for (const wchar_t c : wide)
        location += c < 0x80 ? static_cast<char>(c) : '?';
    return location;
}

bool isRedirectStatus(int status) noexcept
{
    return status == 301 || status == 302 || status == 303 || status == 307 || status == 308;
}

}

FileDownloadResult downloadFile(std::string_view url, const std::wstring& partPath,
    std::int64_t expectedSize, const std::atomic<bool>& cancel, const DownloadProgress& progress,
    std::string_view applicationVersion)
{
    FileDownloadResult result;
    const std::wstring agent = L"xScal ModBrowser/" + widenAscii(applicationVersion);
    const WinHttpHandle session{WinHttpOpen(agent.c_str(), WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
        WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0)};
    if (!session) {
        result.error = describeFailure("WinHttpOpen", GetLastError());
        return result;
    }
    WinHttpSetTimeouts(session.get(), kConnectTimeoutMs, kConnectTimeoutMs, kIoTimeoutMs, kIoTimeoutMs);

    std::string currentUrl{url};
    WinHttpHandle connection;
    WinHttpHandle request;
    bool responseReady = false;
    for (int redirects = 0;; ++redirects) {
        std::string host;
        std::string target;
        if (!parseDownloadUrl(currentUrl, host, target)) {
            result.error = redirects == 0
                ? "The download link is not an https URL on a nexusmods.com or nexus-cdn.com host"
                : "A redirect points outside nexusmods.com and nexus-cdn.com";
            return result;
        }
        // The request of the previous redirect is closed before its connection.
        request.reset();
        connection.reset(WinHttpConnect(session.get(), widenAscii(host).c_str(),
            INTERNET_DEFAULT_HTTPS_PORT, 0));
        if (!connection) {
            result.error = describeFailure("WinHttpConnect", GetLastError());
            return result;
        }
        request.reset(WinHttpOpenRequest(connection.get(), L"GET", widenAscii(target).c_str(),
            nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE));
        if (!request) {
            result.error = describeFailure("WinHttpOpenRequest", GetLastError());
            return result;
        }
        // Redirects are followed by hand so that every target passes parseDownloadUrl().
        DWORD redirectPolicy = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
        WinHttpSetOption(request.get(), WINHTTP_OPTION_REDIRECT_POLICY, &redirectPolicy,
            sizeof(redirectPolicy));
        if (!WinHttpSendRequest(request.get(), WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA,
                0, 0, 0)) {
            result.error = describeFailure("WinHttpSendRequest", GetLastError());
            return result;
        }
        if (!WinHttpReceiveResponse(request.get(), nullptr)) {
            result.error = describeFailure("WinHttpReceiveResponse", GetLastError());
            return result;
        }
        DWORD status = 0;
        DWORD statusSize = sizeof(status);
        if (!WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                WINHTTP_HEADER_NAME_BY_INDEX, &status, &statusSize, WINHTTP_NO_HEADER_INDEX)) {
            result.error = describeFailure("WinHttpQueryHeaders", GetLastError());
            return result;
        }
        result.httpStatus = static_cast<int>(status);
        if (!isRedirectStatus(result.httpStatus)) {
            responseReady = true;
            break;
        }
        if (redirects >= kMaxRedirects) {
            result.error = "Too many redirects";
            return result;
        }
        const std::string location = readLocation(request.get());
        if (location.empty()) {
            result.error = "A redirect has no Location header";
            return result;
        }
        currentUrl = resolveRedirectLocation(location, host);
    }
    if (!responseReady)
        return result;
    if (result.httpStatus != 200) {
        result.error = uiText(
            "msg_download_http", "The download server returned HTTP {0}", {std::to_string(result.httpStatus)});
        return result;
    }

    const std::int64_t announced = readContentLength(request.get());
    if (expectedSize > 0 && announced >= 0 && announced != expectedSize) {
        result.error = uiText("msg_download_size", "The download is {0} bytes but the file list says {1}",
            {std::to_string(announced), std::to_string(expectedSize)});
        return result;
    }

    OutputFile output;
    if (!output.open(partPath)) {
        result.error = "Could not create " + toUtf8(partPath);
        return result;
    }
    std::vector<char> buffer(kChunkBytes);
    progress(0, announced > 0 ? announced : expectedSize);
    for (;;) {
        if (cancel.load(std::memory_order_acquire)) {
            result.cancelled = true;
            break;
        }
        DWORD read = 0;
        if (!WinHttpReadData(request.get(), buffer.data(), static_cast<DWORD>(buffer.size()), &read)) {
            result.error = describeFailure("WinHttpReadData", GetLastError());
            break;
        }
        if (read == 0)
            break;
        if (!output.write(buffer.data(), read)) {
            result.error = "Could not write " + toUtf8(partPath);
            break;
        }
        result.bytes += read;
        progress(result.bytes, announced > 0 ? announced : expectedSize);
    }
    output.close();

    if (result.error.empty() && !result.cancelled) {
        if (announced >= 0 && result.bytes != static_cast<std::uint64_t>(announced))
            result.error = uiText("msg_download_short", "The download ended after {0} of {1} bytes",
                {std::to_string(result.bytes), std::to_string(announced)});
        else if (expectedSize > 0 && result.bytes != static_cast<std::uint64_t>(expectedSize))
            result.error = uiText("msg_download_size", "The download is {0} bytes but the file list says {1}",
                {std::to_string(result.bytes), std::to_string(expectedSize)});
    }
    if (!result.error.empty() || result.cancelled)
        DeleteFileW(partPath.c_str());
    return result;
}

}
