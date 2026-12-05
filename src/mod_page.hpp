#pragma once

#include "description_blocks.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace fallout76::modBrowser {

enum class ModSort {
    Endorsements,
    Downloads,
    UpdatedAt,
    CreatedAt,
};

// The key used by the SWF and by ModBrowser.json: "endorsements", "downloads",
// "updatedAt" or "createdAt". The same text is the field name in the GraphQL sort.
[[nodiscard]] std::string_view sortKey(ModSort sort) noexcept;
[[nodiscard]] bool parseSortKey(std::string_view key, ModSort& sort) noexcept;

struct ModQuery final {
    ModSort sort{ModSort::Endorsements};
    // Nexus category name. Empty selects all categories.
    std::string category;
    int offset{0};
    int count{20};
    bool includeAdult{false};
    // The page of the installed mods (requestInstalledPage); never cached under the query's key.
    bool installedOnly{false};
};

struct ModSummary final {
    std::int64_t modId{};
    std::string name;
    std::string author;
    std::string version;
    std::string summary;
    std::int64_t endorsements{};
    std::int64_t downloads{};
    // Size of the main file in kilobytes; 0 when Nexus Mods sends none.
    std::int64_t fileSize{};
    // ISO 8601 UTC text from Nexus Mods, for example "2026-03-17T20:04:30Z".
    std::string updatedAt;
    std::string createdAt;
    std::string category;
    std::string thumbnailUrl;
};

struct ModPage final {
    std::int64_t totalCount{};
    std::vector<ModSummary> mods;
    // Empty when the page was read without a problem.
    std::string error;
};

// Appends text as a JSON string literal, including the quotes. Quotes,
// backslashes and control characters are escaped; UTF-8 bytes are copied.
void appendJsonString(std::string& output, std::string_view text);

// The JSON body of the POST to /v2/graphql. The category and the other values
// go in as GraphQL variables, so the query text is the same for every request.
[[nodiscard]] std::string buildRequestBody(const ModQuery& query);

// The JSON body of the request for the installed mods: the same query text and page fields as
// buildRequestBody(), filtered by gameId 2590 and modId. Each mod ID gets its own sub-filter
// combined with op OR, because several values of one field are combined with AND. Adult content is
// not filtered, and the category of the query is ignored. Sort, offset and count are used.
[[nodiscard]] std::string buildInstalledModsRequestBody(
    const std::vector<std::int64_t>& modIds, const ModQuery& query);

// Reads a GraphQL response body. The error text is set for a body that is not
// JSON, for a GraphQL "errors" array, and for a missing or wrongly typed
// totalCount, nodes, modId or name. A node field that is absent or null reads as
// empty text or 0; a field with another JSON type is an error.
[[nodiscard]] ModPage parseModPage(std::string_view json);

// Reads the result of one HTTP exchange. A network error or an HTTP status
// other than 200 becomes the error text unless the body holds a GraphQL error
// message, which is more specific.
[[nodiscard]] ModPage readResponse(
    int httpStatus, std::string_view body, std::string_view networkError);

// The JSON body of the request for the category names of the game. Nexus Mods
// has no category list for Fallout 76 mods; the names come from the facet
// counts of an ordinary mods query.
[[nodiscard]] std::string buildCategoriesRequestBody();

struct CategoryList final {
    // In the order of the response, which is most mods first.
    std::vector<std::string> names;
    std::string error;
};

// Reads data.mods.facetsData.categoryName, an object of name to mod count.
// Errors are reported as in parseModPage().
[[nodiscard]] CategoryList parseCategories(std::string_view json);

// Same as readResponse() for the category request.
[[nodiscard]] CategoryList readCategoriesResponse(
    int httpStatus, std::string_view body, std::string_view networkError);

// A JSON array of the names, for ModBrowser.swf setCategories().
[[nodiscard]] std::string writeCategoriesJson(const std::vector<std::string>& names);

// The page JSON that ModBrowser.swf decodes:
// {"query":{sort,category,offset,count},"totalCount":N,"mods":[...],
//  "error":"","cachedAgeSeconds":-1}. cachedAgeSeconds is -1 for a page that
// came from the network just now. A mod holds modId, name, author, version,
// summary, endorsements, downloads, fileSize, updatedAt, createdAt, category and
// thumbnailUrl.
[[nodiscard]] std::string writePageJson(
    const ModQuery& query, const ModPage& page, std::int64_t cachedAgeSeconds);

// One mod with the fields of the details view.
struct ModDetails final {
    std::int64_t modId{};
    std::string name;
    std::string author;
    std::string version;
    std::string updatedAt;
    std::string createdAt;
    std::int64_t fileSize{};
    std::int64_t downloads{};
    std::int64_t endorsements{};
    std::vector<std::string> tags;
    // The BBCode text of the mod page, as sent by Nexus Mods.
    std::string description;
    // The large thumbnail (960 pixels wide on Nexus Mods) and the full-size
    // picture. Either can be empty.
    std::string thumbnailLargeUrl;
    std::string pictureUrl;
    // Empty when the response was read without a problem.
    std::string error;
};

// The JSON body of the POST that asks for one mod. The mod ID goes in as a
// GraphQL variable; the Fallout 76 game ID is part of the filter because
// Nexus Mods requires a game ID when filtering by mod ID.
[[nodiscard]] std::string buildDetailsRequestBody(std::int64_t modId);

// Reads the response to buildDetailsRequestBody(). modId is stored in the
// result also when the response is an error. The error text is set for a body
// that is not JSON, for a GraphQL "errors" array, for a response without that
// mod and for a field of the wrong type; a field that is absent or null reads
// as empty text or 0.
[[nodiscard]] ModDetails parseModDetails(std::int64_t modId, std::string_view json);

// Same as readResponse() for the details request.
[[nodiscard]] ModDetails readDetailsResponse(std::int64_t modId, int httpStatus,
    std::string_view body, std::string_view networkError);

// The JSON for ModBrowser.swf setDetails():
// {"modId":N,"name":"","author":"","version":"","updatedAt":"","createdAt":"",
//  "fileSize":N,"downloads":N,"endorsements":N,"tags":[...],"blocks":[...],
//  "imageCount":N,"error":""}. A block is {"type":"heading","text":""},
// {"type":"paragraph","text":""} or {"type":"list","items":[...]}. For a failed
// request pass the details with the error text and no blocks.
[[nodiscard]] std::string writeDetailsJson(const ModDetails& details,
    const std::vector<DescriptionBlock>& blocks, int imageCount);

}
