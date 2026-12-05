# Fo76 Mods Browser

An xScal plugin for Fallout 76. It adds a BROWSE MODS entry to the main menu that lists
Fallout 76 mods from Nexus Mods, shows their details and, with a Premium account, installs them.

![Mods Browser](screenshot.png)

## Install

1. Copy `Fallout76_ModBrowser.dll`, `Fallout76_ModBrowser.dll.sig`, `ModBrowser.json` and
   `ModBrowser_lang.json` to `Data/XSCAL/Plugins`.
2. Copy `ModBrowser.ba2` to `Data` and add it to `sResourceArchive2List` in `Fallout76Custom.ini`.

## Build

Plugin (Linux, CMake, Ninja, xwin, Wine):

```sh
XSCAL_SDK_ARCHIVE=/path/to/xScal-SDK.zip ./build.sh
```

Add `--tests` and set `XSCAL_ROOT` to an xScal source checkout to build and run the tests.

Window (Apache Flex SDK 4.16.1, Java, Python 3):

```sh
swf/build.sh
```

## Source structure

```text
plugin.cpp            plugin entry point
ModBrowser.json       settings
ModBrowser_lang.json  UI texts per language
src/                  plugin code: Nexus Mods client, login, thumbnails, installer
swf/src/              ActionScript 3 code of the window
swf/externs/          stubs of the game classes
swf/tools/            BA2 packer and test asset generator
tests/                tests and test data
cmake/                CMake helpers
third_party/          libwebp, miniz, LZMA SDK, UnRAR
webp_config/          libwebp build config
```

## License

Third-party code keeps its own license, see `third_party/*`.
