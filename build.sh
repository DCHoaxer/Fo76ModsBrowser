#!/usr/bin/env bash
set -euo pipefail

project_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
# MOD_BROWSER_BUILD_DIR lets parallel builds use their own folder.
build_dir=${MOD_BROWSER_BUILD_DIR:-"${project_dir}/build"}
sdk_archive=${XSCAL_SDK_ARCHIVE:-"${project_dir}/xScal-SDK.zip"}
sdk_dir="${build_dir}/sdk"
xwin_root=${XWIN_ROOT:-"${HOME}/.xwin"}
wine_prefix=${XSCAL_WINEPREFIX:-"${build_dir}/wine"}
signing_key=${XSCAL_SIGNING_KEY:-"${HOME}/xscal-signing/project.key"}
signing_certificate=${XSCAL_SIGNING_CERTIFICATE:-"${HOME}/xscal-signing/project.xcert"}
config=MinSizeRel
build_tests=OFF

if [[ ${1:-} == "--tests" ]]; then
    build_tests=ON
elif [[ $# -ne 0 ]]; then
    echo "Usage: ./build.sh [--tests]" >&2
    exit 2
fi

for file in "${sdk_archive}" "${signing_key}" "${signing_certificate}"; do
    if [[ ! -f ${file} ]]; then
        echo "Error: ${file} does not exist." >&2
        exit 1
    fi
done

# The archive holds a top-level sdk/ directory.
if [[ ! -f ${sdk_dir}/bin/xscal-sign.exe || ${sdk_archive} -nt ${sdk_dir}/bin/xscal-sign.exe ]]; then
    cmake -E rm -rf "${sdk_dir}"
    mkdir -p "${build_dir}"
    (cd "${build_dir}" && cmake -E tar xf "${sdk_archive}")
fi

mkdir -p "${wine_prefix}"
if [[ ! -f ${wine_prefix}/system.reg ]]; then
    WINEPREFIX="${wine_prefix}" WINEDEBUG=-all wineboot -u
fi

cmake -S "${project_dir}" -B "${build_dir}" -G Ninja \
    -DCMAKE_BUILD_TYPE="${config}" \
    -DCMAKE_TOOLCHAIN_FILE="${sdk_dir}/cmake/toolchains/xwin-clang.cmake" \
    -DXWIN_ROOT="${xwin_root}" \
    -DxScalPlugin_DIR="${sdk_dir}/cmake" \
    -DXSCAL_SIGNING_KEY="${signing_key}" \
    -DXSCAL_SIGNING_CERTIFICATE="${signing_certificate}" \
    -DXSCAL_SIGNING_WINEPREFIX="${wine_prefix}" \
    -DMOD_BROWSER_BUILD_TESTS="${build_tests}" \
    -DXSCAL_ROOT="${XSCAL_ROOT:-}"
cmake --build "${build_dir}"

plugin_path="${build_dir}/${config}/Data/XSCAL/Plugins/Fallout76_ModBrowser.dll"
for file in "${plugin_path}" "${plugin_path}.sig"; do
    if [[ ! -f ${file} ]]; then
        echo "Error: the build did not produce ${file}." >&2
        exit 1
    fi
done

windows_path=$(WINEPREFIX="${wine_prefix}" WINEDEBUG=-all winepath -w "${plugin_path}")
WINEPREFIX="${wine_prefix}" WINEDEBUG=-all \
    wine64 "${sdk_dir}/bin/xscal-sign.exe" verify "${windows_path}"
echo "Built ${plugin_path}"

if [[ ${build_tests} == ON ]]; then
    WINEPREFIX="${wine_prefix}" WINEDEBUG=-all \
        wine64 "${build_dir}/tests/mod_browser_tests.exe"
fi
