#include "install_worker.hpp"

#include "download_link.hpp"
#include "file_io.hpp"
#include "mod_installer.hpp"
#include "mod_page.hpp"

#include <Windows.h>

#include <utility>

namespace fallout76::modBrowser {
namespace {

constexpr char kTag[] = "[install] ";

std::string jobPrefix(std::int64_t modId, std::int64_t fileId)
{
    return std::string{kTag} + "mod " + std::to_string(modId) + " file " + std::to_string(fileId) + ": ";
}

void appendNames(std::string& json, const std::vector<std::string>& names)
{
    json += '[';
    for (std::size_t i = 0; i < names.size(); ++i) {
        if (i > 0)
            json += ',';
        appendJsonString(json, names[i]);
    }
    json += ']';
}

// Days since 1970-01-01 to a proleptic Gregorian date (Howard Hinnant's civil_from_days).
void civilFromDays(std::int64_t days, std::int64_t& year, unsigned& month, unsigned& day) noexcept
{
    days += 719468;
    const std::int64_t era = (days >= 0 ? days : days - 146096) / 146097;
    const auto dayOfEra = static_cast<unsigned>(days - era * 146097);
    const unsigned yearOfEra = (dayOfEra - dayOfEra / 1460 + dayOfEra / 36524 - dayOfEra / 146096) / 365;
    const unsigned dayOfYear = dayOfEra - (365 * yearOfEra + yearOfEra / 4 - yearOfEra / 100);
    const unsigned monthIndex = (5 * dayOfYear + 2) / 153;
    day = dayOfYear - (153 * monthIndex + 2) / 5 + 1;
    month = monthIndex < 10 ? monthIndex + 3 : monthIndex - 9;
    year = static_cast<std::int64_t>(yearOfEra) + era * 400 + (month <= 2 ? 1 : 0);
}

void appendTwoDigits(std::string& text, unsigned value)
{
    text += static_cast<char>('0' + value / 10 % 10);
    text += static_cast<char>('0' + value % 10);
}

}

std::string writeInstallProgressJson(const InstallProgress& progress)
{
    std::string json = "{\"modId\":" + std::to_string(progress.modId) + ",\"fileId\":" +
        std::to_string(progress.fileId) + ",\"stage\":";
    appendJsonString(json, progress.stage);
    json += ",\"received\":" + std::to_string(progress.received) + ",\"total\":" + std::to_string(progress.total) +
        ",\"error\":";
    appendJsonString(json, progress.error);
    json += ",\"skipped\":";
    appendNames(json, progress.skipped);
    json += ",\"archives\":";
    appendNames(json, progress.archives);
    json += '}';
    return json;
}

std::string formatIsoUtc(std::int64_t unixSeconds)
{
    std::int64_t days = unixSeconds / 86400;
    std::int64_t seconds = unixSeconds % 86400;
    if (seconds < 0) {
        seconds += 86400;
        --days;
    }
    std::int64_t year = 0;
    unsigned month = 0;
    unsigned day = 0;
    civilFromDays(days, year, month, day);
    std::string text = std::to_string(year) + '-';
    appendTwoDigits(text, month);
    text += '-';
    appendTwoDigits(text, day);
    text += 'T';
    appendTwoDigits(text, static_cast<unsigned>(seconds / 3600));
    text += ':';
    appendTwoDigits(text, static_cast<unsigned>(seconds / 60 % 60));
    text += ':';
    appendTwoDigits(text, static_cast<unsigned>(seconds % 60));
    text += 'Z';
    return text;
}

InstallWorker::InstallWorker(InstallPaths paths, LinkFetcher linkFetcher, FileDownloader downloader,
    MillisecondClock clock, UnixClock unixClock)
    : paths_(std::move(paths)), linkFetcher_(std::move(linkFetcher)), downloader_(std::move(downloader)),
      clock_(std::move(clock)), unixClock_(std::move(unixClock))
{
}

InstallWorker::~InstallWorker()
{
    {
        const std::lock_guard lock{mutex_};
        stopping_ = true;
    }
    cancel_.store(true, std::memory_order_release);
    wake_.notify_one();
    if (worker_.joinable())
        worker_.join();
}

void InstallWorker::loadRecordAndApplyPending()
{
    if (!paths_.hasGameDirectory()) {
        logLine(std::string{kTag} + "no game folder; installing is off");
        return;
    }
    InstallRecordParse loaded = loadInstallRecord(paths_.recordPath);
    if (loaded.unreadable) {
        // The file is still there. Writing a new record would replace it, so installs stay off.
        recordUnreadable_ = true;
        logLine(std::string{kTag} + "install record: " + loaded.error + "; installing and uninstalling are off until the next start");
    } else if (!loaded.error.empty()) {
        logLine(std::string{kTag} + "install record: " + loaded.error + "; starting with an empty record");
    }
    if (loaded.skippedEntries > 0)
        logLine(std::string{kTag} + "install record: left out " + std::to_string(loaded.skippedEntries) +
            " entries that are malformed or not safe to act on");

    const PendingWorkOutcome pending = applyPendingFileWork(paths_, loaded.record,
        [this](const std::string& line) { logLine(std::string{kTag} + line); });
    if (pending.removalsDone + pending.removalsKept + pending.replacesDone + pending.replacesKept > 0)
        logLine(std::string{kTag} + "pending work at start: " + std::to_string(pending.removalsDone) +
            " removals done, " + std::to_string(pending.removalsKept) + " kept, " +
            std::to_string(pending.replacesDone) + " replaces done, " + std::to_string(pending.replacesKept) +
            " kept");
    // Left over from an install that the game closed in the middle of.
    if (!paths_.extractDirectory.empty() && fileExists(paths_.extractDirectory)) {
        emptyDirectory(paths_.extractDirectory);
        RemoveDirectoryW(paths_.extractDirectory.c_str());
    }
    logLine(std::string{kTag} + std::to_string(loaded.record.installed.size()) + " mods installed, " +
        std::to_string(loaded.record.pendingRemoval.size()) + " pending removals");
    setRecord(std::move(loaded.record));
}

void InstallWorker::start()
{
    const std::lock_guard lock{mutex_};
    if (!worker_.joinable() && !stopping_)
        worker_ = std::thread{[this] { runWorker(); }};
}

void InstallWorker::queueInstall(InstallJob job)
{
    {
        const std::lock_guard lock{mutex_};
        if (stopping_)
            return;
        Job queued;
        queued.kind = Job::Kind::Install;
        queued.modId = job.modId;
        queued.install = std::move(job);
        jobs_.push_back(std::move(queued));
    }
    wake_.notify_one();
}

void InstallWorker::queueUninstall(std::int64_t modId)
{
    {
        const std::lock_guard lock{mutex_};
        if (stopping_)
            return;
        Job queued;
        queued.kind = Job::Kind::Uninstall;
        queued.modId = modId;
        jobs_.push_back(std::move(queued));
    }
    wake_.notify_one();
}

void InstallWorker::rejectInstall(std::int64_t modId, std::int64_t fileId, std::string error)
{
    InstallJob job;
    job.modId = modId;
    job.fileId = fileId;
    failInstall(job, error);
}

void InstallWorker::cancelInstall()
{
    std::deque<Job> dropped;
    {
        const std::lock_guard lock{mutex_};
        dropped.swap(jobs_);
        cancel_.store(true, std::memory_order_release);
    }
    for (const Job& job : dropped) {
        if (job.kind == Job::Kind::Install) {
            InstallProgress progress;
            progress.modId = job.install.modId;
            progress.fileId = job.install.fileId;
            progress.stage = "cancelled";
            pushProgress(std::move(progress));
        } else {
            // An uninstall is not an install; it goes back in the queue.
            queueUninstall(job.modId);
        }
    }
    logLine(std::string{kTag} + "cancel requested");
}

void InstallWorker::runWorker()
{
    for (;;) {
        {
            std::unique_lock lock{mutex_};
            wake_.wait(lock, [this] { return stopping_ || !jobs_.empty(); });
            if (stopping_)
                return;
        }
        runNextJob();
    }
}

bool InstallWorker::runNextJob()
{
    Job job;
    {
        const std::lock_guard lock{mutex_};
        if (jobs_.empty())
            return false;
        job = std::move(jobs_.front());
        jobs_.pop_front();
        // A cancel that came before this job does not apply to it.
        cancel_.store(false, std::memory_order_release);
    }
    if (job.kind == Job::Kind::Install)
        runInstall(job.install);
    else
        runUninstall(job.modId);
    return true;
}

void InstallWorker::runInstall(const InstallJob& job)
{
    lastDownloadEventMs_ = 0;
    sentDownloadEvent_ = false;
    const std::string where = jobPrefix(job.modId, job.fileId);
    if (!paths_.hasGameDirectory()) {
        failInstall(job, "Could not find the game folder");
        return;
    }
    if (recordUnreadable_) {
        failInstall(job, "The install record could not be read; restart the game to try again");
        return;
    }
    logLine(where + "install started (version '" + job.version + "', " + std::to_string(job.sizeBytes) +
        " bytes)");

    std::wstring archivePath;
    std::string archiveName;
    if (!fetchArchive(job, archivePath, archiveName))
        return;

    InstallRequest request;
    request.modId = job.modId;
    request.fileId = job.fileId;
    request.groupId = job.groupId;
    request.version = job.version;
    request.archivePath = archivePath;
    request.archiveFileName = archiveName;
    request.installedAt = formatIsoUtc(unixClock_());

    InstallRecord record = recordSnapshot();
    const InstallOutcome outcome = installArchive(paths_, record, request, cancel_,
        [&](std::string_view stage) {
            InstallProgress progress;
            progress.modId = job.modId;
            progress.fileId = job.fileId;
            progress.stage = std::string{stage};
            pushProgress(std::move(progress));
        },
        [this](const std::string& line) { logLine(std::string{kTag} + line); });

    if (outcome.cancelled) {
        InstallProgress progress;
        progress.modId = job.modId;
        progress.fileId = job.fileId;
        progress.stage = "cancelled";
        pushProgress(std::move(progress));
        logLine(where + "cancelled before the files were put in Data");
        return;
    }
    if (!outcome.error.empty()) {
        failInstall(job, outcome.error, outcome.skipped);
        return;
    }
    setRecord(std::move(record));

    InstallProgress progress;
    progress.modId = job.modId;
    progress.fileId = job.fileId;
    progress.stage = "done";
    progress.archives = outcome.archives;
    progress.skipped = outcome.skipped;
    pushProgress(std::move(progress));
    logLine(where + "installed " + std::to_string(outcome.archives.size()) + " archives, " +
        std::to_string(outcome.skipped.size()) + " files skipped, " +
        std::to_string(outcome.stagedReplaces.size()) + " replaces wait for the next start");
}

bool InstallWorker::fetchArchive(const InstallJob& job, std::wstring& archivePath, std::string& archiveName)
{
    const std::string where = jobPrefix(job.modId, job.fileId);
    if (!createDirectories(paths_.vaultDirectory)) {
        failInstall(job, "Could not create " + toUtf8(paths_.vaultDirectory));
        return false;
    }
    // The file name from Nexus Mods is not trusted as a path. Every name in ModsVault starts with
    // "<modId>-<fileId>-", so files of different mods never share a name.
    const std::string vaultPrefix = std::to_string(job.modId) + "-" + std::to_string(job.fileId) + "-";
    const auto vaultName = [&](const std::string& name) {
        const std::string clean = sanitizeFileName(name);
        return clean.empty() ? std::string{} : vaultPrefix + clean;
    };
    // A complete download in ModsVault is used again. Partial downloads end in ".part" and are not.
    const auto findInVault = [&](const std::string& name) {
        const std::string vaultFile = vaultName(name);
        if (vaultFile.empty() || job.sizeBytes <= 0)
            return false;
        const std::wstring path = paths_.vaultDirectory + L"\\" + toWide(vaultFile);
        if (fileSize(path) != job.sizeBytes)
            return false;
        archivePath = path;
        archiveName = vaultFile;
        logLine(where + "using " + vaultFile + " from ModsVault");
        return true;
    };
    if (findInVault(job.fileNameHint))
        return true;

    const DownloadLink link = readDownloadLinkResponse(linkFetcher_(buildDownloadLinkRequest(job.modId, job.fileId)));
    if (!link.error.empty()) {
        failInstall(job, link.error);
        return false;
    }
    std::string host;
    std::string target;
    if (!parseDownloadUrl(link.url, host, target)) {
        failInstall(job, "The download link is not an https URL on a nexusmods.com or nexus-cdn.com host");
        return false;
    }
    std::string name = vaultName(fileNameFromTarget(target));
    if (name.empty())
        name = vaultName(job.fileNameHint);
    if (name.empty())
        name = vaultPrefix + "download.archive";
    if (findInVault(fileNameFromTarget(target)))
        return true;
    if (cancel_.load(std::memory_order_acquire)) {
        InstallProgress progress;
        progress.modId = job.modId;
        progress.fileId = job.fileId;
        progress.stage = "cancelled";
        pushProgress(std::move(progress));
        return false;
    }

    const std::wstring finalPath = paths_.vaultDirectory + L"\\" + toWide(name);
    const std::wstring partPath = finalPath + L".part";
    logLine(where + "downloading " + name + " from " + (link.host.empty() ? host : link.host));
    const std::uint64_t startMs = clock_();
    const FileDownloadResult download = downloader_(link.url, partPath, job.sizeBytes, cancel_,
        [&](std::uint64_t received, std::int64_t total) { pushDownloadProgress(job, received, total); });
    if (download.cancelled) {
        InstallProgress progress;
        progress.modId = job.modId;
        progress.fileId = job.fileId;
        progress.stage = "cancelled";
        progress.received = download.bytes;
        pushProgress(std::move(progress));
        logLine(where + "download cancelled after " + std::to_string(download.bytes) + " bytes");
        return false;
    }
    if (!download.error.empty()) {
        failInstall(job, download.error);
        return false;
    }
    if (MoveFileExW(partPath.c_str(), finalPath.c_str(), MOVEFILE_REPLACE_EXISTING) == 0) {
        const DWORD code = GetLastError();
        DeleteFileW(partPath.c_str());
        failInstall(job, "Could not rename the download to " + name + " (error " + std::to_string(code) + ")");
        return false;
    }
    logLine(where + "downloaded " + std::to_string(download.bytes) + " bytes in " +
        std::to_string(clock_() - startMs) + " ms");
    archivePath = finalPath;
    archiveName = name;
    return true;
}

void InstallWorker::runUninstall(std::int64_t modId)
{
    if (recordUnreadable_) {
        const std::string error = "The install record could not be read; restart the game to try again";
        logLine(std::string{kTag} + "mod " + std::to_string(modId) + ": uninstall failed: " + error);
        const std::lock_guard lock{mutex_};
        uninstallResults_.push_back(UninstallResult{modId, error});
        return;
    }
    InstallRecord record = recordSnapshot();
    const UninstallOutcome outcome = uninstallMod(paths_, record, modId,
        [this](const std::string& line) { logLine(std::string{kTag} + line); });
    // uninstallMod() changes the record also when the last save fails, because the INI is already edited.
    if (outcome.recordChanged)
        setRecord(std::move(record));
    if (!outcome.error.empty())
        logLine(std::string{kTag} + "mod " + std::to_string(modId) + ": uninstall failed: " + outcome.error);
    const std::lock_guard lock{mutex_};
    uninstallResults_.push_back(UninstallResult{modId, outcome.error});
}

void InstallWorker::pushProgress(InstallProgress progress)
{
    const std::lock_guard lock{mutex_};
    progress_.push_back(std::move(progress));
}

void InstallWorker::pushDownloadProgress(const InstallJob& job, std::uint64_t received, std::int64_t total)
{
    const std::uint64_t now = clock_();
    const bool finished = total > 0 && received >= static_cast<std::uint64_t>(total);
    if (sentDownloadEvent_ && !finished && now - lastDownloadEventMs_ < kProgressIntervalMs)
        return;
    sentDownloadEvent_ = true;
    lastDownloadEventMs_ = now;
    InstallProgress progress;
    progress.modId = job.modId;
    progress.fileId = job.fileId;
    progress.stage = "download";
    progress.received = received;
    progress.total = total > 0 ? total : 0;
    pushProgress(std::move(progress));
}

void InstallWorker::failInstall(const InstallJob& job, const std::string& error, std::vector<std::string> skipped)
{
    InstallProgress progress;
    progress.modId = job.modId;
    progress.fileId = job.fileId;
    progress.stage = "error";
    progress.error = error;
    progress.skipped = std::move(skipped);
    pushProgress(std::move(progress));
    logLine(jobPrefix(job.modId, job.fileId) + "failed: " + error);
}

void InstallWorker::setRecord(InstallRecord record)
{
    const std::lock_guard lock{mutex_};
    record_ = std::move(record);
    ++recordVersion_;
}

void InstallWorker::logLine(std::string line)
{
    const std::lock_guard lock{mutex_};
    logLines_.push_back(std::move(line));
}

std::vector<InstallProgress> InstallWorker::takeProgress()
{
    const std::lock_guard lock{mutex_};
    return std::exchange(progress_, {});
}

std::vector<UninstallResult> InstallWorker::takeUninstallResults()
{
    const std::lock_guard lock{mutex_};
    return std::exchange(uninstallResults_, {});
}

std::vector<std::string> InstallWorker::takeLogLines()
{
    const std::lock_guard lock{mutex_};
    return std::exchange(logLines_, {});
}

std::optional<InstallRecord> InstallWorker::takeRecordIfChanged(std::uint64_t& lastSeenVersion)
{
    const std::lock_guard lock{mutex_};
    if (recordVersion_ == lastSeenVersion)
        return std::nullopt;
    lastSeenVersion = recordVersion_;
    return record_;
}

InstallRecord InstallWorker::recordSnapshot()
{
    const std::lock_guard lock{mutex_};
    return record_;
}

}
