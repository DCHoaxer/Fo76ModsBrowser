#pragma once

#include "ui_text.hpp"

#include <string>
#include <string_view>

namespace fallout76::modBrowser {

// Texts of ModBrowser_lang.json, picked the way BrowserHistory picks its texts:
// {"language":"auto","menu_entry":{"en":"Browse mods","pl":"Przeglądaj mody",...}}.
// "language" is "auto" (the game's sLanguage) or a code the file has.

// The column of the language file for a game sLanguage value: en, pl, de, fr, it, es, ru,
// zhhans -> zh, zhhant -> zh2. Other values (ja, ko, ptbr, ...) give "en".
[[nodiscard]] const char* languageCodeForGame(std::string_view gameValue) noexcept;

// sLanguage from [General] of the first of these files that has it: Fallout76Custom.ini and
// Fallout76.ini in Documents\My Games\Fallout 76, then Fallout76.ini next to the game executable.
// Lower case; empty when none has it.
[[nodiscard]] std::string readGameLanguage();

struct LanguageText final {
    std::string text;
    // The language whose text was used: the chosen code, "en", or empty for the fallback.
    std::string code;
    // Not empty when the file text is not a JSON object.
    std::string error;
};

// The text of key in the chosen language, then in English, then fallback.
[[nodiscard]] LanguageText pickLanguageText(
    std::string_view json, std::string_view key, std::string_view gameLanguage, std::string_view fallback);

struct LanguageTexts final {
    // Every key of the file except "language": the text in the chosen language, or in English when
    // the chosen language has none (or an empty one).
    UiTextMap texts;
    // The chosen language code.
    std::string code;
    // Not empty when the file text is not a JSON object.
    std::string error;
};

// All texts of the file for the chosen language ("language" setting, else the game language).
[[nodiscard]] LanguageTexts pickLanguageTexts(std::string_view json, std::string_view gameLanguage);

// {"key":"text",...} for ModBrowser.swf setTexts().
[[nodiscard]] std::string writeTextsJson(const UiTextMap& texts);

// Upper case by the system's Unicode case mapping; the text unchanged when it is not UTF-8. The
// game's main menu entries are upper case.
[[nodiscard]] std::string toUpperText(std::string_view utf8);

}
