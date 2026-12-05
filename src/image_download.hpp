#pragma once

#include <string>
#include <string_view>

namespace fallout76::modBrowser {

struct ImageDownload final {
    // 0 when no HTTP response was received.
    int httpStatus{};
    std::string body;
    std::string contentType;
    // Not empty when the URL was rejected or the exchange failed before the
    // body was read completely.
    std::string error;
};

// Downloads images over HTTPS with WinHTTP. Only URLs that pass
// parseThumbnailUrl() are requested, and redirects are not followed, so a
// response from another host is never read. The WinHTTP session and the
// connection to the last host stay open between downloads.
//
// A download is aborted with an error after 20 seconds in total, and when the
// body is shorter than its Content-Length. One instance belongs to one thread.
class ImageDownloader final {
public:
    explicit ImageDownloader(std::string applicationVersion);
    ~ImageDownloader();
    ImageDownloader(const ImageDownloader&) = delete;
    ImageDownloader& operator=(const ImageDownloader&) = delete;

    [[nodiscard]] ImageDownload download(std::string_view url);

private:
    void closeConnection() noexcept;

    std::string applicationVersion_;
    void* session_{};
    void* connection_{};
    std::string connectedHost_;
};

}
