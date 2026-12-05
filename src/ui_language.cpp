#include "ui_language.hpp"

#include "file_io.hpp"
#include "mod_page.hpp"

#include "xscal/json.hpp"

#include <Windows.h>
#include <KnownFolders.h>
#include <ShlObj.h>

#include <memory>
#include <vector>

namespace fallout76::modBrowser {
namespace {

struct GameLanguage final {
    std::string_view gameValue;
    const char* code;
};

constexpr GameLanguage kGameLanguages[]{
    {"en", "en"}, {"pl", "pl"}, {"de", "de"}, {"fr", "fr"}, {"it", "it"},
    {"es", "es"}, {"ru", "ru"}, {"zhhans", "zh"}, {"zhhant", "zh2"},
};

// The string of key in the given language, or null.
xscal::json::Value findText(xscal::json::Value root, std::string_view key, const std::string& code)
{
    const xscal::json::Value entry = root[key];
    const xscal::json::Value text = entry.isObject() ? entry[code] : xscal::json::Value{};
    return text.isString() ? text : xscal::json::Value{};
}

std::wstring gameDirectory()
{
    wchar_t path[MAX_PATH];
    const DWORD length = GetModuleFileNameW(nullptr, path, MAX_PATH);
    if (length == 0 || length >= MAX_PATH)
        return {};
    std::wstring result{path, length};
    result.resize(result.find_last_of(L'\\') + 1);
    return result;
}

}

const char* languageCodeForGame(std::string_view gameValue) noexcept
{
    for (const GameLanguage& language : kGameLanguages) {
        if (language.gameValue == gameValue)
            return language.code;
    }
    return "en";
}

std::string readGameLanguage()
{
    std::vector<std::wstring> files;
    PWSTR documents = nullptr;
    if (SHGetKnownFolderPath(FOLDERID_Documents, 0, nullptr, &documents) == S_OK) {
        const std::wstring folder = std::wstring{documents} + L"\\My Games\\Fallout 76\\";
        files.push_back(folder + L"Fallout76Custom.ini");
        files.push_back(folder + L"Fallout76.ini");
    }
    CoTaskMemFree(documents);
    if (const std::wstring directory = gameDirectory(); !directory.empty())
        files.push_back(directory + L"Fallout76.ini");

    for (const std::wstring& file : files) {
        wchar_t value[64];
        GetPrivateProfileStringW(L"General", L"sLanguage", L"", value, 64, file.c_str());
        if (value[0] == L'\0')
            continue;
        std::string result;
        for (const wchar_t* c = value; *c != L'\0'; ++c)
            result += *c >= L'A' && *c <= L'Z' ? static_cast<char>(*c - L'A' + 'a')
                : *c < 128                     ? static_cast<char>(*c)
                                               : '?';
        return result;
    }
    return {};
}

LanguageText pickLanguageText(
    std::string_view json, std::string_view key, std::string_view gameLanguage, std::string_view fallback)
{
    LanguageText result;
    result.text = std::string{fallback};
    const xscal::json::Document doc = xscal::json::Document::parse(json, XSCAL_JSON_READ_ALLOW_BOM);
    const xscal::json::Value root = doc.root();
    if (!root.isObject()) {
        result.error = "not a JSON object";
        return result;
    }
    std::string code;
    if (const xscal::json::Value setting = root["language"]; setting.isString())
        code.assign(setting.getString());
    if (code.empty() || code == "auto" || !findText(root, key, code))
        code = languageCodeForGame(gameLanguage);
    for (const std::string& candidate : {code, std::string{"en"}}) {
        if (const xscal::json::Value text = findText(root, key, candidate); text && text.length() > 0) {
            result.text.assign(text.getString());
            result.code = candidate;
            return result;
        }
    }
    return result;
}

LanguageTexts pickLanguageTexts(std::string_view json, std::string_view gameLanguage)
{
    LanguageTexts result;
    const xscal::json::Document doc = xscal::json::Document::parse(json, XSCAL_JSON_READ_ALLOW_BOM);
    const xscal::json::Value root = doc.root();
    if (!root.isObject()) {
        result.error = "not a JSON object";
        return result;
    }
    std::string code;
    if (const xscal::json::Value setting = root["language"]; setting.isString())
        code.assign(setting.getString());
    if (code.empty() || code == "auto" || !findText(root, "menu_entry", code))
        code = languageCodeForGame(gameLanguage);
    result.code = code;

    for (auto [name, value] : root.members()) {
        if (name == "language" || !value.isObject())
            continue;
        for (const std::string& candidate : {code, std::string{"en"}}) {
            const xscal::json::Value text = value[candidate];
            if (text.isString() && text.length() > 0) {
                result.texts[std::string{name}].assign(text.getString());
                break;
            }
        }
    }
    return result;
}

std::string writeTextsJson(const UiTextMap& texts)
{
    std::string json = "{";
    for (const auto& [key, text] : texts) {
        if (json.size() > 1)
            json += ',';
        appendJsonString(json, key);
        json += ':';
        appendJsonString(json, text);
    }
    json += '}';
    return json;
}

std::string toUpperText(std::string_view utf8)
{
    std::wstring wide = toWide(utf8);
    if (wide.empty())
        return std::string{utf8};
    CharUpperBuffW(wide.data(), static_cast<DWORD>(wide.size()));
    return toUtf8(wide);
}

}
