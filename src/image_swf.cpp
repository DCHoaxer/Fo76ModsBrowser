#include "image_swf.hpp"

#include "miniz.h"

#include <algorithm>

namespace fallout76::modBrowser {

namespace {

constexpr int kTwipsPerPixel = 20;
constexpr std::uint16_t kBitmapId = 1;
constexpr std::uint16_t kShapeId = 2;
// Zlib header and Adler-32 around the deflate data, one hash probe per position and greedy
// matching: the fastest tdefl setting that still shrinks flat areas. Scaleform inflates the result.
constexpr int kDeflateFlags = 1 | TDEFL_GREEDY_PARSING_FLAG | TDEFL_WRITE_ZLIB_HEADER;

enum TagCode : std::uint16_t {
    TagEnd = 0,
    TagShowFrame = 1,
    TagPlaceObject2 = 26,
    TagDefineShape3 = 32,
    TagDefineBitsLossless2 = 36,
    TagFileAttributes = 69,
};

void appendUi16(std::vector<std::uint8_t>& out, std::uint32_t value)
{
    out.push_back(static_cast<std::uint8_t>(value & 0xFF));
    out.push_back(static_cast<std::uint8_t>((value >> 8) & 0xFF));
}

void appendUi32(std::vector<std::uint8_t>& out, std::uint32_t value)
{
    appendUi16(out, value & 0xFFFF);
    appendUi16(out, value >> 16);
}

// Upper bound for the deflate output of `rawSize` bytes. tdefl falls back to raw blocks when a block
// does not shrink, which adds 5 bytes per block of at most 32 KiB, plus the 2-byte zlib header and
// the 4-byte Adler-32. rawSize / 16 covers that with room to spare.
std::size_t deflateLimit(std::size_t rawSize)
{
    return rawSize + rawSize / 16 + 64;
}

// RECORDHEADER: code in the upper 10 bits, length in the lower 6. A length of 63 or more uses the
// long form with a 32-bit length after the header.
void appendTag(std::vector<std::uint8_t>& out, TagCode code, const std::vector<std::uint8_t>& body)
{
    if (body.size() < 63) {
        appendUi16(out, static_cast<std::uint32_t>(code << 6 | body.size()));
    } else {
        appendUi16(out, static_cast<std::uint32_t>(code << 6 | 0x3F));
        appendUi32(out, static_cast<std::uint32_t>(body.size()));
    }
    out.insert(out.end(), body.begin(), body.end());
}

// Appends a DefineBitsLossless2 tag (long header form) to `swf`. The pixels are converted to ARGB in
// one buffer and deflated straight into `swf`, whose capacity was reserved by the caller, so the
// compressed data is not copied again. Returns false when the compressor fails.
bool appendBitmapTag(std::vector<std::uint8_t>& swf, const std::uint8_t* bgra, int width, int height)
{
    const std::size_t pixelCount = static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
    const std::size_t rawSize = pixelCount * 4;
    std::vector<std::uint8_t> argb(rawSize);
    for (std::size_t i = 0; i < pixelCount; ++i) {
        const std::uint8_t* pixel = bgra + i * 4;
        std::uint8_t* out = argb.data() + i * 4;
        out[0] = 0xFF;
        out[1] = pixel[2];
        out[2] = pixel[1];
        out[3] = pixel[0];
    }

    appendUi16(swf, static_cast<std::uint32_t>(TagDefineBitsLossless2 << 6 | 0x3F));
    const std::size_t lengthPosition = swf.size();
    appendUi32(swf, 0); // body length, patched below
    const std::size_t bodyStart = swf.size();
    appendUi16(swf, kBitmapId);
    swf.push_back(5); // BitmapFormat 5: 32-bit ARGB, no color table
    appendUi16(swf, static_cast<std::uint32_t>(width));
    appendUi16(swf, static_cast<std::uint32_t>(height));

    const std::size_t zlibStart = swf.size();
    const std::size_t outputLimit = deflateLimit(rawSize);
    swf.resize(zlibStart + outputLimit);
    const std::size_t compressedSize =
        tdefl_compress_mem_to_mem(swf.data() + zlibStart, outputLimit, argb.data(), rawSize, kDeflateFlags);
    if (compressedSize == 0)
        return false;
    swf.resize(zlibStart + compressedSize);

    const std::uint32_t bodySize = static_cast<std::uint32_t>(swf.size() - bodyStart);
    for (int i = 0; i < 4; ++i)
        swf[lengthPosition + static_cast<std::size_t>(i)] = static_cast<std::uint8_t>((bodySize >> (8 * i)) & 0xFF);
    return true;
}

// A StraightEdgeRecord that runs along one axis: 1 + 1 type bits, 4 bits of (width - 2),
// GeneralLineFlag 0, VertLineFlag, then the delta.
void writeAxisEdge(BitWriter& bits, bool vertical, std::int32_t delta)
{
    const int deltaBits = std::max(signedBitCount(delta), 2);
    bits.writeUnsigned(1, 1); // TypeFlag: edge record
    bits.writeUnsigned(1, 1); // StraightFlag
    bits.writeUnsigned(static_cast<std::uint32_t>(deltaBits - 2), 4);
    bits.writeUnsigned(0, 1); // GeneralLineFlag: only one axis changes
    bits.writeUnsigned(vertical ? 1 : 0, 1);
    bits.writeSigned(delta, deltaBits);
}

// DefineShape3 with one clipped bitmap fill (type 0x41) and no lines. The outline runs down, right,
// up, left on screen, so the inside is on its left side, which is what FillStyle0 fills.
std::vector<std::uint8_t> makeShapeTagBody(int width, int height)
{
    const std::int32_t widthTwips = width * kTwipsPerPixel;
    const std::int32_t heightTwips = height * kTwipsPerPixel;

    BitWriter bits;
    bits.writeUnsigned(kShapeId & 0xFFu, 8);
    bits.writeUnsigned(kShapeId >> 8, 8);
    bits.writeRect(0, widthTwips, 0, heightTwips);

    bits.writeUnsigned(1, 8);    // FillStyleCount
    bits.writeUnsigned(0x41, 8); // FillStyleType: clipped bitmap
    bits.writeUnsigned(kBitmapId & 0xFFu, 8);
    bits.writeUnsigned(kBitmapId >> 8, 8);
    // MATRIX: scale 20.0 in x and y (16.16 fixed), no rotation, no translation.
    const std::int32_t scale = kTwipsPerPixel << 16;
    const int scaleBits = signedBitCount(scale);
    bits.writeUnsigned(1, 1); // HasScale
    bits.writeUnsigned(static_cast<std::uint32_t>(scaleBits), 5);
    bits.writeSigned(scale, scaleBits);
    bits.writeSigned(scale, scaleBits);
    bits.writeUnsigned(0, 1); // HasRotate
    bits.writeUnsigned(0, 5); // NTranslateBits
    bits.alignToByte();

    bits.writeUnsigned(0, 8); // LineStyleCount
    bits.writeUnsigned(1, 4); // NumFillBits
    bits.writeUnsigned(0, 4); // NumLineBits

    // StyleChangeRecord: StateFillStyle0 and StateMoveTo set.
    bits.writeUnsigned(0, 1); // TypeFlag: non-edge record
    bits.writeUnsigned(0, 1); // StateNewStyles
    bits.writeUnsigned(0, 1); // StateLineStyle
    bits.writeUnsigned(0, 1); // StateFillStyle1
    bits.writeUnsigned(1, 1); // StateFillStyle0
    bits.writeUnsigned(1, 1); // StateMoveTo
    bits.writeUnsigned(1, 5); // MoveBits
    bits.writeSigned(0, 1);   // MoveDeltaX
    bits.writeSigned(0, 1);   // MoveDeltaY
    bits.writeUnsigned(1, 1); // FillStyle0 = fill style 1

    writeAxisEdge(bits, true, heightTwips);
    writeAxisEdge(bits, false, widthTwips);
    writeAxisEdge(bits, true, -heightTwips);
    writeAxisEdge(bits, false, -widthTwips);

    bits.writeUnsigned(0, 6); // EndShapeRecord: TypeFlag 0 and five zero state flags
    bits.alignToByte();
    return bits.bytes();
}

}

void BitWriter::writeUnsigned(std::uint32_t value, int bitCount)
{
    for (int bit = bitCount - 1; bit >= 0; --bit) {
        if (bitCount_ % 8 == 0)
            bytes_.push_back(0);
        if (((value >> bit) & 1) != 0)
            bytes_.back() = static_cast<std::uint8_t>(bytes_.back() | (0x80 >> (bitCount_ % 8)));
        ++bitCount_;
    }
}

void BitWriter::writeSigned(std::int32_t value, int bitCount)
{
    writeUnsigned(static_cast<std::uint32_t>(value), bitCount);
}

void BitWriter::alignToByte()
{
    bitCount_ = bytes_.size() * 8;
}

void BitWriter::writeRect(std::int32_t xMin, std::int32_t xMax, std::int32_t yMin, std::int32_t yMax)
{
    const int fieldBits = std::max({signedBitCount(xMin), signedBitCount(xMax), signedBitCount(yMin),
        signedBitCount(yMax)});
    writeUnsigned(static_cast<std::uint32_t>(fieldBits), 5);
    writeSigned(xMin, fieldBits);
    writeSigned(xMax, fieldBits);
    writeSigned(yMin, fieldBits);
    writeSigned(yMax, fieldBits);
    alignToByte();
}

int unsignedBitCount(std::uint32_t value) noexcept
{
    int count = 0;
    while (value != 0) {
        ++count;
        value >>= 1;
    }
    return count;
}

int signedBitCount(std::int32_t value) noexcept
{
    // A negative value needs the bits of (-value - 1) plus the sign bit: -1 fits 1 bit, -2 fits 2.
    const std::uint32_t magnitude =
        value >= 0 ? static_cast<std::uint32_t>(value) : static_cast<std::uint32_t>(-(value + 1));
    return std::max(unsignedBitCount(magnitude) + 1, 1);
}

std::vector<std::uint8_t> encodeImageSwf(const std::uint8_t* bgra, int width, int height)
{
    if (width < 1 || height < 1 || width > kMaxImageSwfSize || height > kMaxImageSwfSize)
        return {};

    BitWriter frameRect;
    frameRect.writeRect(0, width * kTwipsPerPixel, 0, height * kTwipsPerPixel);

    // One allocation: the SWF is written front to back and the bitmap data is deflated in place.
    std::vector<std::uint8_t> swf;
    swf.reserve(deflateLimit(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4) + 512);
    swf.insert(swf.end(), {'F', 'W', 'S', 10});
    appendUi32(swf, 0); // file length, patched below
    swf.insert(swf.end(), frameRect.bytes().begin(), frameRect.bytes().end());
    swf.push_back(0x00); // frame rate 8.8 fixed: 1.0 fps (low byte, then high byte)
    swf.push_back(0x01);
    appendUi16(swf, 1); // frame count

    // FileAttributes: ActionScript3 (0x08) only, so the loaded movie is AS3 content (an AS1/2
    // movie would be an AVM1Movie inside the AS3 menu), followed by three reserved bytes.
    appendTag(swf, TagFileAttributes, {0x08, 0x00, 0x00, 0x00});
    if (!appendBitmapTag(swf, bgra, width, height))
        return {};
    appendTag(swf, TagDefineShape3, makeShapeTagBody(width, height));
    // PlaceObject2: PlaceFlagHasCharacter, depth 1, character 2.
    std::vector<std::uint8_t> place{0x02};
    appendUi16(place, 1);
    appendUi16(place, kShapeId);
    appendTag(swf, TagPlaceObject2, place);
    appendTag(swf, TagShowFrame, {});
    appendTag(swf, TagEnd, {});

    const std::uint32_t fileLength = static_cast<std::uint32_t>(swf.size());
    for (int i = 0; i < 4; ++i)
        swf[4 + static_cast<std::size_t>(i)] = static_cast<std::uint8_t>((fileLength >> (8 * i)) & 0xFF);
    return swf;
}

}
