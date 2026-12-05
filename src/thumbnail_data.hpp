#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <list>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace fallout76::modBrowser {

// Size of the pixels sent to the SWF in "bgra" mode.
inline constexpr int kThumbnailWidth = 320;
inline constexpr int kThumbnailHeight = 180;
// Files kept in the thumbnail cache folder.
inline constexpr std::size_t kMaxThumbnailFiles = 500;
// Decoded thumbnails kept in memory.
inline constexpr std::size_t kMemoryThumbnailCount = 45;

// Standard base64 with '=' padding.
[[nodiscard]] std::string encodeBase64(const void* data, std::size_t size);
[[nodiscard]] std::string encodeBase64(std::string_view bytes);

// The part of a source image that is scaled to the thumbnail: the largest
// rectangle with the aspect ratio of the target, centered in the source.
struct CropRect final {
    int x{};
    int y{};
    int width{};
    int height{};

    [[nodiscard]] bool operator==(const CropRect&) const noexcept = default;
};

// Returns an empty rectangle when a size is not positive.
[[nodiscard]] CropRect coverCropRect(
    int sourceWidth, int sourceHeight, int targetWidth, int targetHeight) noexcept;

// Appends 4 bytes per pixel, in the order A, R, G, B, with A = 0xFF. This is
// the byte order that ActionScript BitmapData.setPixels() reads for each
// uint32 (big-endian). bgra holds B, G, R, A bytes per pixel, the memory order
// of a WIC 32bppBGRA bitmap; its alpha is not used.
void packArgbBigEndian(const std::uint8_t* bgra, std::size_t pixelCount,
    std::vector<std::uint8_t>& argb);

// The second argument of setThumbnail(modId, "bgra", ...): "320,180,<base64>".
[[nodiscard]] std::string makeBgraPayload(
    int width, int height, const std::vector<std::uint8_t>& argb);

// CRC-32 (polynomial 0xEDB88320, initial and final XOR 0xFFFFFFFF).
// crc32("123456789") is 0xCBF43926.
[[nodiscard]] std::uint32_t crc32(const void* data, std::size_t size) noexcept;
// Adler-32 as used at the end of a zlib stream. adler32("Wikipedia") is 0x11E60398.
[[nodiscard]] std::uint32_t adler32(const void* data, std::size_t size) noexcept;

// Accepts only https URLs whose host is a subdomain of nexusmods.com, with no
// user info and no port other than 443. On success returns the lower-case host
// and the path with query (without fragment), which starts with '/'.
[[nodiscard]] bool parseThumbnailUrl(
    std::string_view url, std::string& host, std::string& target);
[[nodiscard]] bool isAllowedThumbnailUrl(std::string_view url);

enum class ImageFormat {
    Png,
    Jpeg,
    Gif,
    WebP,
    Unknown,
};

// Reads the file signature. The URL extension is not used: Nexus Mods sends
// WebP data for URLs that end in ".png".
[[nodiscard]] ImageFormat sniffImageFormat(std::string_view bytes) noexcept;
// File extension without the dot: "png", "jpg", "gif", "webp" or "bin".
[[nodiscard]] std::string_view imageExtension(ImageFormat format) noexcept;
// True for the formats that Flash's Loader.loadBytes() can decode.
[[nodiscard]] bool isFlashFormat(ImageFormat format) noexcept;

// "<modId>-<16 hex digits of the URL hash>". A new thumbnail of the same mod
// has another URL and therefore another stem.
[[nodiscard]] std::string thumbnailFileStem(std::int64_t modId, std::string_view url);
// "<modId>-", the start of every file name of one mod.
[[nodiscard]] std::string thumbnailModPrefix(std::int64_t modId);

struct ThumbnailFile final {
    std::string name;
    // Last write time in any unit that increases with time.
    std::uint64_t lastWrite{};
};

// Names to delete so that at most maxFiles remain: the oldest files first.
// Files with the same time are ordered by name.
[[nodiscard]] std::vector<std::string> chooseFilesToDelete(
    std::vector<ThumbnailFile> files, std::size_t maxFiles);

// Items of numbered generations. A new page gets a higher generation than the
// page before. pop() returns the newest generation first and keeps the order
// of push() inside a generation. dropOlderThan() removes the items of pages
// that are no longer shown.
template <class Item>
class GenerationQueue final {
public:
    void push(std::uint64_t generation, Item item)
    {
        byGeneration_[generation].push_back(std::move(item));
        ++size_;
    }

    [[nodiscard]] bool pop(Item& item, std::uint64_t& generation)
    {
        if (byGeneration_.empty())
            return false;
        auto first = byGeneration_.begin();
        generation = first->first;
        item = std::move(first->second.front());
        first->second.pop_front();
        --size_;
        if (first->second.empty())
            byGeneration_.erase(first);
        return true;
    }

    void dropOlderThan(std::uint64_t generation)
    {
        for (auto it = byGeneration_.begin(); it != byGeneration_.end();) {
            if (it->first < generation) {
                size_ -= it->second.size();
                it = byGeneration_.erase(it);
            } else {
                ++it;
            }
        }
    }

    void clear() noexcept
    {
        byGeneration_.clear();
        size_ = 0;
    }

    [[nodiscard]] std::size_t size() const noexcept { return size_; }
    [[nodiscard]] bool empty() const noexcept { return size_ == 0; }

private:
    std::map<std::uint64_t, std::deque<Item>, std::greater<>> byGeneration_;
    std::size_t size_{};
};

// The newest decoded payloads, at most `capacity` mods. An entry is only
// returned for the URL hash it was stored with, so a changed thumbnail is
// decoded again. Payloads are shared, so the caller can copy one (about 300 KB)
// after it has released the lock that guards this object.
class RecentPayloads final {
public:
    using Payload = std::shared_ptr<const std::string>;

    explicit RecentPayloads(std::size_t capacity) : capacity_(capacity) {}

    // Marks the entry as the newest. Returns null when there is no entry for the mod and hash.
    [[nodiscard]] Payload find(std::int64_t modId, std::uint64_t urlHash);
    // Same as find(), but copies the payload.
    [[nodiscard]] bool get(std::int64_t modId, std::uint64_t urlHash, std::string& payload);
    void put(std::int64_t modId, std::uint64_t urlHash, Payload payload);
    void put(std::int64_t modId, std::uint64_t urlHash, std::string payload);
    [[nodiscard]] std::size_t size() const noexcept { return entries_.size(); }

private:
    struct Entry final {
        std::int64_t modId{};
        std::uint64_t urlHash{};
        Payload payload;
    };
    std::size_t capacity_;
    // Newest first.
    std::list<Entry> entries_;
};

}
