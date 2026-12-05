#pragma once

#include "account_client.hpp"
#include "account_worker.hpp"
#include "file_download.hpp"
#include "install_paths.hpp"
#include "install_record.hpp"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace fallout76::modBrowser {

// Sends one REST request and returns the response. Called on the worker thread only.
using LinkFetcher = std::function<RestResponse(const RestRequest&)>;
// Seconds since 1970-01-01 UTC.
using UnixClock = std::function<std::int64_t()>;

// Download progress events are sent at most this often; other events are always sent.
inline constexpr std::uint64_t kProgressIntervalMs = 250;

// One event for ModBrowser.swf setInstallProgress().
struct InstallProgress final {
    std::int64_t modId{};
    std::int64_t fileId{};
    // "download", "extract", "install", "done", "error" or "cancelled".
    std::string stage;
    std::uint64_t received{};
    // 0 when the size is not known.
    std::int64_t total{};
    std::string error;
    std::vector<std::string> skipped;
    std::vector<std::string> archives;
};

// {"modId":287,"fileId":1,"stage":"download","received":123,"total":456,"error":"",
//  "skipped":["dxgi.dll"],"archives":["SFE - Main.ba2"]}
[[nodiscard]] std::string writeInstallProgressJson(const InstallProgress& progress);

// "2026-10-17T12:00:00Z"
[[nodiscard]] std::string formatIsoUtc(std::int64_t unixSeconds);

// The end of one uninstall, for ModBrowser.swf setActionResult() with action "uninstall".
struct UninstallResult final {
    std::int64_t modId{};
    // Empty on success, also when some files wait for the next start to be deleted.
    std::string error;
};

// What the window knows about the file to install.
struct InstallJob final {
    std::int64_t modId{};
    std::int64_t fileId{};
    std::string version;
    // From the file list; 0 when unknown.
    std::int64_t sizeBytes{};
    // fileNameFromUri() of the file; empty when the uri is not a file name.
    std::string fileNameHint;
    // groupId of the file in the Nexus file list; 0 when unknown.
    std::int64_t groupId{};
};

// Downloads and installs mod files, and uninstalls them, one job at a time on a worker thread, so the
// movie thread never waits for the network or the disk. It owns the install record.
//
// The movie thread reads the results with takeProgress(), takeUninstallResults(),
// takeRecordIfChanged() and takeLogLines(). The worker does not call the host log itself.
class InstallWorker final {
public:
    InstallWorker(InstallPaths paths, LinkFetcher linkFetcher, FileDownloader downloader,
        MillisecondClock clock, UnixClock unixClock);
    ~InstallWorker();
    InstallWorker(const InstallWorker&) = delete;
    InstallWorker& operator=(const InstallWorker&) = delete;

    // Reads the install record and runs the pending removals and replaces. Call once, before
    // start(), at plugin load.
    void loadRecordAndApplyPending();
    // Starts the worker thread. Tests leave it out and call runNextJob().
    void start();

    void queueInstall(InstallJob job);
    void queueUninstall(std::int64_t modId);
    // Reports an install that was refused before any work, for example a free account.
    void rejectInstall(std::int64_t modId, std::int64_t fileId, std::string error);
    // Stops the running install and drops the queued ones; each gets a "cancelled" event.
    void cancelInstall();

    // Runs the oldest queued job on the calling thread. Returns false when none is queued.
    bool runNextJob();

    // Moves out the events that were not taken yet, oldest first.
    [[nodiscard]] std::vector<InstallProgress> takeProgress();
    [[nodiscard]] std::vector<UninstallResult> takeUninstallResults();
    [[nodiscard]] std::vector<std::string> takeLogLines();
    // Returns the record when its version differs from lastSeenVersion, and sets lastSeenVersion to it.
    [[nodiscard]] std::optional<InstallRecord> takeRecordIfChanged(std::uint64_t& lastSeenVersion);
    [[nodiscard]] InstallRecord recordSnapshot();

private:
    struct Job final {
        enum class Kind { Install, Uninstall } kind{Kind::Install};
        InstallJob install;
        std::int64_t modId{};
    };

    void runWorker();
    void runInstall(const InstallJob& job);
    void runUninstall(std::int64_t modId);
    // Downloads the file into ModsVault or finds it there. Returns false after pushing an error or
    // cancelled event.
    bool fetchArchive(const InstallJob& job, std::wstring& archivePath, std::string& archiveName);
    void pushProgress(InstallProgress progress);
    void pushDownloadProgress(const InstallJob& job, std::uint64_t received, std::int64_t total);
    // Pushes an "error" event and logs the error.
    void failInstall(const InstallJob& job, const std::string& error, std::vector<std::string> skipped = {});
    void setRecord(InstallRecord record);
    void logLine(std::string line);

    const InstallPaths paths_;
    const LinkFetcher linkFetcher_;
    const FileDownloader downloader_;
    const MillisecondClock clock_;
    const UnixClock unixClock_;

    std::mutex mutex_;
    std::condition_variable wake_;
    std::thread worker_;
    bool stopping_{};
    std::deque<Job> jobs_;
    std::atomic<bool> cancel_{};
    InstallRecord record_;
    std::uint64_t recordVersion_{};
    std::vector<InstallProgress> progress_;
    std::vector<UninstallResult> uninstallResults_;
    std::vector<std::string> logLines_;
    // Set by loadRecordAndApplyPending() before start(); read on the worker thread.
    bool recordUnreadable_{};
    // Worker thread only.
    std::uint64_t lastDownloadEventMs_{};
    bool sentDownloadEvent_{};
};

}
