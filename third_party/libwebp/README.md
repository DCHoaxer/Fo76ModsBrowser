# libwebp (decoder only)

- Version: 1.6.0 (git tag `v1.6.0`)
- Source: https://github.com/webmproject/libwebp/archive/refs/tags/v1.6.0.tar.gz
- SHA-256 of the archive: `93a852c2b3efafee3723efd4636de855b46f9fe1efddd607e1f42f60fc8f2136`
- License: BSD 3-clause (`COPYING`), patent grant in `PATENTS`.

Used by the ModBrowser plugin to decode the WebP thumbnails that Nexus Mods
serves, because WIC has no WebP codec under Wine.

Copied unchanged from the archive:

- `COPYING`, `PATENTS`
- `src/dec/`: all files
- `src/dsp/`: the decoder files (`alpha_processing`, `cpu`, `dec`,
  `dec_clip_tables`, `filters`, `lossless`, `rescaler`, `upsampling`, `yuv`),
  their `_sse2.c` and `_sse41.c` variants, `lossless_avx2.c`, and all headers.
  The NEON, MIPS and MSA files and the encoder files (`enc*`, `cost*`,
  `lossless_enc*`, `ssim*`) were left out. The `_sse41.c` files and `lossless_avx2.c` are
  kept but not built: `webp_config/src/webp/config.h` (outside this folder)
  enables SSE2 only, to keep the DLL small.
- `src/utils/`: the decoder files (`bit_reader`, `color_cache`, `filters`,
  `huffman`, `palette`, `quant_levels_dec`, `random`, `rescaler`, `thread`,
  `utils`) and their headers. The bit writer, Huffman encoder and quant levels
  encoder files were left out.
- `src/webp/`: `decode.h`, `encode.h`, `format_constants.h`, `mux_types.h`,
  `types.h`. `encode.h` is only included for its constants; no encoder code is built.

No encoder, mux, demux or sharpyuv code is included, so animated WebP files
are not decoded (the decoder returns `VP8_STATUS_UNSUPPORTED_FEATURE`). The
files are compiled by the plugin's `CMakeLists.txt` (target
`mod_browser_libwebp`), without `config.h`; nothing from the archive was run.
