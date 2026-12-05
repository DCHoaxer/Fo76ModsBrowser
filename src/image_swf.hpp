#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace fallout76::modBrowser {

// Writes the bit-packed SWF structures (RECT, MATRIX, shape records). Bits are filled from the
// most significant bit of each byte, as the SWF format requires.
class BitWriter final {
public:
    // Appends the low `bitCount` bits of `value` (SWF UB / FB field). bitCount is 0 to 32.
    void writeUnsigned(std::uint32_t value, int bitCount);
    // Appends `value` as a two's complement field of `bitCount` bits (SWF SB field).
    void writeSigned(std::int32_t value, int bitCount);
    // Pads the current byte with zero bits. Does nothing when the position is already on a byte boundary.
    void alignToByte();
    // RECT: 5-bit field width, then xMin, xMax, yMin, yMax, then padding to a byte boundary.
    void writeRect(std::int32_t xMin, std::int32_t xMax, std::int32_t yMin, std::int32_t yMax);

    [[nodiscard]] const std::vector<std::uint8_t>& bytes() const noexcept { return bytes_; }
    [[nodiscard]] std::size_t bitCount() const noexcept { return bitCount_; }

private:
    std::vector<std::uint8_t> bytes_;
    std::size_t bitCount_{};
};

// Smallest N for an SB field that holds `value`: the bits of the magnitude plus the sign bit, at least 1.
[[nodiscard]] int signedBitCount(std::int32_t value) noexcept;
// Smallest N for a UB field that holds `value`; 0 for the value 0.
[[nodiscard]] int unsignedBitCount(std::uint32_t value) noexcept;

// Largest width and height encodeImageSwf() accepts. The rectangle's edge length in twips (20 per
// pixel) has to fit the 17 bits that a StraightEdgeRecord can hold.
inline constexpr int kMaxImageSwfSize = 3276;

// A one-frame SWF (version 10, uncompressed, ActionScript 3 file attributes) that shows the image at
// width x height pixels: a DefineBitsLossless2 bitmap (character 1, ARGB, zlib stream deflated by
// miniz's tdefl with one probe and greedy matching), a
// DefineShape3 rectangle (character 2) filled with that bitmap at 20 twips per pixel, and a
// PlaceObject2 at depth 1. Scaleform loads the bitmap through the SWF tag path, which the runtime
// Loader.loadBytes of a PNG and the runtime BitmapData do not support in the game.
//
// `bgra` holds width x height pixels of B, G, R, A bytes (the order of a WIC 32bppBGRA bitmap and of
// DecodedThumbnail::bgra). The alpha byte is not read; every pixel is written with A = 255.
// Returns an empty vector when a size is not in 1..kMaxImageSwfSize or the compressor fails.
[[nodiscard]] std::vector<std::uint8_t> encodeImageSwf(const std::uint8_t* bgra, int width, int height);

}
