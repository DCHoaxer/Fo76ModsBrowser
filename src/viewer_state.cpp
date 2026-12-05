#include "viewer_state.hpp"

#include "xscal/json.hpp"

#include <memory>

namespace fallout76::modBrowser {
namespace {

bool statusCountsAsEndorsed(std::string_view status)
{
    return status == "Endorsed";
}

// requireEndorsedStatus is true for the endorsement list and false for the tracked list.
ModIdList readModIds(std::string_view json, std::string_view domainName, bool requireEndorsedStatus)
{
    ModIdList list;
    XScalJsonReadError readError{};
    const xscal::json::Document doc = xscal::json::Document::parse(json, 0, &readError);
    if (!doc) {
        list.error = std::string{"Response is not valid JSON: "} + readError.message;
        return list;
    }
    const xscal::json::Value root = doc.root();
    if (!root.isArray()) {
        list.error = "Response is not a JSON array";
        return list;
    }

    std::size_t index = 0;
    for (xscal::json::Value entry : root.items()) {
        const std::size_t entryIndex = index++;
        const xscal::json::Value modId = entry["mod_id"];
        const xscal::json::Value domain = entry["domain_name"];
        if (!entry.isObject() || !modId.isInt() || !domain.isString()) {
            list.error = "Entry " + std::to_string(entryIndex) + " has no mod_id or domain_name";
            list.modIds.clear();
            return list;
        }
        if (domain.getString() != domainName)
            continue;
        if (requireEndorsedStatus) {
            const xscal::json::Value status = entry["status"];
            if (!status.isString() || !statusCountsAsEndorsed(status.getString()))
                continue;
        }
        list.modIds.insert(modId.getSint());
    }
    return list;
}

void appendIdArray(std::string& output, const std::set<std::int64_t>& ids)
{
    output += '[';
    bool first = true;
    for (const std::int64_t id : ids) {
        if (!first)
            output += ',';
        first = false;
        output += std::to_string(id);
    }
    output += ']';
}

}

ModIdList parseEndorsements(std::string_view json, std::string_view domainName)
{
    return readModIds(json, domainName, true);
}

ModIdList parseTrackedMods(std::string_view json, std::string_view domainName)
{
    return readModIds(json, domainName, false);
}

std::string writeViewerStateJson(const ViewerState& state)
{
    std::string output = "{\"endorsed\":";
    appendIdArray(output, state.endorsed);
    output += ",\"tracked\":";
    appendIdArray(output, state.tracked);
    output += '}';
    return output;
}

}
