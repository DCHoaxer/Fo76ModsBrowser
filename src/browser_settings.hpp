#pragma once

#include "mod_page.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace fallout76::modBrowser {

// The contents of ModBrowser.json. Every member has the default from the plan.
struct BrowserSettings final {
    bool enabled{true};
    int pageSize{15};
    ModSort defaultSort{ModSort::Endorsements};
    bool showAdult{false};
    int cacheMinutes{30};
    // Downloads the thumbnail of each mod on the page and sends it to the window.
    bool thumbnails{true};
    // Sent as the apikey header when not empty.
    std::string apiKey;
    // URL given to the Loader that loads ModBrowser.swf into the main menu,
    // relative to the game's interface folder.
    std::string swfPath{"ModBrowser.swf"};
};

struct SettingsParseResult final {
    // False when the text is not a JSON object. The settings then keep their defaults.
    bool ok{};
    std::string error;
    // One line per key that was ignored or changed.
    std::vector<std::string> warnings;
};

// The window shows 5x3 cards, so a larger page would hide mods and skip pages.
inline constexpr int kMaxPageSize = 15;
inline constexpr int kMaxCacheMinutes = 24 * 60;

// Comments, trailing commas and a UTF-8 byte order mark are allowed in the file. A key with the wrong
// type or an unknown sort name is ignored; a pageSize or cacheMinutes outside
// its range is clamped. The apiKey is trimmed; a key with control characters or non-ASCII
// bytes is dropped with a warning.
SettingsParseResult parseSettings(std::string_view json, BrowserSettings& settings);

}
