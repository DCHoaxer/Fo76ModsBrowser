#!/usr/bin/env bash
# Builds dist/ from src/ with the Apache Flex SDK 4.16.1 compiler.
#
#   FLEX_HOME   Flex SDK root (default: ~/sdks/flex-4.16.1). Needs
#               frameworks/libs/player/32.0/playerglobal.swc.
#   BA2_NAME    archive file name in dist/ (default: ModBrowser.ba2)
set -euo pipefail
cd "$(dirname "$0")"

FLEX_HOME="${FLEX_HOME:-$HOME/sdks/flex-4.16.1}"
BA2_NAME="${BA2_NAME:-ModBrowser.ba2}"
export FLEX_HOME
# flex-config.xml resolves {playerglobalHome} from this variable.
export PLAYERGLOBAL_HOME="${PLAYERGLOBAL_HOME:-$FLEX_HOME/frameworks/libs/player}"

# playerglobal 32.0 is only the API declaration library. The output stays SWF 19.
COMMON=(-target-player=32.0 -swf-version=19 -debug=false -optimize=true
        -static-link-runtime-shared-libraries=true)

mkdir -p build dist/interface dist/standalone

# 1. Declarations of the game classes ModBrowserWindow extends (Shared.AS3.MenuComponent and its
#    bases). They are compiled to a SWC that mxmlc links as external: the SWF is type-checked
#    against the stubs but does not contain them, so the game's own classes are used at run time.
"$FLEX_HOME/bin/compc" "${COMMON[@]}" \
    -source-path externs \
    -include-sources externs \
    -output build/externs.swc \
    > build/compc.log 2>&1 || { cat build/compc.log; exit 1; }

report() {
    echo "$1: $(grep -c 'Warning' "build/$1.log" || true) warnings, $(grep -c 'Error' "build/$1.log" || true) errors (build/$1.log)"
}

# 2. The window. The game classes stay external.
"$FLEX_HOME/bin/mxmlc" "${COMMON[@]}" \
    -source-path src \
    -external-library-path+=build/externs.swc \
    -define=CONFIG::forceTestData,false \
    -output dist/interface/ModBrowser.swf \
    src/ModBrowser.as \
    > build/ModBrowser.log 2>&1 || { cat build/ModBrowser.log; exit 1; }
report ModBrowser

# 3. Standalone copy for a plain Flash player: the stubs are compiled in and the window fills
#    itself with three fixed mods. It is not packed into the BA2.
"$FLEX_HOME/bin/mxmlc" "${COMMON[@]}" \
    -source-path src externs \
    -define=CONFIG::forceTestData,true \
    -output dist/standalone/ModBrowserStandalone.swf \
    src/ModBrowser.as \
    > build/ModBrowserStandalone.log 2>&1 || { cat build/ModBrowserStandalone.log; exit 1; }
report ModBrowserStandalone

# 4. Loader and font test.
"$FLEX_HOME/bin/mxmlc" "${COMMON[@]}" \
    -source-path src \
    -output dist/interface/LoadTest.swf \
    src/LoadTest.as \
    > build/LoadTest.log 2>&1 || { cat build/LoadTest.log; exit 1; }
report LoadTest

# 5. Every SWF in dist/interface goes into the archive as interface/<name>.swf.
mapfile -t ARCHIVE_FILES < <(cd dist && find interface -type f -name '*.swf' | LC_ALL=C sort)
python3 -I tools/pack_ba2.py "dist/$BA2_NAME" dist "${ARCHIVE_FILES[@]}"

echo "built: dist/interface/ModBrowser.swf ($(stat -c %s dist/interface/ModBrowser.swf) bytes), dist/interface/LoadTest.swf ($(stat -c %s dist/interface/LoadTest.swf) bytes), dist/$BA2_NAME"
