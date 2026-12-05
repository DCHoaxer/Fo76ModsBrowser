#include "thumbnail_data.hpp"

#include "mod_cache.hpp"

#include <algorithm>
#include <array>
#include <cstdio>

namespace fallout76::modBrowser {
namespace {

constexpr char kBase64Digits[] =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

char lowerAscii(char c) noexcept
{
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
}

bool startsWithIgnoringCase(std::string_view text, std::string_view prefix) noexcept
{
    if (text.size() < prefix.size())
        return false;
    for (std::size_t i = 0; i < prefix.size(); ++i)
        if (lowerAscii(text[i]) != prefix[i])
            return false;
    return true;
}

bool isHostCharacter(char c) noexcept
{
    return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '.';
}

}

std::string encodeBase64(const void* data, std::size_t size)
{
    const auto* bytes = static_cast<const std::uint8_t*>(data);
    std::string text;
    text.reserve((size + 2) / 3 * 4);
    std::size_t i = 0;
    for (; i + 3 <= size; i += 3) {
        const std::uint32_t group = (std::uint32_t{bytes[i]} << 16) |
            (std::uint32_t{bytes[i + 1]} << 8) | bytes[i + 2];
        text += kBase64Digits[group >> 18];
        text += kBase64Digits[(group >> 12) & 63];
        text += kBase64Digits[(group >> 6) & 63];
        text += kBase64Digits[group & 63];
    }
    const std::size_t rest = size - i;
    if (rest == 1) {
        const std::uint32_t group = std::uint32_t{bytes[i]} << 16;
        text += kBase64Digits[group >> 18];
        text += kBase64Digits[(group >> 12) & 63];
        text += "==";
    } else if (rest == 2) {
        const std::uint32_t group = (std::uint32_t{bytes[i]} << 16) | (std::uint32_t{bytes[i + 1]} << 8);
        text += kBase64Digits[group >> 18];
        text += kBase64Digits[(group >> 12) & 63];
        text += kBase64Digits[(group >> 6) & 63];
        text += '=';
    }
    return text;
}

std::string encodeBase64(std::string_view bytes)
{
    return encodeBase64(bytes.data(), bytes.size());
}

CropRect coverCropRect(int sourceWidth, int sourceHeight, int targetWidth, int targetHeight) noexcept
{
    if (sourceWidth <= 0 || sourceHeight <= 0 || targetWidth <= 0 || targetHeight <= 0)
        return {};
    const std::int64_t sw = sourceWidth;
    const std::int64_t sh = sourceHeight;
    const std::int64_t tw = targetWidth;
    const std::int64_t th = targetHeight;
    CropRect crop{0, 0, sourceWidth, sourceHeight};
    if (sw * th > sh * tw) {
        // Source is wider than the target: keep the full height, cut the sides.
        const std::int64_t width = std::clamp<std::int64_t>((sh * tw + th / 2) / th, 1, sw);
        crop.width = static_cast<int>(width);
        crop.x = static_cast<int>((sw - width) / 2);
    } else if (sw * th < sh * tw) {
        const std::int64_t height = std::clamp<std::int64_t>((sw * th + tw / 2) / tw, 1, sh);
        crop.height = static_cast<int>(height);
        crop.y = static_cast<int>((sh - height) / 2);
    }
    return crop;
}

void packArgbBigEndian(const std::uint8_t* bgra, std::size_t pixelCount,
    std::vector<std::uint8_t>& argb)
{
    argb.reserve(argb.size() + pixelCount * 4);
    for (std::size_t i = 0; i < pixelCount; ++i) {
        const std::uint8_t* pixel = bgra + i * 4;
        argb.push_back(0xFF);
        argb.push_back(pixel[2]);
        argb.push_back(pixel[1]);
        argb.push_back(pixel[0]);
    }
}

std::string makeBgraPayload(int width, int height, const std::vector<std::uint8_t>& argb)
{
    std::string payload = std::to_string(width) + "," + std::to_string(height) + ",";
    payload += encodeBase64(argb.data(), argb.size());
    return payload;
}

std::uint32_t crc32(const void* data, std::size_t size) noexcept
{
    static const std::array<std::uint32_t, 256> table = [] {
        std::array<std::uint32_t, 256> built{};
        for (std::uint32_t n = 0; n < 256; ++n) {
            std::uint32_t value = n;
            for (int bit = 0; bit < 8; ++bit)
                value = (value & 1) != 0 ? 0xEDB88320u ^ (value >> 1) : value >> 1;
            built[n] = value;
        }
        return built;
    }();
    const auto* bytes = static_cast<const std::uint8_t*>(data);
    std::uint32_t crc = 0xFFFFFFFFu;
    for (std::size_t i = 0; i < size; ++i)
        crc = table[(crc ^ bytes[i]) & 0xFF] ^ (crc >> 8);
    return crc ^ 0xFFFFFFFFu;
}

std::uint32_t adler32(const void* data, std::size_t size) noexcept
{
    const auto* bytes = static_cast<const std::uint8_t*>(data);
    std::uint32_t low = 1;
    std::uint32_t high = 0;
    for (std::size_t i = 0; i < size; ++i) {
        low = (low + bytes[i]) % 65521;
        high = (high + low) % 65521;
    }
    return (high << 16) | low;
}

bool parseThumbnailUrl(std::string_view url, std::string& host, std::string& target)
{
    constexpr std::string_view kScheme = "https://";
    if (!startsWithIgnoringCase(url, kScheme))
        return false;
    for (const char c : url)
        if (static_cast<unsigned char>(c) <= 0x20 || static_cast<unsigned char>(c) >= 0x7F ||
            c == '\\')
            return false;

    std::string_view rest = url.substr(kScheme.size());
    const std::size_t authorityEnd = rest.find_first_of("/?#");
    std::string_view authority = rest.substr(0, authorityEnd);
    std::string_view afterAuthority =
        authorityEnd == std::string_view::npos ? std::string_view{} : rest.substr(authorityEnd);

    if (authority.find('@') != std::string_view::npos)
        return false;
    const std::size_t colon = authority.find(':');
    if (colon != std::string_view::npos) {
        if (authority.substr(colon + 1) != "443")
            return false;
        authority = authority.substr(0, colon);
    }

    std::string lowered;
    for (const char c : authority) {
        const char lower = lowerAscii(c);
        if (!isHostCharacter(lower))
            return false;
        lowered += lower;
    }
    constexpr std::string_view kSuffix = ".nexusmods.com";
    if (lowered.size() <= kSuffix.size() || lowered.front() == '.' ||
        lowered.compare(lowered.size() - kSuffix.size(), kSuffix.size(), kSuffix) != 0)
        return false;

    const std::size_t fragment = afterAuthority.find('#');
    if (fragment != std::string_view::npos)
        afterAuthority = afterAuthority.substr(0, fragment);
    host = std::move(lowered);
    if (afterAuthority.empty() || afterAuthority.front() == '?')
        target = "/" + std::string{afterAuthority};
    else
        target = std::string{afterAuthority};
    return true;
}

bool isAllowedThumbnailUrl(std::string_view url)
{
    std::string host;
    std::string target;
    return parseThumbnailUrl(url, host, target);
}

ImageFormat sniffImageFormat(std::string_view bytes) noexcept
{
    const auto starts = [&](std::string_view signature) {
        return bytes.size() >= signature.size() && bytes.substr(0, signature.size()) == signature;
    };
    if (starts(std::string_view{"\x89PNG\r\n\x1A\n", 8}))
        return ImageFormat::Png;
    if (starts("\xFF\xD8\xFF"))
        return ImageFormat::Jpeg;
    if (starts("GIF87a") || starts("GIF89a"))
        return ImageFormat::Gif;
    if (bytes.size() >= 12 && bytes.substr(0, 4) == "RIFF" && bytes.substr(8, 4) == "WEBP")
        return ImageFormat::WebP;
    return ImageFormat::Unknown;
}

std::string_view imageExtension(ImageFormat format) noexcept
{
    switch (format) {
    case ImageFormat::Png:
        return "png";
    case ImageFormat::Jpeg:
        return "jpg";
    case ImageFormat::Gif:
        return "gif";
    case ImageFormat::WebP:
        return "webp";
    case ImageFormat::Unknown:
        break;
    }
    return "bin";
}

bool isFlashFormat(ImageFormat format) noexcept
{
    return format == ImageFormat::Png || format == ImageFormat::Jpeg || format == ImageFormat::Gif;
}

std::string thumbnailModPrefix(std::int64_t modId)
{
    return std::to_string(modId) + "-";
}

std::string thumbnailFileStem(std::int64_t modId, std::string_view url)
{
    char hash[17];
    std::snprintf(hash, sizeof(hash), "%016llx", static_cast<unsigned long long>(hashText(url)));
    return thumbnailModPrefix(modId) + hash;
}

std::vector<std::string> chooseFilesToDelete(std::vector<ThumbnailFile> files, std::size_t maxFiles)
{
    std::vector<std::string> doomed;
    if (files.size() <= maxFiles)
        return doomed;
    std::sort(files.begin(), files.end(), [](const ThumbnailFile& a, const ThumbnailFile& b) {
        return a.lastWrite != b.lastWrite ? a.lastWrite < b.lastWrite : a.name < b.name;
    });
    const std::size_t excess = files.size() - maxFiles;
    for (std::size_t i = 0; i < excess; ++i)
        doomed.push_back(std::move(files[i].name));
    return doomed;
}

RecentPayloads::Payload RecentPayloads::find(std::int64_t modId, std::uint64_t urlHash)
{
    for (auto it = entries_.begin(); it != entries_.end(); ++it) {
        if (it->modId != modId)
            continue;
        if (it->urlHash != urlHash)
            return nullptr;
        entries_.splice(entries_.begin(), entries_, it);
        return entries_.front().payload;
    }
    return nullptr;
}

bool RecentPayloads::get(std::int64_t modId, std::uint64_t urlHash, std::string& payload)
{
    const Payload found = find(modId, urlHash);
    if (!found)
        return false;
    payload = *found;
    return true;
}

void RecentPayloads::put(std::int64_t modId, std::uint64_t urlHash, Payload payload)
{
    for (auto it = entries_.begin(); it != entries_.end(); ++it) {
        if (it->modId == modId) {
            entries_.erase(it);
            break;
        }
    }
    entries_.push_front(Entry{modId, urlHash, std::move(payload)});
    while (entries_.size() > capacity_)
        entries_.pop_back();
}

void RecentPayloads::put(std::int64_t modId, std::uint64_t urlHash, std::string payload)
{
    put(modId, urlHash, std::make_shared<const std::string>(std::move(payload)));
}

}
