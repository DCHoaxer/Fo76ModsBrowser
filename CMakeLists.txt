cmake_minimum_required(VERSION 3.29)
project(fallout76_mod_browser LANGUAGES C CXX)

# Standalone SDK project. build.sh extracts xScal-SDK.zip into build/sdk
# and passes xScalPlugin_DIR=build/sdk/cmake.
find_package(xScalPlugin 5 CONFIG REQUIRED)
include("${CMAKE_CURRENT_LIST_DIR}/cmake/dynamic_crt_copy.cmake")

# Size: /Gw puts each global in its own section so the linker drops unused ones, and ThinLTO lets
# lld-link optimize and drop code across all objects and libraries (about 23 KB smaller DLL).
add_compile_options("$<$<CONFIG:MinSizeRel>:/Gw;-flto=thin>")

# libwebp 1.6.0, decoder only (third_party/libwebp/README.md). Built with
# webp_config/src/webp/config.h, which enables SSE2 only: the portable C paths
# and the SSE2 paths that x86-64 always has. The SSE4.1 and AVX2 variants are
# left out to keep the DLL small; thumbnails decode a little slower.
# Third-party warnings are off for this target only.
set(WEBP_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/libwebp")
set(WEBP_SOURCES
    dec/alpha_dec.c dec/buffer_dec.c dec/frame_dec.c dec/idec_dec.c dec/io_dec.c
    dec/quant_dec.c dec/tree_dec.c dec/vp8_dec.c dec/vp8l_dec.c dec/webp_dec.c
    dsp/alpha_processing.c dsp/cpu.c dsp/dec.c dsp/dec_clip_tables.c dsp/filters.c
    dsp/lossless.c dsp/rescaler.c dsp/upsampling.c dsp/yuv.c
    dsp/alpha_processing_sse2.c dsp/dec_sse2.c dsp/filters_sse2.c dsp/lossless_sse2.c
    dsp/rescaler_sse2.c dsp/upsampling_sse2.c dsp/yuv_sse2.c
    utils/bit_reader_utils.c utils/color_cache_utils.c utils/filters_utils.c
    utils/huffman_utils.c utils/palette.c utils/quant_levels_dec_utils.c
    utils/random_utils.c utils/rescaler_utils.c utils/thread_utils.c utils/utils.c)
list(TRANSFORM WEBP_SOURCES PREPEND "${WEBP_DIR}/src/")
add_library(mod_browser_libwebp STATIC ${WEBP_SOURCES})
target_include_directories(mod_browser_libwebp PUBLIC "${WEBP_DIR}")
# Found before the vendored tree, which has no config.h.
target_include_directories(mod_browser_libwebp BEFORE PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/webp_config")
target_compile_definitions(mod_browser_libwebp PRIVATE HAVE_CONFIG_H)
target_compile_options(mod_browser_libwebp PRIVATE /w)
set_property(TARGET mod_browser_libwebp PROPERTY
    MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# miniz 3.1.2, ZIP reading and tdefl compression (third_party/miniz/README.md).
# The reader gets its bytes through a callback, so stdio and time are off. The
# ZIP writer and the zlib-style API are off; image_swf.cpp uses tdefl directly.
set(MINIZ_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/miniz")
add_library(mod_browser_miniz STATIC "${MINIZ_DIR}/miniz.c")
target_include_directories(mod_browser_miniz PUBLIC "${MINIZ_DIR}")
target_compile_definitions(mod_browser_miniz PUBLIC
    MINIZ_NO_STDIO MINIZ_NO_TIME MINIZ_NO_ARCHIVE_WRITING_APIS MINIZ_NO_ZLIB_APIS)
target_compile_options(mod_browser_miniz PRIVATE /w)
set_property(TARGET mod_browser_miniz PROPERTY
    MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# LZMA SDK 26.04, the C 7z decoder (third_party/lzma_sdk/README.md).
set(LZMA_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/lzma_sdk/C")
set(LZMA_SOURCES
    7zAlloc.c 7zArcIn.c 7zBuf.c 7zCrc.c 7zCrcOpt.c 7zDec.c 7zFile.c 7zStream.c
    Bcj2.c Bra.c Bra86.c BraIA64.c CpuArch.c Delta.c Lzma2Dec.c LzmaDec.c
    Ppmd7.c Ppmd7Dec.c)
list(TRANSFORM LZMA_SOURCES PREPEND "${LZMA_DIR}/")
add_library(mod_browser_lzma STATIC ${LZMA_SOURCES})
target_include_directories(mod_browser_lzma PUBLIC "${LZMA_DIR}")
target_compile_options(mod_browser_lzma PRIVATE /w)
set_property(TARGET mod_browser_lzma PROPERTY
    MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# UnRAR 7.3.1 built the way UnRARDll.vcxproj does it: RARDLL interface, no
# console output. rarpch.cpp only creates the precompiled header and is left out.
set(UNRAR_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/unrar")
set(UNRAR_SOURCES
    archive arcread blake2s cmddata consio crc crypt dll encname errhnd extinfo
    extract filcreat file filefn filestr find getbits global hash headers isnt
    largepage match motw options pathfn qopen rar rarvm rawread rdwrfn rijndael
    rs16 rs scantree secpassword sha1 sha256 smallfn strfn strlist system
    threadpool timefn ui unicode unpack volume)
list(TRANSFORM UNRAR_SOURCES PREPEND "${UNRAR_DIR}/")
list(TRANSFORM UNRAR_SOURCES APPEND ".cpp")
add_library(mod_browser_unrar STATIC ${UNRAR_SOURCES})
# UnRAR includes SDK headers with Windows capitalisation (PowrProf.h, Sddl.h,
# Wbemidl.h); the xwin headers are lower case and the build host is case
# sensitive. These forwarding headers live in the build directory, so the
# vendored files stay unchanged.
set(UNRAR_SHIM_DIR "${CMAKE_CURRENT_BINARY_DIR}/unrar_include_shims")
file(WRITE "${UNRAR_SHIM_DIR}/PowrProf.h" "#include <powrprof.h>\n")
file(WRITE "${UNRAR_SHIM_DIR}/Sddl.h" "#include <sddl.h>\n")
file(WRITE "${UNRAR_SHIM_DIR}/Wbemidl.h" "#include <wbemidl.h>\n")
target_include_directories(mod_browser_unrar PRIVATE "${UNRAR_SHIM_DIR}")
# The same for the import libraries that os.hpp requests with #pragma comment(lib).
foreach(pair "shlwapi.lib=Shlwapi.lib" "powrprof.lib=PowrProf.lib" "psapi.lib=Psapi.lib")
    string(REPLACE "=" ";" pair "${pair}")
    list(GET pair 0 real_name)
    list(GET pair 1 pragma_name)
    file(COPY_FILE "${XWIN_ROOT}/sdk/lib/um/x86_64/${real_name}"
        "${UNRAR_SHIM_DIR}/${pragma_name}" ONLY_IF_DIFFERENT)
endforeach()
target_link_directories(mod_browser_unrar INTERFACE "${UNRAR_SHIM_DIR}")
target_compile_features(mod_browser_unrar PRIVATE cxx_std_17)
target_compile_definitions(mod_browser_unrar PRIVATE RARDLL UNRAR SILENT)
target_compile_options(mod_browser_unrar PRIVATE /w /EHsc)
# These files use SSSE3/SSE4.1/AES intrinsics; clang needs the target features
# (cl.exe does not). UnRAR picks the code path with cpuid at run time.
set_source_files_properties(
    "${UNRAR_DIR}/blake2s.cpp" "${UNRAR_DIR}/rijndael.cpp" "${UNRAR_DIR}/rs16.cpp"
    PROPERTIES COMPILE_OPTIONS "/clang:-mssse3;/clang:-msse4.1;/clang:-maes")
set_property(TARGET mod_browser_unrar PROPERTY
    MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# Everything except plugin.cpp, so the tests link the same code as the DLL.
add_library(mod_browser_core STATIC
    src/account_client.cpp
    src/account_worker.cpp
    src/browser_settings.cpp
    src/description_blocks.cpp
    src/detail_image_loader.cpp
    src/download_link.cpp
    src/file_download.cpp
    src/file_io.cpp
    src/gamepad_buttons.cpp
    src/image_decoder.cpp
    src/image_swf.cpp
    src/image_download.cpp
    src/ini_edit.cpp
    src/install_paths.cpp
    src/install_record.cpp
    src/install_worker.cpp
    src/mod_archive.cpp
    src/mod_cache.cpp
    src/mod_files.cpp
    src/mod_installer.cpp
    src/mod_page.cpp
    src/nexus_client.cpp
    src/nexus_credentials.cpp
    src/nexus_login.cpp
    src/oauth.cpp
    src/oauth_callback.cpp
    src/rest_connection.cpp
    src/thumbnail_data.cpp
    src/thumbnail_loader.cpp
    src/thumbnail_store.cpp
    src/ui_language.cpp
    src/ui_text.cpp
    src/viewer_state.cpp)
target_compile_features(mod_browser_core PUBLIC cxx_std_20)
target_compile_definitions(mod_browser_core PUBLIC
    UNICODE
    _UNICODE
    WIN32_LEAN_AND_MEAN
    NOMINMAX)
target_compile_options(mod_browser_core PRIVATE
    $<$<COMPILE_LANGUAGE:CXX>:/W4 /WX /permissive- /Zc:__cplusplus /EHsc>)
target_include_directories(mod_browser_core PUBLIC src)
# mod_archive.cpp includes "unrar/dll.hpp"; the UnRAR directory itself stays off
# the include path because it has a version.hpp of its own.
target_include_directories(mod_browser_core PRIVATE third_party)
target_link_libraries(mod_browser_core PUBLIC xscal::plugin_sdk mod_browser_libwebp mod_browser_miniz
    mod_browser_lzma mod_browser_unrar winhttp windowscodecs ole32 uuid ws2_32 bcrypt crypt32)
set_property(TARGET mod_browser_core PROPERTY
    MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

xscal_add_plugin(mod_browser_plugin
    OUTPUT_NAME Fallout76_ModBrowser
    SOURCES
    plugin.cpp
    src/menu_diagnostics.cpp
    src/swf_link.cpp)
# The SDK links the CRT statically. Fallout76.exe itself imports
# vcruntime140.dll, vcruntime140_1.dll and msvcp140.dll, so the plugin uses
# the dynamic CRT.
set_property(TARGET mod_browser_plugin PROPERTY
    MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")
target_include_directories(mod_browser_plugin PRIVATE src)
target_link_libraries(mod_browser_plugin PRIVATE mod_browser_core_dynamic_crt shell32)
target_compile_options(mod_browser_plugin PRIVATE
    $<$<COMPILE_LANGUAGE:CXX>:/WX /EHsc>)

add_custom_command(TARGET mod_browser_plugin POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/README.md"
        "$<TARGET_FILE_DIR:mod_browser_plugin>/Fallout76_ModBrowser.README.md"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/ModBrowser.json"
        "$<TARGET_FILE_DIR:mod_browser_plugin>/ModBrowser.json"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/ModBrowser_lang.json"
        "$<TARGET_FILE_DIR:mod_browser_plugin>/ModBrowser_lang.json"
    VERBATIM)

# The plugin DLL links these copies; tests and tools link the originals.
xscal_add_dynamic_crt_copy(mod_browser_libwebp)
xscal_add_dynamic_crt_copy(mod_browser_miniz)
xscal_add_dynamic_crt_copy(mod_browser_lzma)
xscal_add_dynamic_crt_copy(mod_browser_unrar)
# The copy function does not carry link directories; the copy needs the shims too.
target_link_directories(mod_browser_unrar_dynamic_crt INTERFACE "${UNRAR_SHIM_DIR}")
xscal_add_dynamic_crt_copy(mod_browser_core)

option(MOD_BROWSER_BUILD_TESTS "Build the ModBrowser tests" OFF)
if(MOD_BROWSER_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
