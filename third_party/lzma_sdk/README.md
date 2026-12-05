# LZMA SDK (7z decoder)

- Version: 26.04
- Source: https://github.com/ip7z/7zip/releases/download/26.04/lzma2604.7z
  (the link on https://www.7-zip.org/sdk.html)
- SHA-256 of the archive: `bd98058d0e12c5da970dd4e5e1d8fa24f2d704914d96e69c28f92ed45421a439`
- License: public domain, written by Igor Pavlov. The notice is in
  `lzma-sdk.txt` (`DOC/lzma-sdk.txt` of the archive, copied unchanged); each
  source file also carries its own "Public domain" header line.

Used by `src/mod_archive.cpp` to list and extract `.7z` mod archives. The
archive was unpacked with the host's 7z into an empty scratch directory; only
the `C/` files below were copied, unchanged:

- Sources: `7zAlloc.c`, `7zArcIn.c`, `7zBuf.c`, `7zCrc.c`, `7zCrcOpt.c`,
  `7zDec.c`, `7zFile.c`, `7zStream.c`, `Bcj2.c`, `Bra.c`, `Bra86.c`,
  `BraIA64.c`, `CpuArch.c`, `Delta.c`, `Lzma2Dec.c`, `LzmaDec.c`, `Ppmd7.c`,
  `Ppmd7Dec.c`.
- Headers: `7z.h`, `7zAlloc.h`, `7zBuf.h`, `7zCrc.h`, `7zFile.h`, `7zTypes.h`,
  `7zVersion.h`, `7zWindows.h`, `Bcj2.h`, `Bra.h`, `Compiler.h`, `CpuArch.h`,
  `Delta.h`, `Lzma2Dec.h`, `LzmaDec.h`, `Ppmd.h`, `Ppmd7.h`, `Precomp.h`,
  `RotateDefs.h`.

Everything else (encoders, multi-threaded decoders, AES, SHA-256, XZ, the
C++/C#/Java trees, the samples and the Windows binaries) was left out. Without
`Aes.c` the decoder does not open encrypted 7z data; `mod_archive.cpp` detects
the 7zAES coder and reports "Archive is password protected". The files are built
as target `mod_browser_lzma` with warnings off. Nothing from the archive was run.

Memory: `SzArEx_Extract` unpacks the whole solid block that holds the requested
file into one buffer, so extracting one file from a solid 7z archive needs as
much memory as the unpacked size of that block.
