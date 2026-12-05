// libwebp build settings of ModBrowser. With HAVE_CONFIG_H defined, src/dsp/cpu.h enables only the
// instruction sets named here, so the SSE4.1 and AVX2 variants (and their run-time dispatch) are not
// built. SSE2 is part of every x86-64 CPU. Threads are not used (WEBP_USE_THREAD stays undefined).
#ifndef MOD_BROWSER_WEBP_CONFIG_H
#define MOD_BROWSER_WEBP_CONFIG_H

#define WEBP_HAVE_SSE2 1

#endif
