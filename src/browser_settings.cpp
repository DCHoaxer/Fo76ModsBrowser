#include "browser_settings.hpp"

#include "xscal/json.hpp"

#include <algorithm>
#include <memory>

namespace fallout76::modBrowser {
namespace {

void readBool(xscal::json::Value root, const char* key, bool& value, std::vector<std::string>& warnings)
{
    const xscal::json::Value field = root[key];
    if (!field)
        return;
    if (!field.isBool()) {
        warnings.push_back(std::string{key} + " is not true or false; ignored");
        return;
    }
    value = field.getBool();
}

void readClampedInt(xscal::json::Value root, const char* key, int minimum, int maximum, int& value,
    std::vector<std::string>& warnings)
{
    const xscal::json::Value field = root[key];
    if (!field)
        return;
    if (!field.isInt()) {
        warnings.push_back(std::string{key} + " is not an integer; ignored");
        return;
    }
    const std::int64_t requested = field.getSint();
    const std::int64_t clamped = std::clamp<std::int64_t>(requested, minimum, maximum);
    if (clamped != requested)
        warnings.push_back(std::string{key} + " is outside " + std::to_string(minimum) + ".." +
            std::to_string(maximum) + "; using " + std::to_string(clamped));
    value = static_cast<int>(clamped);
}

// The key is sent as an HTTP header value, so only printable ASCII is accepted. Leading and
// trailing whitespace is a common copy and paste leftover and is removed.
bool trimApiKey(std::string_view text, std::string& key)
{
    constexpr std::string_view kWhitespace = " \t\n\r\v\f";
    const std::size_t first = text.find_first_not_of(kWhitespace);
    if (first == std::string_view::npos) {
        key.clear();
        return true;
    }
    const std::size_t last = text.find_last_not_of(kWhitespace);
    text = text.substr(first, last - first + 1);
    for (const char c : text) {
        const unsigned char byte = static_cast<unsigned char>(c);
        if (byte < 0x20 || byte > 0x7E)
            return false;
    }
    key.assign(text);
    return true;
}

}

SettingsParseResult parseSettings(std::string_view json, BrowserSettings& settings)
{
    SettingsParseResult result;
    XScalJsonReadError readError{};
    const xscal::json::Document doc = xscal::json::Document::parse(json,
        XSCAL_JSON_READ_ALLOW_COMMENTS | XSCAL_JSON_READ_ALLOW_TRAILING_COMMAS | XSCAL_JSON_READ_ALLOW_BOM,
        &readError);
    if (!doc) {
        result.error = std::string{"not valid JSON: "} + readError.message;
        return result;
    }
    const xscal::json::Value root = doc.root();
    if (!root.isObject()) {
        result.error = "the top level is not an object";
        return result;
    }
    result.ok = true;

    readBool(root, "enabled", settings.enabled, result.warnings);
    readBool(root, "showAdult", settings.showAdult, result.warnings);
    readBool(root, "thumbnails", settings.thumbnails, result.warnings);
    readClampedInt(root, "pageSize", 1, kMaxPageSize, settings.pageSize, result.warnings);
    readClampedInt(root, "cacheMinutes", 0, kMaxCacheMinutes, settings.cacheMinutes, result.warnings);

    if (const xscal::json::Value sort = root["defaultSort"]) {
        ModSort parsed{};
        if (sort.isString() && parseSortKey(sort.getString(), parsed))
            settings.defaultSort = parsed;
        else
            result.warnings.push_back(
                "defaultSort is not endorsements, downloads, updatedAt or createdAt; ignored");
    }
    if (const xscal::json::Value apiKey = root["apiKey"]) {
        if (apiKey.isString()) {
            if (!trimApiKey(apiKey.getString(), settings.apiKey)) {
                settings.apiKey.clear();
                result.warnings.push_back("apiKey contains control characters or non-ASCII characters; ignored");
            }
        } else if (!apiKey.isNull())
            result.warnings.push_back("apiKey is not a string; ignored");
    }
    if (const xscal::json::Value swfPath = root["swfPath"]) {
        if (swfPath.isString() && swfPath.length() > 0)
            settings.swfPath.assign(swfPath.getString());
        else
            result.warnings.push_back("swfPath is not a non-empty string; ignored");
    }
    return result;
}

}
