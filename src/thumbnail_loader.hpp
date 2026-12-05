#pragma once

#include "browser_settings.hpp"
#include "image_download.hpp"
#include "thumbnail_data.hpp"
#include "thumbnail_store.hpp"

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <vector>

namespace fallout76::modBrowser {

// How many distinct thumbnailFailed reasons are written to the log.
inline constexpr std::size_t kMaxLoggedReasons = 5;
// Threads that download and decode thumbnails. Each has its own connection.
inline constexpr std::size_t kThumbnailWorkerCount = 3;
// Payloads kept per mode. A page must fit, or showing the same page again would decode
// its oldest thumbnails again.
inline constexpr std::size_t kRecentPayloadCapacity =
    std::max(kMemoryThumbnailCount, static_cast<std::size_t>(kMaxPageSize));

struct ThumbnailRequest final {
    std::int64_t modId{};
    std::string url;
};

// A thumbnail ready for content.setThumbnail().
struct ReadyThumbnail final {
    std::int64_t modId{};
    // false: payload is the base64 of a SWF file made by encodeImageSwf() ("encoded").
    // true: payload is "320,180,<base64 of ARGB pixels>" ("bgra").
    bool bgra{};
    std::string payload;
};

// Downloads, caches and decodes the thumbnails of the page that the window
// shows, on kThumbnailWorkerCount worker threads that share one queue. The movie
// thread calls showPage(), cancel(), reportDecodeFailure() (from the native
// thumbnailFailed callback, which only queues work), takeReady() and the
// logging functions; none of them waits for the network or for WIC.
//
// Only the newest page counts. showPage() drops the queued work and the ready
// thumbnails of the page before it. A download that is already running when the
// page changes is finished and its thumbnail is dropped.
//
// Created once and never deleted in the plugin: the destructor joins the
// workers, which can be inside a download of up to 20 seconds.
class ThumbnailLoader final {
public:
    ThumbnailLoader(std::wstring directory, std::string applicationVersion);
    ~ThumbnailLoader();
    ThumbnailLoader(const ThumbnailLoader&) = delete;
    ThumbnailLoader& operator=(const ThumbnailLoader&) = delete;

    // Forgets the pages and returns to "encoded" mode. Call when the movie loads or unloads.
    void startSession();
    // Replaces the wanted thumbnails. Mods without a URL are skipped.
    void showPage(const std::vector<ThumbnailRequest>& mods);
    // Drops the queued work, the ready thumbnails and the URLs of the current page,
    // so nothing more is downloaded or delivered until the next showPage(). Call
    // when the window closes. Keeps the "bgra" or "encoded" mode of the session.
    void cancel();
    // The SWF could not show the thumbnail of this mod. `reason` is the text from
    // the SWF; it is logged when it is one of the first kMaxLoggedReasons distinct
    // ones. A reason that starts with "encoded:" or is empty switches the session
    // to "bgra" and sends this mod again as pixels. A reason that starts with
    // "bgra:" means the pixels failed too; nothing is sent again.
    void reportDecodeFailure(std::int64_t modId, std::string_view reason);

    // True when the session sends "bgra" pixels, after reportDecodeFailure() or
    // switchToBgra().
    [[nodiscard]] bool isBgraOnly();
    // The SWF could not show an encoded SWF image of the details view: send pixels
    // from now on. Logs the switch once.
    void switchToBgra();
    // Moves up to maxCount ready thumbnails of the current page into `out`.
    // Encoded ones that became obsolete by a switch to "bgra" go back to the worker.
    void takeReady(std::size_t maxCount, std::vector<ReadyThumbnail>& out);
    // Counts a setThumbnail() call that the movie thread made.
    void noteSent(bool bgra);
    // Counts a setThumbnail() call that failed.
    void noteSendFailure(std::int64_t modId);

    // Log lines from the worker and the other functions, without the "[thumb]" tag.
    [[nodiscard]] std::vector<std::string> takeLogLines();
    // The counts line when the counts differ from the last call that returned one.
    [[nodiscard]] std::optional<std::string> takeChangedSummary();

private:
    struct WorkItem final {
        ThumbnailRequest request;
        bool forceBgra{};
    };
    struct ReadyEntry final {
        ReadyThumbnail thumbnail;
        std::string url;
    };
    struct Counters final {
        std::atomic<std::uint32_t> downloaded{};
        std::atomic<std::uint32_t> cacheHits{};
        std::atomic<std::uint32_t> sentEncoded{};
        std::atomic<std::uint32_t> sentBgra{};
        std::atomic<std::uint32_t> failures{};
    };

    void runWorker();
    void processItem(const WorkItem& item, std::uint64_t generation, bool bgra,
        ImageDownloader& downloader);
    // Reads the file from the thumbnail folder. Returns false when there is none.
    [[nodiscard]] bool readCachedFile(const ThumbnailRequest& request, std::string& bytes,
        ImageFormat& format);
    // Downloads the file. The caller saves it after it decoded. Returns false after
    // counting and logging the failure.
    [[nodiscard]] bool downloadFile(const ThumbnailRequest& request, ImageDownloader& downloader,
        std::string& bytes, ImageFormat& format);
    // Queues the payload of the mod in the given mode if it is in memory. Returns true then.
    [[nodiscard]] bool publishFromMemory(
        const ThumbnailRequest& request, std::uint64_t generation, bool bgra);
    // Queues the thumbnail unless a newer page has been shown since `generation`.
    void publish(std::uint64_t generation, ReadyThumbnail ready, const std::string& url);
    // Counts a failure and logs it unless a failure of the same kind was logged.
    void reportFailure(const std::string& kind, const std::string& line);
    // The following two need mutex_.
    void logLocked(std::string line);
    // Adds the line unless a line with the same key was added before.
    void logOnceLocked(const std::string& key, std::string line);

    ThumbnailStore store_;
    const std::string applicationVersion_;
    Counters counters_;

    std::mutex mutex_;
    std::condition_variable wake_;
    std::vector<std::thread> workers_;
    bool stopping_{};
    std::uint64_t generation_{};
    bool bgraOnly_{};
    bool modeLogged_{};
    // URL of every mod of the current page.
    std::unordered_map<std::int64_t, std::string> pageUrls_;
    GenerationQueue<WorkItem> work_;
    GenerationQueue<ReadyEntry> ready_;
    // Payloads of "bgra" mode and of "encoded" mode (base64 of the SWF).
    RecentPayloads recentPayloads_{kRecentPayloadCapacity};
    RecentPayloads recentSwfPayloads_{kRecentPayloadCapacity};
    std::set<std::string> loggedReasons_;
    std::vector<std::string> logLines_;
    // Keys of the logged failure types and first results; kept for the process.
    std::set<std::string> loggedOnce_;
    std::string lastSummary_;
};

}
