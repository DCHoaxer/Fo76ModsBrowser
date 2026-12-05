#include "detail_image_loader.hpp"

#include "image_decoder.hpp"
#include "image_swf.hpp"

#include <algorithm>
#include <cstdarg>
#include <cstdio>

namespace fallout76::modBrowser {
namespace {

// How many distinct thumbnailFailed reasons of the details view are written to the log.
constexpr std::size_t kMaxLoggedReasons = 5;

std::string formatText(const char* format, ...)
{
    char text[512];
    va_list arguments;
    va_start(arguments, format);
    std::vsnprintf(text, sizeof(text), format, arguments);
    va_end(arguments);
    return text;
}

}

ImageSize detailImageSize(int index) noexcept
{
    if (index == 0)
        return {kDetailCoverWidth, kDetailCoverHeight};
    return {kDetailGalleryWidth, kDetailGalleryHeight};
}

std::vector<std::string> collectDetailImageUrls(
    const ModDetails& details, const std::vector<std::string>& galleryUrls)
{
    std::vector<std::string> urls;
    const auto add = [&](const std::string& url) {
        if (urls.size() >= static_cast<std::size_t>(kMaxDetailImages) || !isAllowedThumbnailUrl(url) ||
            std::find(urls.begin(), urls.end(), url) != urls.end())
            return false;
        urls.push_back(url);
        return true;
    };
    // The picture is only the cover when the large thumbnail is missing or refused.
    if (!add(details.thumbnailLargeUrl))
        add(details.pictureUrl);
    for (const std::string& url : galleryUrls)
        add(url);
    return urls;
}

DetailImageLoader::DetailImageLoader(std::wstring directory, std::string applicationVersion)
    : store_(std::move(directory), kMaxDetailImageFiles, true),
      applicationVersion_(std::move(applicationVersion))
{
}

DetailImageLoader::~DetailImageLoader()
{
    {
        const std::lock_guard lock{mutex_};
        stopping_ = true;
    }
    wake_.notify_all();
    for (std::thread& worker : workers_)
        worker.join();
}

void DetailImageLoader::startSession()
{
    const std::lock_guard lock{mutex_};
    ++generation_;
    work_.clear();
    ready_.clear();
    currentModId_ = 0;
    currentUrls_.clear();
    bgraOnly_ = false;
    loggedFirst_.clear();
}

void DetailImageLoader::queueLocked(std::int64_t modId, const std::vector<std::string>& urls)
{
    ++generation_;
    work_.dropOlderThan(generation_);
    ready_.dropOlderThan(generation_);
    currentModId_ = modId;
    currentUrls_ = urls;
    for (std::size_t i = 0; i < urls.size(); ++i)
        work_.push(generation_, WorkItem{modId, static_cast<int>(i), urls[i]});
    const std::size_t neededWorkers = std::min(kDetailWorkerCount, work_.size());
    while (workers_.size() < neededWorkers)
        workers_.emplace_back([this] { runWorker(); });
}

void DetailImageLoader::show(
    std::int64_t modId, const std::vector<std::string>& urls, bool bgraFromThumbnails)
{
    {
        const std::lock_guard lock{mutex_};
        if (stopping_)
            return;
        if (bgraFromThumbnails)
            bgraOnly_ = true;
        queueLocked(modId, urls);
    }
    wake_.notify_all();
}

void DetailImageLoader::cancel()
{
    const std::lock_guard lock{mutex_};
    ++generation_;
    work_.dropOlderThan(generation_);
    ready_.dropOlderThan(generation_);
    currentModId_ = 0;
    currentUrls_.clear();
}

void DetailImageLoader::reportFailure(std::int64_t modId, std::string_view reason)
{
    bool queued = false;
    {
        const std::lock_guard lock{mutex_};
        const std::string reasonText = reason.empty() ? "(no reason given)" : std::string{reason};
        if (loggedReasons_.size() < kMaxLoggedReasons && loggedReasons_.insert(reasonText).second)
            logLocked(formatText("thumbnailFailed for mod %lld: %.300s", static_cast<long long>(modId),
                reasonText.c_str()));
        if (!reason.starts_with(kDetailEncodedReasonPrefix) || bgraOnly_)
            return;
        bgraOnly_ = true;
        logLocked(formatText("encoded SWF image failed in the SWF (mod %lld): sending bgra pixels from now on",
            static_cast<long long>(modId)));
        // Images that were already sent as SWF are shown wrongly or not at all, so the whole mod is sent again.
        if (modId == currentModId_ && !currentUrls_.empty()) {
            queueLocked(currentModId_, std::vector<std::string>{currentUrls_});
            queued = true;
        }
    }
    if (queued)
        wake_.notify_all();
}

bool DetailImageLoader::takeReady(ReadyDetailImage& image)
{
    const std::lock_guard lock{mutex_};
    std::uint64_t generation = 0;
    while (ready_.pop(image, generation)) {
        if (generation == generation_)
            return true;
    }
    return false;
}

void DetailImageLoader::noteSent(bool bgra)
{
    const std::lock_guard lock{mutex_};
    logOnceLocked("first sent", bgra ? "first image sent as bgra pixels"
                                     : "first image sent as encoded SWF (DefineBitsLossless2, deflate)");
}

void DetailImageLoader::noteSendFailure(std::int64_t modId, int index)
{
    reportProblem("setDetailImage", formatText("content.setDetailImage failed for mod %lld, image %d",
                                        static_cast<long long>(modId), index));
}

bool DetailImageLoader::isBgraOnly()
{
    const std::lock_guard lock{mutex_};
    return bgraOnly_;
}

std::vector<std::string> DetailImageLoader::takeLogLines()
{
    const std::lock_guard lock{mutex_};
    std::vector<std::string> lines;
    lines.swap(logLines_);
    return lines;
}

void DetailImageLoader::logLocked(std::string line)
{
    logLines_.push_back(std::move(line));
}

void DetailImageLoader::logOnceLocked(const std::string& key, std::string line)
{
    if (loggedFirst_.insert(key).second)
        logLocked(std::move(line));
}

void DetailImageLoader::reportProblem(const std::string& kind, const std::string& line)
{
    const std::lock_guard lock{mutex_};
    if (loggedFailures_.insert(kind).second)
        logLocked(line);
}

void DetailImageLoader::runWorker()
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
            bgra = bgraOnly_;
        }
        processItem(item, generation, bgra, downloader);
    }
    releaseDecoderThread();
}

