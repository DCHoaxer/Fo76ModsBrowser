# miniz (ZIP reader)

- Version: 3.1.2 (GitHub release `3.1.2`)
- Source: https://github.com/richgel999/miniz/releases/download/3.1.2/miniz-3.1.2.zip
- SHA-256 of the archive: `f0446d863f9c19926ad9483c523fdc42e42b8d4a6a431d27e09d49c79a140d9a`
- License: MIT (`LICENSE`, copied unchanged).

Used by `src/mod_archive.cpp` to list and extract `.zip` mod archives, and by
`src/image_swf.cpp` for deflate.

Copied unchanged from the archive: `miniz.c` and `miniz.h` (the amalgamated
sources) and `LICENSE`. The examples, `ChangeLog.md` and `readme.md` were left
out. Nothing from the archive was run.

The plugin's `CMakeLists.txt` builds `miniz.c` as target `mod_browser_miniz`
with `MINIZ_NO_STDIO`, `MINIZ_NO_TIME`, `MINIZ_NO_ARCHIVE_WRITING_APIS` (no ZIP
writer) and `MINIZ_NO_ZLIB_APIS`, so the DLL holds the ZIP reader, the inflate
code and the tdefl deflate code. `src/image_swf.cpp` calls
`tdefl_compress_mem_to_mem` to compress the bitmap data of the generated SWF
files. The reader gets its bytes through a read callback
on a Win32 file handle, which handles wide paths and files over 4 GB (ZIP64);
extraction goes through `mz_zip_reader_extract_to_callback`, so file data is
never held in memory as a whole.
