# Test data

`base64_expected.txt` holds expected values for the base64 payloads that the plugin sends to the SWF.
They were made with Python's `base64` and `zlib` modules, not with the plugin code, and
`testBase64Payloads` in `tests/mod_browser_tests.cpp` compares the plugin's output with them.

- `bytes0to255.base64`: base64 of the 256 bytes 0, 1, ..., 255.
- The 320x180 test picture has the pixel (x, y) = A 0xFF, R `x * 255 / 319`, G `y * 255 / 179`,
  B `(x + y) & 0xFF` (integer division), 4 bytes per pixel in the order A, R, G, B, rows from the top.
  The payload is `"320,180,"` followed by the base64 of the 230,400 bytes.
  - `payloadLength` 307208, `payloadHead` (first 48 characters), `payloadTail` (last 16 characters),
    `payloadCrc32` (CRC-32 of the payload text).
  - `rawLength`, `rawCrc32`, `rawAdler32` of the 230,400 bytes before encoding.

`mod_287_details.json` is the real anonymous response to the details query for mod 287 (SFE),
fetched on 2026-10-17. `mod_287_description.txt` is its `description` field, unchanged (BBCode
with `<br />` breaks, `&#92;` entities, no-break spaces and a byte order mark).

`mod_287_files.json` is the real anonymous response to the `modFiles` query for mod 287, fetched on
2026-10-17: 107 files, one MAIN (file 21217, version 0.0.116), 103 ARCHIVED and 3 REMOVED, all but
one in group 1309447. `sizeInBytes` is a string in the response.

The test also writes the full payload to `data\argb_320x180_payload.txt` next to the test executable.

To check `swf/src/Base64Bytes.as` against these values, decode `bytes0to255.base64` (expect byte `i` at index
`i`) and the payload text after the second comma (expect the first pixel bytes `FF 00 00 00`, the second
`FF 00 00 01`, and 230,400 bytes with the CRC-32 above).

`account_*.json` are sample responses of the Nexus Mods v1 REST API, written by hand from the field names of
the public API (`/v1/users/validate.json`, `/v1/user/endorsements.json`, `/v1/user/tracked_mods.json`) and not
fetched with a real key. The key `SECRET-KEY-123` in them is made up; the tests check that it never reaches a
log line or a JSON text for the window. `account_error_not_downloaded.json` is the error body shape the tests
use for an endorse request that Nexus refuses.

## archives/

Archives for the tests of `src/mod_archive.cpp`. `make_archives.py` (run with `python3 -I`
on the host, needs `/usr/bin/7z`) writes everything except the `.rar` files:

- `sample.zip` (Python `zipfile`, deflate) and `sample.7z` (7-Zip 26.03, default LZMA2 solid):
  the same nine entries: `Data/TestMod - Main.ba2` (3012 bytes), `Data/Café Mod.ba2` (112),
  `Extras/Nested/Big - Textures.BA2` (3,000,012), `Data/empty.txt` (0), `readme.txt`, `dxgi.dll`
  and the folders `Data`, `Extras`, `Extras/Nested`. The `.ba2` files are not real archives: the
  header `BTDX`, version 1, `GNRL` or `DX10`, then bytes `(i * step + 3) & 0xFF`.
- `backslash.zip` (entry `Data\Back - Slash.ba2`), `traversal.zip` (entry `../escape.ba2`),
  `bad_crc.zip` (stored, the second entry has one changed data byte so its CRC-32 fails),
  `not_an_archive.zip` (plain text).
- `password.zip` (ZipCrypto), `password_aes.zip` (AES-256), `password.7z` (encrypted data),
  `password_headers.7z` (`-mhe=on`, encrypted file list); all made with `7z -psecret`.

The `.rar` files come from the libarchive test suite
(https://github.com/libarchive/libarchive/tree/master/libarchive/test, files `*.rar.uu`, decoded
with Python's `binascii.a2b_uu`; there is no RAR creator on the build host). SHA-256 of the
downloaded `.uu` files:

| File | SHA-256 of the `.uu` | Content |
| --- | --- | --- |
| `test_read_format_rar.rar` | `d1e75b4120995bce82fc4e72ebf8b80d18ea69fa34ac62de383b8393f92afa09` | RAR 1.5-4.x format: `test.txt`, symbolic link `testlink`, `testdir/test.txt`, folders `testdir`, `testemptydir` |
| `test_read_format_rar5_stored.rar` | `ec73ba623a8e8eee4909dcdf45f0526ff9adc1d856d054ce742e6c1ba1fb5fa8` | RAR 5, stored: `helloworld.txt` |
| `test_read_format_rar5_compressed.rar` | `7a87af5035430d2307f9a183b2da8a71c95b3c0a5b8e8d1f172ef3343d4b8620` | RAR 5, compressed: `test.bin` (1200 bytes, CRC-32 `0x7cca70cd`) |
| `test_read_format_rar5_encrypted.rar` | `5cc262d34226c3c9298df7bda065eee1523f8ff6ebaced486f48117095661a0b` | RAR 5: `a.txt`, `c.txt` plain, `b.txt`, `d.txt` encrypted |
| `test_read_format_rar5_encrypted_filenames.rar` | `f113860fd2f06aa13b2f933150a1f80988038cdeef393fbb6a1a0d302c86148e` | RAR 5 with encrypted headers |

None of the RAR samples holds a `.ba2` file, so the RAR tests extract the text files by index.

`archives/ba2_only.zip` and `archives/ba2_text.zip` hold the `.ba2` files of `sample.zip`, the second one with
`readme.txt` and `Data/empty.txt`. `appledouble.zip`, `ba2_empty.zip`, `ba2_no_btdx.zip`, `optional.zip`,
`update.zip` and `big_solid.7z` (one solid block of 1.1 GiB of zeros) are written by
`python3 -I tests/data/make_archives.py install` for the install tests in `tests/install_tests.cpp`.
