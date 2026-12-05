#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>

namespace fallout76::modBrowser {

struct FileDownloadResult final {
    // 0 when no HTTP response was received.
    int httpStatus{};
    std::uint64_t bytes{};
    bool cancelled{};
    // Empty when the whole file was written. Never holds the URL, which carries a download token.
    std::string error;
};

// Called after each chunk with the bytes written so far and the size the server announced
// (-1 when it sent no Content-Length).
using DownloadProgress = std::function<void(std::uint64_t received, std::int64_t total)>;

// The function the install worker calls, so tests can replace the network.
using FileDownloader = std::function<FileDownloadResult(std::string_view url,
    const std::wstring& partPath, std::int64_t expectedSize, const std::atomic<bool>& cancel,
    const DownloadProgress& progress)>;

// GETs the URL with WinHTTP and streams the body to partPath (created or replaced). Only URLs that
// parseDownloadUrl() accepts are requested; up to 3 redirects are followed, each target checked the
// same way, and no login token or apikey header is sent. An expectedSize above 0 is compared with the
// Content-Length and with the bytes written. The partial file is deleted on a failure or a cancel.
// `cancel` is read after every chunk.
[[nodiscard]] FileDownloadResult downloadFile(std::string_view url, const std::wstring& partPath,
    std::int64_t expectedSize, const std::atomic<bool>& cancel, const DownloadProgress& progress,
    std::string_view applicationVersion);

}
