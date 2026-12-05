#include "thumbnail_loader.hpp"

#include "image_decoder.hpp"
#include "image_swf.hpp"
#include "mod_cache.hpp"

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <memory>

namespace fallout76::modBrowser {
namespace {

std::string formatText(const char* format, ...)
{
    char text[512];
    va_list arguments;
    va_start(arguments, format);
    std::vsnprintf(text, sizeof(text), format, arguments);
    va_end(arguments);
    return text;
}

std::string makeSummary(std::uint32_t downloaded, std::uint32_t cacheHits, std::uint32_t sentEncoded,
    std::uint32_t sentBgra, std::uint32_t failures)
{
    return formatText("downloaded %u, cache hits %u, sent encoded %u, sent bgra %u, failures %u",
        downloaded, cacheHits, sentEncoded, sentBgra, failures);
}

}

ThumbnailLoader::ThumbnailLoader(std::wstring directory, std::string applicationVersion)
    : store_(std::move(directory)), applicationVersion_(std::move(applicationVersion)),
      lastSummary_(makeSummary(0, 0, 0, 0, 0))
{
}

ThumbnailLoader::~ThumbnailLoader()
{
    {
        const std::lock_guard lock{mutex_};
        stopping_ = true;
    }
    wake_.notify_all();
    for (std::thread& worker : workers_)
        worker.join();
}

void ThumbnailLoader::startSession()
{
    const std::lock_guard lock{mutex_};
    ++generation_;
    work_.clear();
    ready_.clear();
    pageUrls_.clear();
    bgraOnly_ = false;
    modeLogged_ = false;
}

void ThumbnailLoader::showPage(const std::vector<ThumbnailRequest>& mods)
{
    {
        const std::lock_guard lock{mutex_};
        if (stopping_)
            return;
        ++generation_;
        work_.dropOlderThan(generation_);
        ready_.dropOlderThan(generation_);
        pageUrls_.clear();
        for (const ThumbnailRequest& mod : mods) {
            if (mod.url.empty())
                continue;
            pageUrls_[mod.modId] = mod.url;
            work_.push(generation_, WorkItem{mod, false});
        }
        const std::size_t neededWorkers = std::min(kThumbnailWorkerCount, work_.size());
        while (workers_.size() < neededWorkers)
            workers_.emplace_back([this] { runWorker(); });
    }
    wake_.notify_all();
}

void ThumbnailLoader::cancel()
{
    const std::lock_guard lock{mutex_};
    ++generation_;
    work_.clear();
    ready_.clear();
    pageUrls_.clear();
}

void ThumbnailLoader::reportDecodeFailure(std::int64_t modId, std::string_view reason)
{
    const bool pixelsFailed = reason.starts_with("bgra:");
    {
        const std::lock_guard lock{mutex_};
        const std::string reasonText = reason.empty() ? "(no reason given)" : std::string{reason};
        if (loggedReasons_.size() < kMaxLoggedReasons && loggedReasons_.insert(reasonText).second)
            logLocked(formatText("thumbnailFailed for mod %lld: %.300s", static_cast<long long>(modId),
                reasonText.c_str()));
        // The pixels were already the fallback, so sending them again would fail again.
        if (pixelsFailed)
            return;
        if (!bgraOnly_) {
            bgraOnly_ = true;
            modeLogged_ = true;
            logLocked(formatText("encoded SWF image failed in the SWF (mod %lld): sending bgra pixels "
                                 "from now on", static_cast<long long>(modId)));
        }
        const auto page = pageUrls_.find(modId);
        if (page == pageUrls_.end())
            return;
        work_.push(generation_, WorkItem{ThumbnailRequest{modId, page->second}, true});
    }
    wake_.notify_all();
}

bool ThumbnailLoader::isBgraOnly()
{
    const std::lock_guard lock{mutex_};
    return bgraOnly_;
}

void ThumbnailLoader::switchToBgra()
{
    const std::lock_guard lock{mutex_};
    if (bgraOnly_)
        return;
    bgraOnly_ = true;
    modeLogged_ = true;
    logLocked("encoded SWF image failed in the SWF (details image): sending bgra pixels from now on");
}

void ThumbnailLoader::takeReady(std::size_t maxCount, std::vector<ReadyThumbnail>& out)
{
    bool requeued = false;
    {
        const std::lock_guard lock{mutex_};
        ReadyEntry entry;
        std::uint64_t generation = 0;
        std::size_t taken = 0;
        while (taken < maxCount && ready_.pop(entry, generation)) {
            if (generation != generation_)
                continue;
            if (!entry.thumbnail.bgra && bgraOnly_) {
                work_.push(generation, WorkItem{ThumbnailRequest{entry.thumbnail.modId, entry.url}, true});
                requeued = true;
                continue;
            }
            out.push_back(std::move(entry.thumbnail));
            ++taken;
        }
    }
    if (requeued)
        wake_.notify_all();
}

void ThumbnailLoader::noteSent(bool bgra)
{
    if (bgra)
        ++counters_.sentBgra;
    else
        ++counters_.sentEncoded;
    const std::lock_guard lock{mutex_};
    if (!modeLogged_) {
        modeLogged_ = true;
        logLocked(bgra ? "first thumbnail sent as bgra pixels"
                       : "first thumbnail sent as encoded SWF (DefineBitsLossless2 320x180)");
    }
}

void ThumbnailLoader::noteSendFailure(std::int64_t modId)
{
    reportFailure("setThumbnail",
        formatText("content.setThumbnail failed for mod %lld", static_cast<long long>(modId)));
}

std::vector<std::string> ThumbnailLoader::takeLogLines()
{
    const std::lock_guard lock{mutex_};
    std::vector<std::string> lines;
    lines.swap(logLines_);
    return lines;
}

std::optional<std::string> ThumbnailLoader::takeChangedSummary()
{
    std::string summary = makeSummary(counters_.downloaded, counters_.cacheHits,
        counters_.sentEncoded, counters_.sentBgra, counters_.failures);
    const std::lock_guard lock{mutex_};
    if (summary == lastSummary_)
        return std::nullopt;
    lastSummary_ = summary;
    return summary;
}

void ThumbnailLoader::logLocked(std::string line)
{
    logLines_.push_back(std::move(line));
}

void ThumbnailLoader::logOnceLocked(const std::string& key, std::string line)
{
    if (loggedOnce_.insert(key).second)
        logLocked(std::move(line));
}

void ThumbnailLoader::reportFailure(const std::string& kind, const std::string& line)
{
    ++counters_.failures;
    const std::lock_guard lock{mutex_};
    logOnceLocked("failure " + kind, line);
}

void ThumbnailLoader::runWorker()
{
    ImageDownloader downloader{applicationVersion_};
    for (;;) {
        WorkItem item;
        std::uint64_t generation = 0;
        bool bgra = false;
        {
            std::unique_lock lock{mutex_};
            wake_.wait(lock, [this] { return stopping_ || !work_.empty(); });
            if (stopping_)
                break;
            (void)work_.pop(item, generation);
            bgra = bgraOnly_ || item.forceBgra;
        }
        processItem(item, generation, bgra, downloader);
    }
    releaseDecoderThread();
}

bool ThumbnailLoader::publishFromMemory(
    const ThumbnailRequest& request, std::uint64_t generation, bool bgra)
{
    RecentPayloads::Payload cached;
    {
        const std::lock_guard lock{mutex_};
        cached = (bgra ? recentPayloads_ : recentSwfPayloads_).find(request.modId, hashText(request.url));
    }
    if (!cached)
        return false;
    ++counters_.cacheHits;
    // The copy of the payload is made here, outside the lock.
    publish(generation, ReadyThumbnail{request.modId, bgra, *cached}, request.url);
    return true;
}

void ThumbnailLoader::publish(std::uint64_t generation, ReadyThumbnail ready, const std::string& url)
{
    const std::lock_guard lock{mutex_};
    if (generation != generation_)
        return;
    ready_.push(generation, ReadyEntry{std::move(ready), url});
}

bool ThumbnailLoader::readCachedFile(const ThumbnailRequest& request, std::string& bytes,
    ImageFormat& format)
{
    if (!store_.find(request.modId, request.url, bytes, format))
        return false;
    ++counters_.cacheHits;
    return true;
}

bool ThumbnailLoader::downloadFile(const ThumbnailRequest& request, ImageDownloader& downloader,
    std::string& bytes, ImageFormat& format)
{
    const long long modId = static_cast<long long>(request.modId);
    ImageDownload download = downloader.download(request.url);
    {
        const std::lock_guard lock{mutex_};
        logOnceLocked("first download",
            formatText("first download: mod %lld, HTTP status %d, %zu bytes, content type '%s'%s%s",
                modId, download.httpStatus, download.body.size(), download.contentType.c_str(),
                download.error.empty() ? "" : ", error: ", download.error.c_str()));
    }
    if (!download.error.empty()) {
        reportFailure("download", formatText("download for mod %lld failed: %s", modId,
                                       download.error.c_str()));
        return false;
    }
    if (download.httpStatus != 200 || download.body.empty()) {
        reportFailure(formatText("http %d", download.httpStatus),
            formatText("download for mod %lld returned HTTP status %d with %zu bytes", modId,
                download.httpStatus, download.body.size()));
        return false;
    }
    format = sniffImageFormat(download.body);
    if (format == ImageFormat::Unknown) {
        reportFailure("format", formatText("download for mod %lld is not PNG, JPEG, GIF or WebP "
                                           "(content type '%s')", modId,
                                       download.contentType.c_str()));
        return false;
    }
    ++counters_.downloaded;
    bytes = std::move(download.body);
    return true;
}

void ThumbnailLoader::processItem(const WorkItem& item, std::uint64_t generation, bool bgra,
    ImageDownloader& downloader)
{
    const ThumbnailRequest& request = item.request;
    if (publishFromMemory(request, generation, bgra))
        return;

    const long long modId = static_cast<long long>(request.modId);
    if (!isAllowedThumbnailUrl(request.url)) {
        reportFailure("url", formatText("thumbnail URL of mod %lld is not an https URL on a "
                                        "nexusmods.com host: %.200s", modId, request.url.c_str()));
        return;
    }

    std::string bytes;
    ImageFormat format = ImageFormat::Unknown;
    bool fromCache = readCachedFile(request, bytes, format);
    if (!fromCache && !downloadFile(request, downloader, bytes, format))
        return;

    // Every file is decoded here, including PNG and JPEG, so that "encoded" mode always sends a SWF
    // with the same bitmap layout and Nexus Mods' WebP data never reaches the SWF.
    DecodedThumbnail decoded = decodeThumbnail(bytes);
    if (!decoded.ok() && fromCache) {
        // A file that was cut off or damaged would fail on every later start, so it is deleted and
        // downloaded once more.
        store_.remove(request.modId, request.url);
        {
            const std::lock_guard lock{mutex_};
            logOnceLocked("cached file decode",
                formatText("cached thumbnail of mod %lld could not be decoded (%s result 0x%08X), "
                           "deleted it and downloading again", modId, decoded.decoder,
                    static_cast<unsigned>(decoded.result)));
        }
        fromCache = false;
        if (!downloadFile(request, downloader, bytes, format))
            return;
        decoded = decodeThumbnail(bytes);
    }
    const std::string extension{imageExtension(format)};
    {
        const std::lock_guard lock{mutex_};
        logOnceLocked("first decode",
            formatText("first decode: mod %lld, format %s, %s result 0x%08X, source %dx%d", modId,
                extension.c_str(), decoded.decoder, static_cast<unsigned>(decoded.result),
                decoded.sourceWidth, decoded.sourceHeight));
    }
    if (!decoded.ok()) {
        reportFailure("decode " + extension,
            formatText("%s could not decode the %s thumbnail of mod %lld (result 0x%08X)",
                decoded.decoder, extension.c_str(), modId, static_cast<unsigned>(decoded.result)));
        return;
    }
    // Saved only after the decode worked, so a body that was cut off by the connection is not kept.
    if (!fromCache && !store_.save(request.modId, request.url, format, bytes))
        reportFailure("cache write", formatText("could not write the thumbnail file of mod %lld", modId));

    std::string payload;
    if (bgra) {
        std::vector<std::uint8_t> argb;
        packArgbBigEndian(decoded.bgra.data(), decoded.bgra.size() / 4, argb);
        payload = makeBgraPayload(kThumbnailWidth, kThumbnailHeight, argb);
    } else {
        const std::vector<std::uint8_t> swf = encodeImageSwf(decoded.bgra.data(), kThumbnailWidth, kThumbnailHeight);
        if (swf.empty()) {
            reportFailure("swf encode", formatText("could not compress the SWF image of mod %lld", modId));
            return;
        }
        payload = encodeBase64(swf.data(), swf.size());
    }
    const auto shared = std::make_shared<const std::string>(std::move(payload));
    {
        const std::lock_guard lock{mutex_};
        (bgra ? recentPayloads_ : recentSwfPayloads_).put(request.modId, hashText(request.url), shared);
    }
    publish(generation, ReadyThumbnail{request.modId, bgra, *shared}, request.url);
}

}
