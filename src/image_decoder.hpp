#pragma once

#include <cstdint>
#include <string_view>
#include <vector>

namespace fallout76::modBrowser {

struct DecodedThumbnail final {
    // 0 after a successful decode. Otherwise the HRESULT of the first WIC call
    // that failed, or, when `decoder` is "libwebp", the VP8StatusCode.
    std::int32_t result{};
    // "WIC" or "libwebp".
    const char* decoder{"WIC"};
    // Size of the image in the file; 0 when it was not read.
    int sourceWidth{};
    int sourceHeight{};
    // The target width * height pixels of B, G, R, A bytes. Empty on failure.
    std::vector<std::uint8_t> bgra;

    [[nodiscard]] bool ok() const noexcept { return result == 0 && !bgra.empty(); }
};

// Decodes an image file, cuts the centered kThumbnailWidth:kThumbnailHeight
// area (coverCropRect) and scales it to kThumbnailWidth x kThumbnailHeight.
// The pixels are premultiplied BGRA.
//
// WebP files (RIFF....WEBP) are decoded with the libwebp copy in
// third_party/libwebp, so they work under Wine, which has no WebP codec. Only
// the first frame of an animated WebP would be available, and it is rejected.
// Other formats go through WIC, which needs COM; COM and the WIC factory are
// created on the calling thread by its first decode and reused after that.
// Sources of more than 25,000,000 pixels (or more than 8192 on a side) are
// rejected without decoding.
[[nodiscard]] DecodedThumbnail decodeThumbnail(std::string_view fileBytes);

// Same as decodeThumbnail() for any positive target size, for example the
// 960x540 cover image of the details view.
[[nodiscard]] DecodedThumbnail decodeImage(std::string_view fileBytes, int targetWidth, int targetHeight);

// Releases the WIC factory and the COM initialization that decodeImage() keeps
// for the calling thread. A worker thread calls it before it returns, so COM
// is not torn down in the thread-exit callback while the loader lock is held.
void releaseDecoderThread();

}