bool DetailImageLoader::readCachedFile(const WorkItem& item, std::string& bytes, ImageFormat& format)
{
    return store_.find(item.modId, item.url, bytes, format);
}

bool DetailImageLoader::downloadFile(
    const WorkItem& item, ImageDownloader& downloader, std::string& bytes, ImageFormat& format)
{
    const long long modId = static_cast<long long>(item.modId);
    ImageDownload download = downloader.download(item.url);
    {
        const std::lock_guard lock{mutex_};
        logOnceLocked("first download",
            formatText("first image download: mod %lld, image %d, HTTP status %d, %zu bytes, "
                       "content type '%s'%s%s", modId, item.index, download.httpStatus,
                download.body.size(), download.contentType.c_str(),
                download.error.empty() ? "" : ", error: ", download.error.c_str()));
    }
    if (!download.error.empty()) {
        reportProblem("download", formatText("image download for mod %lld failed: %s", modId,
                                      download.error.c_str()));
        return false;
    }
    if (download.httpStatus != 200 || download.body.empty()) {
        reportProblem(formatText("http %d", download.httpStatus),
            formatText("image download for mod %lld returned HTTP status %d with %zu bytes", modId,
                download.httpStatus, download.body.size()));
        return false;
    }
    format = sniffImageFormat(download.body);
    if (format == ImageFormat::Unknown) {
        reportProblem("format", formatText("image download for mod %lld is not PNG, JPEG, GIF or WebP "
                                           "(content type '%s')", modId,
                                    download.contentType.c_str()));
        return false;
    }
    bytes = std::move(download.body);
    return true;
}

void DetailImageLoader::processItem(const WorkItem& item, std::uint64_t generation, bool bgra,
    ImageDownloader& downloader)
{
    const long long modId = static_cast<long long>(item.modId);
    if (!isAllowedThumbnailUrl(item.url)) {
        reportProblem("url", formatText("image URL of mod %lld is not an https URL on a nexusmods.com "
                                        "host: %.200s", modId, item.url.c_str()));
        return;
    }

    std::string bytes;
    ImageFormat format = ImageFormat::Unknown;
    bool fromCache = readCachedFile(item, bytes, format);
    if (!fromCache && !downloadFile(item, downloader, bytes, format))
        return;

    const ImageSize size = detailImageSize(item.index);
    DecodedThumbnail decoded = decodeImage(bytes, size.width, size.height);
    if (!decoded.ok() && fromCache) {
        // A file that was cut off or damaged would fail on every later start, so it is deleted and
        // downloaded once more.
        store_.remove(item.modId, item.url);
        {
            const std::lock_guard lock{mutex_};
            logOnceLocked("cached file decode",
                formatText("cached image %d of mod %lld could not be decoded (%s result 0x%08X), "
                           "deleted it and downloading again", item.index, modId, decoded.decoder,
                    static_cast<unsigned>(decoded.result)));
        }
        fromCache = false;
        if (!downloadFile(item, downloader, bytes, format))
            return;
        decoded = decodeImage(bytes, size.width, size.height);
    }
    const std::string extension{imageExtension(format)};
    {
        const std::lock_guard lock{mutex_};
        logOnceLocked("first decode",
            formatText("first image decode: mod %lld, image %d, format %s, %s result 0x%08X, "
                       "source %dx%d, target %dx%d", modId, item.index, extension.c_str(),
                decoded.decoder, static_cast<unsigned>(decoded.result), decoded.sourceWidth,
                decoded.sourceHeight, size.width, size.height));
    }
    if (!decoded.ok()) {
        reportProblem("decode " + extension,
            formatText("%s could not decode the %s image of mod %lld (result 0x%08X)", decoded.decoder,
                extension.c_str(), modId, static_cast<unsigned>(decoded.result)));
        return;
    }
    // Saved only after the decode worked, so a body that was cut off by the connection is not kept.
    if (!fromCache && !store_.save(item.modId, item.url, format, bytes))
        reportProblem("cache write", formatText("could not write the image file of mod %lld", modId));

    std::string payload;
    if (bgra) {
        std::vector<std::uint8_t> argb;
        packArgbBigEndian(decoded.bgra.data(), decoded.bgra.size() / 4, argb);
        payload = makeBgraPayload(size.width, size.height, argb);
    } else {
        const std::vector<std::uint8_t> swf = encodeImageSwf(decoded.bgra.data(), size.width, size.height);
        if (swf.empty()) {
            reportProblem("swf encode", formatText("could not compress the SWF image of mod %lld", modId));
            return;
        }
        payload = encodeBase64(swf.data(), swf.size());
    }

    const std::lock_guard lock{mutex_};
    if (generation != generation_)
        return;
    ready_.push(generation, ReadyDetailImage{item.modId, item.index, bgra, std::move(payload)});
}

}
