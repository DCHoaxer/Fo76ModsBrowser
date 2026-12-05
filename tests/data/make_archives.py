"""Writes the ZIP and 7z test archives into tests/data/archives/.

Run on the host (needs /usr/bin/7z for the 7z and password-protected files):

    python3 -I tests/data/make_archives.py          # everything
    python3 -I tests/data/make_archives.py install  # only the archives of tests/install_tests.cpp

The RAR files are not made here; they come from libarchive (see README.md).
"""

import subprocess
import sys
import tempfile
import zipfile
from pathlib import Path

OUT = Path(__file__).resolve().parent / "archives"
SEVEN_ZIP = "/usr/bin/7z"
PASSWORD = "secret"
FIXED_TIME = (2026, 1, 2, 3, 4, 6)


def pattern(size, step):
    return bytes((i * step + 3) & 0xFF for i in range(size))


# Path in the archive -> bytes. Directory entries are added separately.
FILES = {
    "Data/TestMod - Main.ba2": b"BTDX\x01\x00\x00\x00GNRL" + pattern(3000, 7),
    "Data/Café Mod.ba2": b"BTDX\x01\x00\x00\x00GNRL" + pattern(100, 11),
    "Extras/Nested/Big - Textures.BA2": b"BTDX\x01\x00\x00\x00DX10" + pattern(3_000_000, 13),
    "readme.txt": b"Install the .ba2 files.\r\n",
    "dxgi.dll": b"MZ" + pattern(62, 5),
    "Data/empty.txt": b"",
}
DIRECTORIES = ["Data/", "Extras/", "Extras/Nested/"]
BA2_FILES = {name: data for name, data in FILES.items() if name.lower().endswith(".ba2")}
BA2_TEXT_FILES = {name: data for name, data in FILES.items() if name.lower().endswith((".ba2", ".txt"))}

# Small content for the password-protected archives.
SMALL_FILES = {
    "Data/Locked - Main.ba2": b"BTDX\x01\x00\x00\x00GNRL" + pattern(500, 3),
    "readme.txt": b"Locked.\r\n",
}


def write_zip(path, files, directories, compression):
    with zipfile.ZipFile(path, "w", compression) as archive:
        for name in directories:
            info = zipfile.ZipInfo(name, FIXED_TIME)
            info.external_attr = 0o40755 << 16
            archive.writestr(info, b"")
        for name, data in files.items():
            info = zipfile.ZipInfo(name, FIXED_TIME)
            info.compress_type = compression
            info.external_attr = 0o100644 << 16
            archive.writestr(info, data)


def write_tree(root, files):
    for name, data in files.items():
        target = root / name
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(data)


def run_7z(arguments, cwd):
    subprocess.run([SEVEN_ZIP, *arguments], cwd=cwd, check=True, stdout=subprocess.DEVNULL)


BTDX = b"BTDX\x01\x00\x00\x00GNRL"
# 1.1 GiB of zeros compress to a few hundred KB in one solid block; sevenZipUnpackLimit() is 1 GiB.
BIG_BLOCK_BYTES = 1100 * 1024 * 1024


