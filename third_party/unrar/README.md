# UnRAR (RARDLL interface)

- Version: 7.3.1 (`unrar/version.hpp`: 7.30 beta 1)
- Source: https://www.rarlab.com/rar/unrarsrc-7.3.1.tar.gz
  (listed on https://www.rarlab.com/rar_add.htm)
- SHA-256 of the archive: `634900842a3737d9cc15bbcc71d4c74cc713437e0bca296a573424fe5f2660ab`
- License: the UnRAR license in `license.txt`, copied unchanged. It allows use in
  other software to read RAR archives, but not to create RAR-compatible archivers
  or to re-create the RAR compression algorithm. The paragraph that has to be
  distributed with the code is quoted in `../../README.md`, which ships next to
  the DLL.

Used by `src/mod_archive.cpp` to list and extract `.rar` mod archives (RAR 1.5
to 5.x formats that UnRAR reads).

All `*.cpp`, `*.hpp`, `license.txt`, `readme.txt` and `acknow.txt` from the
`unrar/` directory of the archive were copied unchanged, except `rarpch.cpp`
(it only creates a precompiled header). The makefiles, the Visual Studio
projects, `dll.def`, `dll_nocrypt.def` and `dll.rc` were not copied. Several
files are only included by other files (`unpack15.cpp`, `unpack20.cpp`,
`unpack30.cpp`, `unpack50*.cpp`, `crypt1.cpp`..`crypt5.cpp`, `ui*.cpp`,
`win32*.cpp`, `blake2s_sse.cpp` and others).

The build follows `UnRARDll.vcxproj`: the `.cpp` list of that project, with the
defines `RARDLL`, `UNRAR` and `SILENT`, as target `mod_browser_unrar` with
warnings off. Because the vendored files stay unchanged, `CMakeLists.txt`
creates forwarding headers (`PowrProf.h`, `Sddl.h`, `Wbemidl.h`) and copies of
three import libraries (`Shlwapi.lib`, `PowrProf.lib`, `Psapi.lib`) into the
build directory, since the xwin SDK uses lower-case names and the build host is
case sensitive. `blake2s.cpp`, `rijndael.cpp` and `rs16.cpp` are compiled with
`-mssse3 -msse4.1 -maes`; UnRAR picks those code paths with cpuid at run time.
Nothing from the archive was run.

`mod_archive.cpp` calls `RAROpenArchiveEx`, `RARReadHeaderEx`, `RARProcessFileW`
and `RARCloseArchive`, with no password callback, so encrypted files and
encrypted headers give "Archive is password protected". Multi-volume archives
are refused. UnRAR keeps global state (`ErrHandler`), so only one RAR archive
should be read at a time.
