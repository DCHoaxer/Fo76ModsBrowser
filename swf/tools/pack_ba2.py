#!/usr/bin/env python3
"""Pack files into a Fallout 76 general (GNRL) BA2 archive, stored uncompressed.

Usage: pack_ba2.py <out.ba2> <root_dir> <relative_path> [<relative_path> ...]

Each relative path is the path inside the archive (for example
interface/ModBrowser.swf) and is read from <root_dir>/<relative_path>.
Copied from ImprovedHUD tools/pack_ba2.py. Layout: version 1, 36-byte file records,
flags 0x00100100, alignment marker 0xBAADF00D, name table at the end.
"""
import struct
import sys

# Standard reflected CRC32 table (polynomial 0xEDB88320). Bethesda's path hash
# uses this table with a zero start value and no final XOR, so it is not
# zlib.crc32; the table is built here.
_TABLE = []
for _n in range(256):
    _c = _n
    for _ in range(8):
        _c = (_c >> 1) ^ 0xEDB88320 if _c & 1 else _c >> 1
    _TABLE.append(_c)


def bs_hash(text):
    crc = 0
    for ch in text.encode("ascii"):
        crc = (crc >> 8) ^ _TABLE[(crc ^ ch) & 0xFF]
    return crc


def record_fields(archive_path):
    """Return (name_hash, ext4, dir_hash) for a path inside the archive."""
    path = archive_path.replace("/", "\\").lower()
    directory, _, filename = path.rpartition("\\")
    stem, _, ext = filename.rpartition(".")
    ext4 = ext.encode("ascii")[:4].ljust(4, b"\0")
    return bs_hash(stem), ext4, bs_hash(directory)


def pack(out_path, root, names):
    header_size = 24
    record_size = 36
    blobs = []
    for name in names:
        with open(f"{root}/{name}", "rb") as f:
            blobs.append(f.read())

    offset = header_size + record_size * len(names)
    records = b""
    data = b""
    for name, blob in zip(names, blobs):
        name_hash, ext4, dir_hash = record_fields(name)
        records += struct.pack(
            "<I4sIIQIII",
            name_hash, ext4, dir_hash,
            0x00100100,      # flags, same value as the shipped archive
            offset + len(data),
            0,               # packed size 0 = stored uncompressed
            len(blob),
            0xBAADF00D,
        )
        data += blob

    name_table_offset = offset + len(data)
    name_table = b""
    for name in names:
        encoded = name.encode("ascii")
        name_table += struct.pack("<H", len(encoded)) + encoded

    header = struct.pack("<4sI4sIQ", b"BTDX", 1, b"GNRL", len(names), name_table_offset)
    with open(out_path, "wb") as f:
        f.write(header + records + data + name_table)


if __name__ == "__main__":
    if len(sys.argv) < 4:
        sys.exit(__doc__)
    pack(sys.argv[1], sys.argv[2], sys.argv[3:])
