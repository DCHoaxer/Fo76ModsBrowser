#pragma once

#include <initializer_list>
#include <map>
#include <string>
#include <string_view>

namespace fallout76::modBrowser {

using UiTextMap = std::map<std::string, std::string, std::less<>>;

// Replaces the texts that uiText() returns. The plugin calls it once in load(), before any worker
// thread starts; the table is only read afterwards. Without a call (the tests) uiText() returns the
// English text given at the call site.
void setUiTexts(UiTextMap texts);

// The text of key in the language the plugin loaded from ModBrowser_lang.json, or english when the
// key is not there. "{0}", "{1}", ... are replaced with args in order.
[[nodiscard]] std::string uiText(
    std::string_view key, std::string_view english, std::initializer_list<std::string_view> args = {});

}
