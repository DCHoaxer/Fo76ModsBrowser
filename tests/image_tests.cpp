#include "test_support.hpp"

#include "image_decoder.hpp"
#include "image_swf.hpp"
#include "mod_cache.hpp"
#include "thumbnail_data.hpp"
#include "thumbnail_loader.hpp"
#include "thumbnail_store.hpp"

#include "miniz.h"

#include <Windows.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace {

namespace mb = fallout76::modBrowser;

using testSupport::makeTempDirectory;
using testSupport::readTestFile;

void appendBigEndian32(std::string& out, std::uint32_t value)
{
    for (int shift = 24; shift >= 0; shift -= 8)
        out.push_back(static_cast<char>((value >> shift) & 0xFF));
}

std::string makePngChunk(const char* type, const std::string& data)
{
    std::string out;
    appendBigEndian32(out, static_cast<std::uint32_t>(data.size()));
    const std::string body = std::string{type, 4} + data;
    out += body;
    appendBigEndian32(out, mb::crc32(body.data(), body.size()));
    return out;
}

// An 8-bit PNG without filtering. colorType 0 is gray (1 byte per pixel), 2 is RGB (3 bytes).
// fillRow writes the pixel bytes of row y.
std::string makePng(int width, int height, int colorType, int bytesPerPixel,
    const std::function<void(int y, std::uint8_t* row)>& fillRow)
{
    const std::size_t stride = static_cast<std::size_t>(width) * static_cast<std::size_t>(bytesPerPixel);
    std::vector<std::uint8_t> raw((stride + 1) * static_cast<std::size_t>(height), 0);
    for (int y = 0; y < height; ++y)
        fillRow(y, raw.data() + static_cast<std::size_t>(y) * (stride + 1) + 1);

    std::size_t compressedSize = 0;
    void* compressed = tdefl_compress_mem_to_heap(raw.data(), raw.size(), &compressedSize,
        128 | TDEFL_WRITE_ZLIB_HEADER);
    std::string png{"\x89PNG\r\n\x1A\n", 8};
    if (compressed == nullptr)
        return {};
    std::string header;
    appendBigEndian32(header, static_cast<std::uint32_t>(width));
    appendBigEndian32(header, static_cast<std::uint32_t>(height));
    header.push_back(8);
    header.push_back(static_cast<char>(colorType));
    header.append(3, '\0');
    png += makePngChunk("IHDR", header);
    png += makePngChunk("IDAT", std::string{static_cast<const char*>(compressed), compressedSize});
    mz_free(compressed);
    png += makePngChunk("IEND", {});
    return png;
}

// A WebP file that holds only the 5-byte VP8L header. WebPGetFeatures() reads the size from it;
// the decoder would fail on the missing data, so the test shows that the size is refused first.
std::string makeLosslessWebpHeader(int width, int height)
{
    std::string chunk;
    chunk.push_back(0x2F);
    const std::uint32_t sizeBits = static_cast<std::uint32_t>(width - 1) |
        (static_cast<std::uint32_t>(height - 1) << 14);
    for (int i = 0; i < 4; ++i)
        chunk.push_back(static_cast<char>((sizeBits >> (8 * i)) & 0xFF));
    chunk.append(11, '\0');
    const auto littleEndian32 = [](std::string& out, std::uint32_t value) {
        for (int i = 0; i < 4; ++i)
            out.push_back(static_cast<char>((value >> (8 * i)) & 0xFF));
    };
    std::string file{"RIFF"};
    littleEndian32(file, static_cast<std::uint32_t>(4 + 8 + chunk.size()));
    file += "WEBPVP8L";
    littleEndian32(file, static_cast<std::uint32_t>(chunk.size()));
    file += chunk;
    return file;
}

void removeDirectoryWithFiles(const std::wstring& directory)
{
    for (const mb::ThumbnailFile& file : mb::listDirectoryFiles(directory, L"*"))
        DeleteFileW((directory + L"\\" + std::wstring{file.name.begin(), file.name.end()}).c_str());
    RemoveDirectoryW(directory.c_str());
}

