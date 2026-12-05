#pragma once

#include "image_download.hpp"
#include "mod_page.hpp"
#include "thumbnail_data.hpp"
#include "thumbnail_store.hpp"

#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <set>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace fallout76::modBrowser {

// At most this many images are sent for one mod.
inline constexpr int kMaxDetailImages = 5;
// Index 0 is the cover image, the others are gallery images.
inline constexpr int kDetailCoverWidth = 960;
inline constexpr int kDetailCoverHeight = 540;
inline constexpr int kDetailGalleryWidth = 640;
inline constexpr int kDetailGalleryHeight = 360;
// Threads that download and decode the images of one mod.
inline constexpr std::size_t kDetailWorkerCount = 2;
// Files kept in the details image folder.
inline constexpr std::size_t kMaxDetailImageFiles = 60;
// thumbnailFailed reasons of the details view start with this text, followed
// by "encoded:" or "bgra:".
inline constexpr std::string_view kDetailReasonPrefix = "detail:";
inline constexpr std::string_view kDetailEncodedReasonPrefix = "detail:encoded:";

struct ImageSize final {
    int width{};
    int height{};

    [[nodiscard]] bool operator==(const ImageSize&) const noexcept = default;
};

// The size an image of the details view is cropped (cover) and scaled to:
// 960x540 for index 0, 640x360 for every other index.
[[nodiscard]] ImageSize detailImageSize(int index) noexcept;

// The URLs to download, in index order: the large thumbnail (or the picture
// when there is no large thumbnail), then the gallery URLs. URLs that are empty,
// repeated or not allowed by isAllowedThumbnailUrl() are skipped; at most
// kMaxDetailImages are returned.
[[nodiscard]] std::vector<std::string> collectDetailImageUrls(
    const ModDetails& details, const std::vector<std::string>& galleryUrls = {});

// An image ready for content.setDetailImage().
struct ReadyDetailImage final {
    std::int64_t modId{};
    int index{};
    // false: payload is the base64 of a SWF file made by encodeImageSwf().
    // true: payload is "<width>,<height>,<base64 of ARGB pixels>".
    bool bgra{};
    std::string payload;
};

// Downloads, caches and decodes the images of the mod that the details view
// shows, on kDetailWorkerCount worker threads that share one queue. The movie thread calls show(), cancel(),
// reportFailure(), takeReady() and takeLogLines(); none of them waits for the
// network or for WIC.
//
// Only the newest mod counts. show() and cancel() drop the queued work and the
// ready images of the mod before.
//
// Created once and never deleted in the plugin: the destructor joins the
// workers, which can be inside a download of up to 20 seconds.
class DetailImageLoader final {
public:
    DetailImageLoader(std::wstring directory, std::string applicationVersion);
    ~DetailImageLoader();
    DetailImageLoader(const DetailImageLoader&) = delete;
    DetailImageLoader& operator=(const DetailImageLoader&) = delete;

    // Forgets the mod and returns to "encoded" mode. Call when the movie loads or unloads.
    void startSession();
    // Replaces the wanted images. urls[i] is image index i. bgraFromThumbnails:
    // the thumbnails of this session already switched to "bgra"; the images are then
    // sent as pixels directly, and so is every later mod of the session.
    void show(std::int64_t modId, const std::vector<std::string>& urls, bool bgraFromThumbnails);
    // Drops the queued and ready images. Call when the window closes.
    void cancel();
    // The SWF could not show an image of this mod. `reason` is the text from the
    // SWF; it is logged when it is one of the first 5 distinct ones.
    // A reason that starts with "detail:encoded:" switches the session to "bgra" and
    // queues the images of the current mod again as pixels. Other reasons are only
    // logged: "detail:bgra:" means the pixels failed too, and sending them again
    // would fail again.
    void reportFailure(std::int64_t modId, std::string_view reason);
    // Moves the oldest ready image of the current mod into `image`. Returns false
    // when there is none.
    [[nodiscard]] bool takeReady(ReadyDetailImage& image);
    // Counts a setDetailImage() call that the movie thread made.
    void noteSent(bool bgra);
    // Counts a setDetailImage() call that failed.
    void noteSendFailure(std::int64_t modId, int index);
    [[nodiscard]] bool isBgraOnly();
    // Log lines from the worker and the other functions, without the "[details]" tag.
    [[nodiscard]] std::vector<std::string> takeLogLines();

private:
    struct WorkItem final {
        std::int64_t modId{};
        int index{};
        std::string url;
    };

    void runWorker();
    void processItem(const WorkItem& item, std::uint64_t generation, bool bgra,
        ImageDownloader& downloader);
    // Reads the file from the details folder. Returns false when there is none.
    [[nodiscard]] bool readCachedFile(const WorkItem& item, std::string& bytes, ImageFormat& format);
    // Downloads the file. The caller saves it after it decoded. Returns false after logging the
    // failure.
    [[nodiscard]] bool downloadFile(const WorkItem& item, ImageDownloader& downloader,
        std::string& bytes, ImageFormat& format);
    // Queues the work for the mod under a new generation. Needs mutex_.
    void queueLocked(std::int64_t modId, const std::vector<std::string>& urls);
    void reportProblem(const std::string& kind, const std::string& line);
    // The following need mutex_.
    void logLocked(std::string line);
    void logOnceLocked(const std::string& key, std::string line);

    ThumbnailStore store_;
    const std::string applicationVersion_;

    std::mutex mutex_;
    std::condition_variable wake_;
    std::vector<std::thread> workers_;
    bool stopping_{};
    std::uint64_t generation_{};
    bool bgraOnly_{};
    std::int64_t currentModId_{};
    std::vector<std::string> currentUrls_;
    GenerationQueue<WorkItem> work_;
    GenerationQueue<ReadyDetailImage> ready_;
    std::set<std::string> loggedReasons_;
    std::vector<std::string> logLines_;
    // Keys of the first-event lines; cleared by startSession().
    std::set<std::string> loggedFirst_;
    // Keys of the logged failure types; kept for the process.
    std::set<std::string> loggedFailures_;
};

}