def write_install_archives():
    OUT.mkdir(exist_ok=True)
    junk = b"\x00\x05\x16\x07\x00\x02\x00\x00Mac OS X        " + bytes(200)
    # AppleDouble files that macOS adds next to every file: not part of the mod.
    write_zip(OUT / "appledouble.zip", {
        "Data/AD - Main.ba2": BTDX + pattern(400, 5),
        "__MACOSX/Data/._AD - Main.ba2": junk,
        "__MACOSX/._Data": junk,
        "Data/._AD - Main.ba2": junk,
        "readme.txt": b"Readme.\r\n",
        "._readme.txt": junk,
    }, [], zipfile.ZIP_DEFLATED)
    # .ba2 files that are not BA2 archives.
    write_zip(OUT / "ba2_empty.zip", {"Empty - Main.ba2": b""}, [], zipfile.ZIP_STORED)
    write_zip(OUT / "ba2_no_btdx.zip", {"Fake - Main.ba2": b"NOT-A-BA2" + pattern(100, 3)}, [],
              zipfile.ZIP_STORED)
    # A second file of the same mod: other archive names than sample.zip.
    write_zip(OUT / "optional.zip", {"Optional - Main.ba2": BTDX + pattern(700, 17)}, [],
              zipfile.ZIP_DEFLATED)
    # An update of sample.zip: one archive with new content; the other two archives are gone.
    write_zip(OUT / "update.zip", {"TestMod - Main.ba2": BTDX + pattern(500, 9)}, [],
              zipfile.ZIP_DEFLATED)
    with tempfile.TemporaryDirectory() as temp:
        tree = Path(temp) / "tree"
        tree.mkdir()
        with open(tree / "Huge - Main.ba2", "wb") as huge:
            huge.write(BTDX)
            huge.truncate(BIG_BLOCK_BYTES)
        (tree / "Small - Main.ba2").write_bytes(BTDX + pattern(100, 7))
        target = OUT / "big_solid.7z"
        target.unlink(missing_ok=True)
        run_7z(["a", "-t7z", "-bd", "-y", "-mx=1", "-ms=on", str(target), "Huge - Main.ba2",
                "Small - Main.ba2"], tree)


def main():
    if sys.argv[1:] == ["install"]:
        write_install_archives()
        return 0
    OUT.mkdir(exist_ok=True)

    write_zip(OUT / "sample.zip", FILES, DIRECTORIES, zipfile.ZIP_DEFLATED)
    # Only the .ba2 files of sample.zip: the archive the browser installs.
    write_zip(OUT / "ba2_only.zip", BA2_FILES, DIRECTORIES, zipfile.ZIP_DEFLATED)
    # The .ba2 files with the readme and the empty text file: .txt files do not stop an install.
    write_zip(OUT / "ba2_text.zip", BA2_TEXT_FILES, DIRECTORIES, zipfile.ZIP_DEFLATED)

    # Names with Windows separators and with a parent-directory component.
    write_zip(OUT / "backslash.zip", {"Data\\Back - Slash.ba2": b"BTDX-backslash"}, [],
              zipfile.ZIP_STORED)
    write_zip(OUT / "traversal.zip", {"../escape.ba2": b"BTDX-escape"}, [], zipfile.ZIP_STORED)

    # The second entry is stored with one data byte changed, so its CRC-32 does not match.
    bad_zip = OUT / "bad_crc.zip"
    write_zip(bad_zip, {"Good - Ok.ba2": b"BTDX-good-data", "Bad - CRC.ba2": b"BTDX-bad-data-xyz"}, [],
              zipfile.ZIP_STORED)
    raw = bytearray(bad_zip.read_bytes())
    position = raw.index(b"BTDX-bad-data-xyz")
    raw[position + 6] ^= 0x01
    bad_zip.write_bytes(raw)

    (OUT / "not_an_archive.zip").write_bytes(b"This is plain text, not a ZIP file.\n")

    with tempfile.TemporaryDirectory() as temp:
        tree = Path(temp) / "tree"
        write_tree(tree, FILES)
        for name in DIRECTORIES:
            (tree / name).mkdir(parents=True, exist_ok=True)
        sample = OUT / "sample.7z"
        sample.unlink(missing_ok=True)
        run_7z(["a", "-t7z", "-bd", "-y", str(sample), "Data", "Extras", "readme.txt", "dxgi.dll"],
               tree)

        locked = Path(temp) / "locked"
        write_tree(locked, SMALL_FILES)
        for name, arguments in {
            "password.zip": ["-tzip", "-mem=ZipCrypto"],
            "password_aes.zip": ["-tzip", "-mem=AES256"],
            "password.7z": ["-t7z"],
            "password_headers.7z": ["-t7z", "-mhe=on"],
        }.items():
            target = OUT / name
            target.unlink(missing_ok=True)
            run_7z(["a", *arguments, f"-p{PASSWORD}", "-bd", "-y", str(target), "Data", "readme.txt"],
                   locked)

    write_install_archives()


if __name__ == "__main__":
    sys.exit(main())
