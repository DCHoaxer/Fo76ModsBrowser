#pragma once

#include <cstdint>
#include <set>
#include <string>
#include <string_view>

namespace fallout76::modBrowser {

// The Nexus Mods domain name of Fallout 76. Endorsements and tracked mods of other
// games on the same account are ignored.
inline constexpr char kFallout76Domain[] = "fallout76";

// The mods of the logged-in user that the window marks.
struct ViewerState final {
    std::set<std::int64_t> endorsed;
    std::set<std::int64_t> tracked;

    friend bool operator==(const ViewerState&, const ViewerState&) = default;
};

struct ModIdList final {
    std::set<std::int64_t> modIds;
    // Not empty when the text is not a JSON array or an entry has the wrong shape.
    std::string error;
};

// Reads the response of GET /v1/user/endorsements.json: an array of
// {"mod_id":N,"domain_name":"...","date":"...","version":"...","status":"..."}.
// Keeps the mods of domainName whose status is "Endorsed". "Abstained" and
// "Pending" entries are dropped.
[[nodiscard]] ModIdList parseEndorsements(std::string_view json, std::string_view domainName);

// Reads the response of GET /v1/user/tracked_mods.json: an array of
// {"mod_id":N,"domain_name":"..."}. Keeps the mods of domainName.
[[nodiscard]] ModIdList parseTrackedMods(std::string_view json, std::string_view domainName);

// {"endorsed":[287,300],"tracked":[287]}; the IDs are in ascending order.
[[nodiscard]] std::string writeViewerStateJson(const ViewerState& state);

}
