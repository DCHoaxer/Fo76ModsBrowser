#!/usr/bin/env python3
"""Writes test_assets/encoded_test.swf, a picture in the same form the plugin sends as "encoded".

The SWF is FWS version 10 with FileAttributes (ActionScript 3), one DefineBitsLossless2 bitmap, one
DefineShape3 rectangle filled with that bitmap (clipped fill, 1 shape pixel = 1 bitmap pixel) and a
PlaceObject2 at depth 1. Loader.loadBytes of it gives a MovieClip of the picture size.
ModBrowser embeds the file for the standalone test build.

    python3 -I tools/make_encoded_test_swf.py [output]
"""
import struct
import sys
import zlib

WIDTH = 320
HEIGHT = 180


class BitWriter:
    def __init__(self):
        self.bits = []

    def unsigned(self, value, count):
        for shift in range(count - 1, -1, -1):
            self.bits.append((value >> shift) & 1)

    def signed(self, value, count):
        self.unsigned(value & ((1 << count) - 1), count)

    def align(self):
        self.bits += [0] * (-len(self.bits) % 8)

    def to_bytes(self):
        bits = self.bits + [0] * (-len(self.bits) % 8)
        return bytes(
            sum(bit << (7 - i) for i, bit in enumerate(bits[n:n + 8]))
            for n in range(0, len(bits), 8)
        )


def signed_bits(*values):
    need = 1
    for value in values:
        magnitude = value if value >= 0 else ~value
        need = max(need, magnitude.bit_length() + 1)
    return need


def rect(xmax, ymax):
    count = signed_bits(0, xmax, ymax)
    writer = BitWriter()
    writer.unsigned(count, 5)
    for value in (0, xmax, 0, ymax):
        writer.signed(value, count)
    return writer.to_bytes()


def tag(code, body):
    if len(body) < 63:
        return struct.pack("<H", (code << 6) | len(body)) + body
    return struct.pack("<HI", (code << 6) | 0x3F, len(body)) + body


def picture_pixels():
    """ARGB bytes, top row first: red to blue in 16 px wide steps, darker toward the bottom in
    15 px high steps, a white border, a green square at the top left and a yellow one at the
    bottom right. The steps keep the zlib data small; the file is embedded in the standalone build."""
    rows = []
    for y in range(HEIGHT):
        row = bytearray()
        for x in range(WIDTH):
            step = x // 16 * 16
            red = 255 - step * 255 // (WIDTH - 1)
            blue = step * 255 // (WIDTH - 1)
            green = 90
            shade = 1.0 - 0.5 * (y // 15 * 15) / (HEIGHT - 1)
            color = (int(red * shade), int(green * shade), int(blue * shade))
            if x < 2 or y < 2 or x >= WIDTH - 2 or y >= HEIGHT - 2:
                color = (255, 255, 255)
            elif x < 40 and y < 40:
                color = (0, 200, 0)
            elif x >= WIDTH - 40 and y >= HEIGHT - 40:
                color = (240, 220, 0)
            row += bytes((255,) + color)
        rows.append(bytes(row))
    return b"".join(rows)


def build():
    twips_x = WIDTH * 20
    twips_y = HEIGHT * 20
    body = b""
    body += tag(69, struct.pack("<I", 0x08))                      # FileAttributes: ActionScript3
    body += tag(9, bytes((0x20, 0x20, 0x20)))                     # SetBackgroundColor
    bitmap = struct.pack("<HBHH", 1, 5, WIDTH, HEIGHT) + zlib.compress(picture_pixels(), 9)
    body += tag(36, bitmap)                                       # DefineBitsLossless2, 32-bit ARGB

    shape = BitWriter()
    shape.unsigned(1, 8)                                          # one fill style
    shape.unsigned(0x41, 8)                                       # clipped bitmap fill, smoothed
    shape.unsigned(1, 8)                                          # bitmap id 1, UI16 little endian
    shape.unsigned(0, 8)
    shape.unsigned(1, 1)                                          # matrix: has scale
    shape.unsigned(22, 5)
    shape.signed(20 << 16, 22)                                    # scale x = 20.0, bitmap pixel = 20 twips
    shape.signed(20 << 16, 22)
    shape.unsigned(0, 1)                                          # no rotate
    shape.unsigned(0, 5)                                          # translate bits = 0
    shape.align()                                                 # a MATRIX ends on a byte boundary
    shape.unsigned(0, 8)                                          # no line styles
    shape.unsigned(1, 4)                                          # NumFillBits
    shape.unsigned(0, 4)                                          # NumLineBits
    shape.unsigned(0, 1)                                          # style change record
    shape.unsigned(0, 1)                                          # new styles
    shape.unsigned(0, 1)                                          # line style
    shape.unsigned(1, 1)                                          # fill style 1
    shape.unsigned(0, 1)                                          # fill style 0
    shape.unsigned(1, 1)                                          # move to
    shape.unsigned(1, 5)                                          # move bits
    shape.signed(0, 1)
    shape.signed(0, 1)
    shape.unsigned(1, 1)                                          # fill style 1 = bitmap fill
    count = signed_bits(twips_x, twips_y, -twips_x, -twips_y)
    for dx, dy in ((twips_x, 0), (0, twips_y), (-twips_x, 0), (0, -twips_y)):
        shape.unsigned(1, 1)                                      # edge record
        shape.unsigned(1, 1)                                      # straight edge
        shape.unsigned(count - 2, 4)
        shape.unsigned(1, 1)                                      # general line
        shape.signed(dx, count)
        shape.signed(dy, count)
    shape.unsigned(0, 6)                                          # end of shape
    body += tag(32, struct.pack("<H", 2) + rect(twips_x, twips_y) + shape.to_bytes())

    body += tag(26, struct.pack("<BHH", 0x02, 1, 2))              # PlaceObject2 depth 1, character 2
    body += tag(1, b"")                                           # ShowFrame
    body += tag(0, b"")                                           # End

    header = rect(twips_x, twips_y) + struct.pack("<HH", 12 << 8, 1)
    total = 8 + len(header) + len(body)
    return b"FWS" + bytes((10,)) + struct.pack("<I", total) + header + body


if __name__ == "__main__":
    output = sys.argv[1] if len(sys.argv) > 1 else "test_assets/encoded_test.swf"
    data = build()
    with open(output, "wb") as handle:
        handle.write(data)
    print("wrote", output, len(data), "bytes")