void testSourcePixelLimit()
{
    // 6000x6000 gray is 36,000,000 pixels, over the 25,000,000 limit, and the file is a few KB.
    const std::string huge = makePng(6000, 6000, 0, 1, [](int, std::uint8_t*) {});
    CHECK(!huge.empty() && huge.size() < 100'000);
    const mb::DecodedThumbnail wic = mb::decodeThumbnail(huge);
    CHECK(!wic.ok());
    CHECK(wic.sourceWidth == 6000 && wic.sourceHeight == 6000);
    CHECK(std::string{wic.decoder} == "WIC");

    // 8000x8000 lossless WebP: each side is allowed, the product is not.
    const mb::DecodedThumbnail webp = mb::decodeThumbnail(makeLosslessWebpHeader(8000, 8000));
    CHECK(!webp.ok());
    CHECK(std::string{webp.decoder} == "libwebp");
    CHECK(webp.sourceWidth == 8000 && webp.sourceHeight == 8000);
    CHECK(webp.result != 0);

    // A side over 8192 is still refused.
    const mb::DecodedThumbnail wide = mb::decodeThumbnail(makeLosslessWebpHeader(9000, 100));
    CHECK(!wide.ok() && wide.sourceWidth == 9000);
}

bool allPixelsNear(const mb::DecodedThumbnail& decoded, int blue, int green, int red)
{
    for (std::size_t i = 0; i + 3 < decoded.bgra.size(); i += 4) {
        if (std::abs(decoded.bgra[i] - blue) > 3 || std::abs(decoded.bgra[i + 1] - green) > 3 ||
            std::abs(decoded.bgra[i + 2] - red) > 3 || decoded.bgra[i + 3] != 0xFF)
            return false;
    }
    return !decoded.bgra.empty();
}

void testCoverCropAfterScaling()
{
    // The crop is taken from the scaled image. A 200x200 image with a green band in the middle,
    // cut to a 2:1 target, has to keep exactly the band.
    const auto bands = [](int y) { return y < 50 ? 0 : (y < 150 ? 1 : 2); };
    const auto setPixel = [](std::uint8_t* pixel, int band) {
        pixel[0] = band == 0 ? 255 : 0;
        pixel[1] = band == 1 ? 255 : 0;
        pixel[2] = band == 2 ? 255 : 0;
    };
    const std::string horizontalBands = makePng(200, 200, 2, 3, [&](int y, std::uint8_t* row) {
        for (int x = 0; x < 200; ++x)
            setPixel(row + x * 3, bands(y));
    });
    const mb::DecodedThumbnail wide = mb::decodeImage(horizontalBands, 100, 50);
    CHECK(wide.ok() && wide.bgra.size() == 100 * 50 * 4);
    CHECK(allPixelsNear(wide, 0, 255, 0));

    const std::string verticalBands = makePng(200, 200, 2, 3, [&](int, std::uint8_t* row) {
        for (int x = 0; x < 200; ++x)
            setPixel(row + x * 3, bands(x));
    });
    const mb::DecodedThumbnail tall = mb::decodeImage(verticalBands, 50, 100);
    CHECK(tall.ok() && tall.bgra.size() == 50 * 100 * 4);
    CHECK(allPixelsNear(tall, 0, 255, 0));

    // Same size as the target: no scaling, the crop is copied from the converted frame.
    const mb::DecodedThumbnail same = mb::decodeImage(verticalBands, 200, 200);
    CHECK(same.ok() && same.sourceWidth == 200 && same.bgra.size() == 200 * 200 * 4);
    CHECK(same.bgra[0] == 0 && same.bgra[1] == 0 && same.bgra[2] == 255);

    // The shipped test images: left half red, right half blue, scaled up and cut to 16:9.
    const std::string redBlue = readTestFile(L"data\\thumb_red_blue_64x48.png");
    const mb::DecodedThumbnail thumbnail = mb::decodeThumbnail(redBlue);
    CHECK(thumbnail.ok() && thumbnail.sourceWidth == 64 && thumbnail.sourceHeight == 48);
    if (thumbnail.ok()) {
        const auto at = [&](int x, int y) {
            return thumbnail.bgra.data() + (static_cast<std::size_t>(y) * mb::kThumbnailWidth + x) * 4;
        };
        CHECK(at(20, 90)[2] > 250 && at(20, 90)[0] < 5);
        CHECK(at(300, 90)[0] > 250 && at(300, 90)[2] < 5);
        CHECK(at(20, 0)[2] > 250 && at(300, mb::kThumbnailHeight - 1)[0] > 250);
    }

    const mb::DecodedThumbnail jpeg = mb::decodeThumbnail(readTestFile(L"data\\thumb_nexus_546.jpg"));
    CHECK(jpeg.ok() && jpeg.sourceWidth == 385 && jpeg.sourceHeight == 212);
    CHECK(std::string{jpeg.decoder} == "WIC");
    const mb::DecodedThumbnail webp = mb::decodeThumbnail(readTestFile(L"data\\thumb_nexus_287.webp"));
    CHECK(webp.ok() && webp.sourceWidth == 385 && webp.sourceHeight == 212);
    CHECK(std::string{webp.decoder} == "libwebp");
    for (const mb::DecodedThumbnail* decoded : {&jpeg, &webp}) {
        if (!decoded->ok())
            continue;
        CHECK(decoded->bgra.size() == static_cast<std::size_t>(mb::kThumbnailWidth) * mb::kThumbnailHeight * 4);
        // A photo is not one flat color.
        const std::set<std::uint32_t> samples = [&] {
            std::set<std::uint32_t> values;
            for (std::size_t i = 0; i < decoded->bgra.size(); i += 4 * 997)
                values.insert(decoded->bgra[i] | (decoded->bgra[i + 1] << 8) | (decoded->bgra[i + 2] << 16));
            return values;
        }();
        CHECK(samples.size() > 10);
    }

    // The same decode twice on one thread reuses the WIC factory and gives the same pixels.
    const mb::DecodedThumbnail again = mb::decodeThumbnail(readTestFile(L"data\\thumb_nexus_546.jpg"));
    CHECK(again.ok() && again.bgra == jpeg.bgra);
}

struct BitmapTag final {
    int width{};
    int height{};
    std::vector<std::uint8_t> zlib;
};

unsigned readLittleEndian(const std::vector<std::uint8_t>& bytes, std::size_t position, int count)
{
    unsigned value = 0;
    for (int i = 0; i < count; ++i)
        value |= static_cast<unsigned>(bytes[position + static_cast<std::size_t>(i)]) << (8 * i);
    return value;
}

// Walks the tags of an uncompressed SWF to the DefineBitsLossless2 tag.
bool findBitmapTag(const std::vector<std::uint8_t>& swf, BitmapTag& tag)
{
    if (swf.size() < 24 || swf[0] != 'F' || swf[1] != 'W' || swf[2] != 'S')
        return false;
    std::size_t position = 8;
    const int rectBits = swf[position] >> 3;
    position += static_cast<std::size_t>((5 + 4 * rectBits + 7) / 8) + 4;
    while (position + 2 <= swf.size()) {
        const unsigned header = readLittleEndian(swf, position, 2);
        position += 2;
        std::size_t length = header & 0x3F;
        if (length == 0x3F) {
            length = readLittleEndian(swf, position, 4);
            position += 4;
        }
        if (position + length > swf.size())
            return false;
        if ((header >> 6) == 36) {
            tag.width = static_cast<int>(readLittleEndian(swf, position + 3, 2));
            tag.height = static_cast<int>(readLittleEndian(swf, position + 5, 2));
            tag.zlib.assign(swf.begin() + static_cast<std::ptrdiff_t>(position + 7),
                swf.begin() + static_cast<std::ptrdiff_t>(position + length));
            return true;
        }
        position += length;
    }
    return false;
}

// Inflates the zlib stream of the bitmap tag (tinfl checks the Adler-32) and compares it with the
// ARGB bytes made from `bgra`. Returns the size of the stream, or 0 on any mismatch.
std::size_t checkSwfBitmap(const std::vector<std::uint8_t>& swf, const std::vector<std::uint8_t>& bgra,
    int width, int height)
{
    BitmapTag tag;
    if (!findBitmapTag(swf, tag) || tag.width != width || tag.height != height || tag.zlib.size() < 6)
        return 0;
    // Header byte 0x78 is deflate with a 32 KiB window; the 16-bit header is a multiple of 31.
    if (tag.zlib[0] != 0x78 || ((tag.zlib[0] << 8) | tag.zlib[1]) % 31 != 0)
        return 0;
    std::vector<std::uint8_t> expected;
    mb::packArgbBigEndian(bgra.data(), bgra.size() / 4, expected);
    std::vector<std::uint8_t> raw(expected.size());
    const std::size_t inflated = tinfl_decompress_mem_to_mem(raw.data(), raw.size(), tag.zlib.data(),
        tag.zlib.size(), TINFL_FLAG_PARSE_ZLIB_HEADER);
    if (inflated != expected.size() || raw != expected)
        return 0;
    const std::size_t tail = tag.zlib.size() - 4;
    const std::uint32_t adler = (std::uint32_t{tag.zlib[tail]} << 24) | (std::uint32_t{tag.zlib[tail + 1]} << 16) |
        (std::uint32_t{tag.zlib[tail + 2]} << 8) | tag.zlib[tail + 3];
    if (adler != mb::adler32(raw.data(), raw.size()))
        return 0;
    return tag.zlib.size();
}

std::size_t storedZlibSize(std::size_t rawSize)
{
    return 2 + (rawSize + 65534) / 65535 * 5 + rawSize + 4;
}

void testSwfCompression()
{
    // A photo at the size of the details cover.
    const mb::DecodedThumbnail cover = mb::decodeImage(readTestFile(L"data\\thumb_nexus_546.jpg"), 960, 540);
    CHECK(cover.ok());
    if (cover.ok()) {
        const std::vector<std::uint8_t> swf = mb::encodeImageSwf(cover.bgra.data(), 960, 540);
        const std::size_t streamSize = checkSwfBitmap(swf, cover.bgra, 960, 540);
        CHECK(streamSize != 0);
        const std::size_t stored = storedZlibSize(960 * 540 * 4);
        CHECK(streamSize < stored);
        std::printf("image_tests: 960x540 photo, zlib stream %zu bytes, stored blocks would be %zu\n",
            streamSize, stored);
    }

    // The 320x180 thumbnail of the WebP file.
    const mb::DecodedThumbnail thumbnail = mb::decodeThumbnail(readTestFile(L"data\\thumb_nexus_287.webp"));
    CHECK(thumbnail.ok());
    if (thumbnail.ok()) {
        const std::vector<std::uint8_t> swf =
            mb::encodeImageSwf(thumbnail.bgra.data(), mb::kThumbnailWidth, mb::kThumbnailHeight);
        const std::size_t streamSize = checkSwfBitmap(swf, thumbnail.bgra, mb::kThumbnailWidth, mb::kThumbnailHeight);
        CHECK(streamSize != 0);
        const std::size_t stored = storedZlibSize(static_cast<std::size_t>(mb::kThumbnailWidth) * mb::kThumbnailHeight * 4);
        CHECK(streamSize < stored);
        std::printf("image_tests: 320x180 thumbnail, zlib stream %zu bytes, stored blocks would be %zu\n",
            streamSize, stored);
    }

    // Flat color and noise-free gradient shrink a lot; random bytes still round-trip.
    const std::vector<std::uint8_t> flat(960 * 540 * 4, 0x40);
    const std::vector<std::uint8_t> flatSwf = mb::encodeImageSwf(flat.data(), 960, 540);
    const std::size_t flatSize = checkSwfBitmap(flatSwf, flat, 960, 540);
    CHECK(flatSize != 0 && flatSize < 20'000);

    std::vector<std::uint8_t> noise(320 * 180 * 4);
    std::uint32_t state = 12345;
    for (std::uint8_t& value : noise) {
        state = state * 1664525u + 1013904223u;
        value = static_cast<std::uint8_t>(state >> 24);
    }
    const std::vector<std::uint8_t> noiseSwf = mb::encodeImageSwf(noise.data(), 320, 180);
    const std::size_t noiseSize = checkSwfBitmap(noiseSwf, noise, 320, 180);
    CHECK(noiseSize != 0);
    // Noise does not shrink; the output may grow by the block overhead only.
    CHECK(noiseSize <= 320 * 180 * 4 + 320 * 180 * 4 / 16 + 64);
}

void testRecentPayloadsShared()
{
    mb::RecentPayloads recent{2};
    recent.put(1, 10, std::make_shared<const std::string>("alpha"));
    const mb::RecentPayloads::Payload first = recent.find(1, 10);
    CHECK(first && *first == "alpha");
    // The same object is returned each time, so nothing is copied under the loader's lock.
    CHECK(recent.find(1, 10) == first);
    CHECK(!recent.find(1, 11));
    CHECK(!recent.find(2, 10));
    recent.put(2, 20, std::string{"beta"});
    recent.put(3, 30, std::string{"gamma"});
    CHECK(recent.size() == 2 && !recent.find(1, 10));
    // A payload that was returned stays valid after its entry is dropped.
    CHECK(*first == "alpha");

    // A page of the largest size fits.
    CHECK(mb::kRecentPayloadCapacity >= static_cast<std::size_t>(mb::kMaxPageSize));
    CHECK(mb::kRecentPayloadCapacity >= mb::kMemoryThumbnailCount);
}

void testStoreTouchAndRemove()
{
    const std::wstring root = makeTempDirectory() + L"_store_touch";
    CreateDirectoryW(root.c_str(), nullptr);
    const std::wstring directory = root + L"\\thumbs";
    const std::string url = "https://staticdelivery.nexusmods.com/mods/1/1-1.png";
    const std::string png = readTestFile(L"data\\thumb_red_blue_64x48.png");
    const mb::ThumbnailStore store{directory};
    CHECK(store.save(1, url, mb::ImageFormat::Png, png));

    const std::string name = mb::thumbnailFileStem(1, url) + ".png";
    const std::wstring path = directory + L"\\" + std::wstring{name.begin(), name.end()};
    // Set the write time to the year 2001.
    SYSTEMTIME oldTime{2001, 1, 1, 1, 0, 0, 0, 0};
    FILETIME oldFileTime{};
    CHECK(SystemTimeToFileTime(&oldTime, &oldFileTime) != 0);
    const HANDLE file = CreateFileW(path.c_str(), FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE,
        nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    CHECK(file != INVALID_HANDLE_VALUE);
    if (file != INVALID_HANDLE_VALUE) {
        CHECK(SetFileTime(file, nullptr, nullptr, &oldFileTime) != 0);
        CloseHandle(file);
    }
    std::vector<mb::ThumbnailFile> files = mb::listDirectoryFiles(directory, L"*");
    CHECK(files.size() == 1);
    const std::uint64_t oldTicks = files.empty() ? 0 : files[0].lastWrite;

    std::string bytes;
    mb::ImageFormat format = mb::ImageFormat::Unknown;
    CHECK(store.find(1, url, bytes, format) && bytes == png && format == mb::ImageFormat::Png);
    files = mb::listDirectoryFiles(directory, L"*");
    CHECK(files.size() == 1 && files[0].lastWrite > oldTicks);

    // remove() deletes the file whatever its extension; other mods stay.
    CHECK(store.save(2, url + "2", mb::ImageFormat::Png, png));
    store.remove(1, url);
    CHECK(!store.find(1, url, bytes, format));
    CHECK(store.find(2, url + "2", bytes, format));
    CHECK(mb::listDirectoryFiles(directory, L"*").size() == 1);

    removeDirectoryWithFiles(directory);
    RemoveDirectoryW(root.c_str());
}

void testModCacheTrim()
{
    const std::wstring root = makeTempDirectory() + L"_cache_trim";
    CreateDirectoryW(root.c_str(), nullptr);
    const std::wstring directory = root + L"\\pages";
    const mb::ModCache cache{directory, 3};
    for (int i = 0; i < 5; ++i) {
        CHECK(cache.write("k" + std::to_string(i), "{}", 1700000000 + i));
        Sleep(30);
    }
    std::vector<std::string> names;
    for (const mb::ThumbnailFile& file : mb::listDirectoryFiles(directory, L"*"))
        names.push_back(file.name);
    std::sort(names.begin(), names.end());
    // The three newest files stay.
    CHECK((names == std::vector<std::string>{"k2.json", "k3.json", "k4.json"}));
    mb::CacheEntry entry;
    CHECK(cache.read("k4", entry) && !cache.read("k0", entry));

    removeDirectoryWithFiles(directory);
    RemoveDirectoryW(root.c_str());
}

std::vector<mb::ReadyThumbnail> waitForThumbnails(mb::ThumbnailLoader& loader, std::size_t count)
{
    std::vector<mb::ReadyThumbnail> ready;
    for (int i = 0; i < 1500 && ready.size() < count; ++i) {
        loader.takeReady(count - ready.size(), ready);
        if (ready.size() < count)
            Sleep(10);
    }
    return ready;
}

void testThumbnailLoaderWorkersAndCancel()
{
    const std::wstring root = makeTempDirectory() + L"_loader_workers";
    CreateDirectoryW(root.c_str(), nullptr);
    const std::wstring directory = root + L"\\thumbs";
    const std::string png = readTestFile(L"data\\thumb_red_blue_64x48.png");
    const mb::ThumbnailStore store{directory};
    std::vector<mb::ThumbnailRequest> page;
    for (std::int64_t id = 1; id <= 6; ++id) {
        const std::string url = "https://staticdelivery.nexusmods.com/mods/1/" + std::to_string(id) + "-1.png";
        CHECK(store.save(id, url, mb::ImageFormat::Png, png));
        page.push_back({id, url});
    }

    {
        mb::ThumbnailLoader loader{directory, "test"};
        loader.startSession();
        // Six files and several workers: each thumbnail arrives once.
        loader.showPage(page);
        std::vector<mb::ReadyThumbnail> ready = waitForThumbnails(loader, 6);
        CHECK(ready.size() == 6);
        std::set<std::int64_t> ids;
        for (const mb::ReadyThumbnail& thumbnail : ready)
            ids.insert(thumbnail.modId);
        CHECK(ids.size() == 6);

        // cancel() drops queued and ready thumbnails; a thumbnail that a worker finishes after it is dropped too.
        loader.showPage(page);
        loader.cancel();
        Sleep(300);
        std::vector<mb::ReadyThumbnail> none;
        loader.takeReady(10, none);
        CHECK(none.empty());

        // The memory cache still answers, and a decode failure of a mod from the canceled page
        // queues nothing because its URL is forgotten.
        loader.reportDecodeFailure(3, "encoded:test");
        Sleep(100);
        loader.takeReady(10, none);
        CHECK(none.empty());

        loader.showPage(page);
        ready = waitForThumbnails(loader, 6);
        CHECK(ready.size() == 6);
        for (const mb::ReadyThumbnail& thumbnail : ready)
            CHECK(thumbnail.bgra);
    }

    removeDirectoryWithFiles(directory);
    RemoveDirectoryW(root.c_str());
}

void testThumbnailLoaderDeletesUndecodableCacheFile()
{
    const std::wstring root = makeTempDirectory() + L"_loader_corrupt";
    CreateDirectoryW(root.c_str(), nullptr);
    const std::wstring directory = root + L"\\thumbs";
    const std::string png = readTestFile(L"data\\thumb_red_blue_64x48.png");
    // The host does not exist, so the download after the delete fails at once.
    const std::string url = "https://no-such-host-for-tests.nexusmods.com/mods/1/9-1.png";
    const mb::ThumbnailStore store{directory};
    // The signature is intact, so the file is taken as a PNG, but the data is cut off.
    CHECK(store.save(9, url, mb::ImageFormat::Png, png.substr(0, 60)));

    {
        mb::ThumbnailLoader loader{directory, "test"};
        loader.startSession();
        loader.showPage({{9, url}});
        std::string bytes;
        mb::ImageFormat format = mb::ImageFormat::Unknown;
        bool deleted = false;
        bool logged = false;
        for (int i = 0; i < 1000 && !(deleted && logged); ++i) {
            deleted = !store.find(9, url, bytes, format);
            for (const std::string& line : loader.takeLogLines())
                if (line.find("cached thumbnail of mod 9 could not be decoded") != std::string::npos)
                    logged = true;
            if (!(deleted && logged))
                Sleep(10);
        }
        CHECK(deleted);
        CHECK(logged);
        std::vector<mb::ReadyThumbnail> none;
        loader.takeReady(5, none);
        CHECK(none.empty());
    }
    CHECK(mb::listDirectoryFiles(directory, L"*").empty());

    removeDirectoryWithFiles(directory);
    RemoveDirectoryW(root.c_str());
}

}

void runImageTests()
{
    testSourcePixelLimit();
    testCoverCropAfterScaling();
    testSwfCompression();
    testRecentPayloadsShared();
    testStoreTouchAndRemove();
    testModCacheTrim();
    testThumbnailLoaderWorkersAndCancel();
    testThumbnailLoaderDeletesUndecodableCacheFile();
}
