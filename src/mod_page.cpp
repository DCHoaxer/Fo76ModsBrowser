#include "mod_page.hpp"

#include "ui_text.hpp"

#include "xscal/json.hpp"

#include <cstddef>
#include <cstdio>
#include <memory>
#include <utility>

namespace fallout76::modBrowser {
namespace {

constexpr char kQueryText[] =
    "query Mods($filter: ModsFilter, $sort: [ModsSort!], $offset: Int, $count: Int) { "
    "mods(filter: $filter, sort: $sort, offset: $offset, count: $count) { "
    "totalCount nodes { modId name summary version author endorsements downloads "
    "thumbnailUrl updatedAt createdAt fileSize category adultContent } } }";

constexpr char kDetailsQueryText[] =
    "query ModDetails($filter: ModsFilter) { "
    "mods(filter: $filter, count: 1) { "
    "nodes { modId name author version updatedAt createdAt fileSize downloads endorsements "
    "description tags { name } thumbnailLargeUrl pictureUrl } } }";

constexpr char kCategoriesQueryText[] =
    "query Categories($filter: ModsFilter) { "
    "mods(filter: $filter, facets: {categoryName: []}, count: 0) { facetsData } }";

constexpr char kGameDomainName[] = "fallout76";
// Filtering by modId needs the numeric game ID; filter values are strings.
constexpr char kGameId[] = "2590";

void appendInteger(std::string& output, std::int64_t value)
{
    char digits[24];
    const int length = std::snprintf(digits, sizeof(digits), "%lld", static_cast<long long>(value));
    output.append(digits, static_cast<std::size_t>(length));
}

// Reads an optional text field. Returns false and sets the error when the
// field exists and is not a string.
bool readText(xscal::json::Value object, const char* key, std::string_view where, std::string& value,
    std::string& error)
{
    const xscal::json::Value field = object[key];
    if (!field || field.isNull())
        return true;
    if (!field.isString()) {
        error = std::string{where} + "." + key + " is not a string";
        return false;
    }
    value.assign(field.getString());
    return true;
}

bool readInteger(xscal::json::Value object, const char* key, std::string_view where, std::int64_t& value,
    std::string& error)
{
    const xscal::json::Value field = object[key];
    if (!field || field.isNull())
        return true;
    if (!field.isInt()) {
        error = std::string{where} + "." + key + " is not an integer";
        return false;
    }
    value = field.getSint();
    return true;
}

bool readMod(xscal::json::Value node, std::size_t index, ModSummary& mod, std::string& error)
{
    const std::string where = "nodes[" + std::to_string(index) + "]";
    if (!node.isObject()) {
        error = where + " is not an object";
        return false;
    }
    const xscal::json::Value modId = node["modId"];
    if (!modId.isInt()) {
        error = where + ".modId is missing or not an integer";
        return false;
    }
    mod.modId = modId.getSint();
    const xscal::json::Value name = node["name"];
    if (!name.isString()) {
        error = where + ".name is missing or not a string";
        return false;
    }
    mod.name.assign(name.getString());
    return readText(node, "author", where, mod.author, error) &&
        readText(node, "version", where, mod.version, error) &&
        readText(node, "summary", where, mod.summary, error) &&
        readInteger(node, "endorsements", where, mod.endorsements, error) &&
        readInteger(node, "downloads", where, mod.downloads, error) &&
        readInteger(node, "fileSize", where, mod.fileSize, error) &&
        readText(node, "updatedAt", where, mod.updatedAt, error) &&
        readText(node, "createdAt", where, mod.createdAt, error) &&
        readText(node, "category", where, mod.category, error) &&
        readText(node, "thumbnailUrl", where, mod.thumbnailUrl, error);
}

// Returns the message of the first entry of a GraphQL "errors" array, or an
// empty string when the response has none.
std::string readGraphqlError(xscal::json::Value root)
{
    const xscal::json::Value errors = root["errors"];
    if (!errors || errors.isNull())
        return {};
    std::string message;
    if (errors.isArray() && errors.length() > 0) {
        const xscal::json::Value text = errors.at(0)["message"];
        if (text.isString())
            message.assign(text.getString());
    }
    if (message.empty())
        message = "unreadable errors entry";
    return "Nexus Mods: " + message;
}

// Parses a GraphQL response and returns its root object. Returns null and sets
// the error when the text is not a JSON object or has a GraphQL "errors" entry.
xscal::json::Value openResponse(std::string_view json, xscal::json::Document& doc, std::string& error)
{
    XScalJsonReadError readError{};
    doc = xscal::json::Document::parse(json, 0, &readError);
    if (!doc) {
        error = std::string{"Response is not valid JSON: "} + readError.message;
        return {};
    }
    const xscal::json::Value root = doc.root();
    if (!root.isObject()) {
        error = "Response is not a JSON object";
        return {};
    }
    error = readGraphqlError(root);
    return error.empty() ? root : xscal::json::Value{};
}

// An error page from a proxy or the CDN is not Nexus JSON; the status says more than
// "Response is not valid JSON".
void applyHttpStatus(int httpStatus, std::string& error)
{
    if (httpStatus != 200 && (error.empty() || error.starts_with("Response ")))
        error = uiText("msg_nexus_http", "Nexus Mods returned HTTP {0}", {std::to_string(httpStatus)});
}

void appendQueryObject(std::string& output, const ModQuery& query)
{
    output += "{\"sort\":";
    appendJsonString(output, sortKey(query.sort));
    output += ",\"category\":";
    appendJsonString(output, query.category);
    output += ",\"offset\":";
    appendInteger(output, query.offset);
    output += ",\"count\":";
    appendInteger(output, query.count);
    output += '}';
}

void appendKeyedString(std::string& output, const char* key, const std::string& value)
{
    output += ',';
    appendJsonString(output, key);
    output += ':';
    appendJsonString(output, value);
}

void appendKeyedInteger(std::string& output, const char* key, std::int64_t value)
{
    output += ',';
    appendJsonString(output, key);
    output += ':';
    appendInteger(output, value);
}

}

std::string_view sortKey(ModSort sort) noexcept
{
    switch (sort) {
    case ModSort::Endorsements: return "endorsements";
    case ModSort::Downloads: return "downloads";
    case ModSort::UpdatedAt: return "updatedAt";
    case ModSort::CreatedAt: return "createdAt";
    }
    return "endorsements";
}

bool parseSortKey(std::string_view key, ModSort& sort) noexcept
{
    for (const ModSort candidate : {ModSort::Endorsements, ModSort::Downloads, ModSort::UpdatedAt,
             ModSort::CreatedAt}) {
        if (key == sortKey(candidate)) {
            sort = candidate;
            return true;
        }
    }
    return false;
}

void appendJsonString(std::string& output, std::string_view text)
{
    output += '"';
    for (const char c : text) {
        switch (c) {
        case '"': output += "\\\""; break;
        case '\\': output += "\\\\"; break;
        case '\b': output += "\\b"; break;
        case '\f': output += "\\f"; break;
        case '\n': output += "\\n"; break;
        case '\r': output += "\\r"; break;
        case '\t': output += "\\t"; break;
        default:
            if (static_cast<unsigned char>(c) < 0x20) {
                char escape[8];
                std::snprintf(escape, sizeof(escape), "\\u%04x", static_cast<unsigned>(c));
                output += escape;
            } else {
                output += c;
            }
        }
    }
    output += '"';
}

std::string buildRequestBody(const ModQuery& query)
{
    std::string body = "{\"query\":";
    appendJsonString(body, kQueryText);
    body += ",\"variables\":{\"filter\":{\"gameDomainName\":[{\"value\":";
    appendJsonString(body, kGameDomainName);
    body += "}]";
    if (!query.category.empty()) {
        body += ",\"categoryName\":[{\"value\":";
        appendJsonString(body, query.category);
        body += "}]";
    }
    if (!query.includeAdult)
        body += ",\"adultContent\":[{\"value\":false}]";
    body += "},\"sort\":[{";
    appendJsonString(body, sortKey(query.sort));
    body += ":{\"direction\":\"DESC\"}}],\"offset\":";
    appendInteger(body, query.offset);
    body += ",\"count\":";
    appendInteger(body, query.count);
    body += "}}";
    return body;
}

std::string buildInstalledModsRequestBody(const std::vector<std::int64_t>& modIds, const ModQuery& query)
{
    std::string body = "{\"query\":";
    appendJsonString(body, kQueryText);
    // One sub-filter per mod, each with the game ID, because Nexus Mods needs the game ID next to
    // a modId and ANDs several values of one field (checked with anonymous queries on 2026-10-17).
    body += ",\"variables\":{\"filter\":{\"op\":\"OR\",\"filter\":[";
    for (std::size_t i = 0; i < modIds.size(); ++i) {
        if (i > 0)
            body += ',';
        body += "{\"gameId\":[{\"value\":";
        appendJsonString(body, kGameId);
        body += "}],\"modId\":[{\"value\":";
        appendJsonString(body, std::to_string(modIds[i]));
        body += "}]}";
    }
    body += "]},\"sort\":[{";
    appendJsonString(body, sortKey(query.sort));
    body += ":{\"direction\":\"DESC\"}}],\"offset\":";
    appendInteger(body, query.offset);
    body += ",\"count\":";
    appendInteger(body, query.count);
    body += "}}";
    return body;
}

ModPage parseModPage(std::string_view json)
{
    ModPage page;
    xscal::json::Document doc;
    const xscal::json::Value root = openResponse(json, doc, page.error);
    if (!root)
        return page;

    const xscal::json::Value mods = root["data"]["mods"];
    if (!mods.isObject()) {
        page.error = "Response has no data.mods object";
        return page;
    }
    const xscal::json::Value totalCount = mods["totalCount"];
    if (!totalCount.isInt()) {
        page.error = "mods.totalCount is missing or not an integer";
        return page;
    }
    page.totalCount = totalCount.getSint();
    const xscal::json::Value nodes = mods["nodes"];
    if (!nodes.isArray()) {
        page.error = "mods.nodes is missing or not an array";
        return page;
    }
    page.mods.reserve(nodes.length());
    std::size_t index = 0;
    for (xscal::json::Value node : nodes.items())
    {
        ModSummary mod;
        if (!readMod(node, index, mod, page.error)) {
            page.mods.clear();
            return page;
        }
        page.mods.push_back(std::move(mod));
        ++index;
    }
    return page;
}

ModPage readResponse(int httpStatus, std::string_view body, std::string_view networkError)
{
    if (!networkError.empty()) {
        ModPage page;
        page.error = std::string{networkError};
        return page;
    }
    ModPage page = parseModPage(body);
    applyHttpStatus(httpStatus, page.error);
    return page;
}

std::string buildCategoriesRequestBody()
{
    std::string body = "{\"query\":";
    appendJsonString(body, kCategoriesQueryText);
    body += ",\"variables\":{\"filter\":{\"gameDomainName\":[{\"value\":";
    appendJsonString(body, kGameDomainName);
    body += "}]}}}";
    return body;
}

CategoryList parseCategories(std::string_view json)
{
    CategoryList list;
    xscal::json::Document doc;
    const xscal::json::Value root = openResponse(json, doc, list.error);
    if (!root)
        return list;
    const xscal::json::Value names = root["data"]["mods"]["facetsData"]["categoryName"];
    if (!names.isObject()) {
        list.error = "mods.facetsData.categoryName is missing or not an object";
        return list;
    }
    for (auto [key, value] : names.members())
    {
        list.names.emplace_back(key);
    }
    return list;
}

CategoryList readCategoriesResponse(
    int httpStatus, std::string_view body, std::string_view networkError)
{
    CategoryList list;
    if (!networkError.empty()) {
        list.error = std::string{networkError};
        return list;
    }
    list = parseCategories(body);
    applyHttpStatus(httpStatus, list.error);
    return list;
}

std::string writeCategoriesJson(const std::vector<std::string>& names)
{
    std::string output = "[";
    for (std::size_t i = 0; i < names.size(); ++i) {
        if (i != 0)
            output += ',';
        appendJsonString(output, names[i]);
    }
    output += ']';
    return output;
}

std::string writePageJson(const ModQuery& query, const ModPage& page, std::int64_t cachedAgeSeconds)
{
    std::string output = "{\"query\":";
    appendQueryObject(output, query);
    output += ",\"totalCount\":";
    appendInteger(output, page.totalCount);
    output += ",\"mods\":[";
    bool first = true;
    for (const ModSummary& mod : page.mods) {
        if (!first)
            output += ',';
        first = false;
        output += "{\"modId\":";
        appendInteger(output, mod.modId);
        appendKeyedString(output, "name", mod.name);
        appendKeyedString(output, "author", mod.author);
        appendKeyedString(output, "version", mod.version);
        appendKeyedString(output, "summary", mod.summary);
        appendKeyedInteger(output, "endorsements", mod.endorsements);
        appendKeyedInteger(output, "downloads", mod.downloads);
        appendKeyedInteger(output, "fileSize", mod.fileSize);
        appendKeyedString(output, "updatedAt", mod.updatedAt);
        appendKeyedString(output, "createdAt", mod.createdAt);
        appendKeyedString(output, "category", mod.category);
        appendKeyedString(output, "thumbnailUrl", mod.thumbnailUrl);
        output += '}';
    }
    output += "],\"error\":";
    appendJsonString(output, page.error);
    output += ",\"cachedAgeSeconds\":";
    appendInteger(output, cachedAgeSeconds);
    output += '}';
    return output;
}

std::string buildDetailsRequestBody(std::int64_t modId)
{
    std::string body = "{\"query\":";
    appendJsonString(body, kDetailsQueryText);
    body += ",\"variables\":{\"filter\":{\"gameId\":[{\"value\":";
    appendJsonString(body, kGameId);
    body += "}],\"modId\":[{\"value\":";
    appendJsonString(body, std::to_string(modId));
    body += "}]}}}";
    return body;
}

ModDetails parseModDetails(std::int64_t modId, std::string_view json)
{
    ModDetails details;
    details.modId = modId;
    xscal::json::Document doc;
    const xscal::json::Value root = openResponse(json, doc, details.error);
    if (!root)
        return details;

    const xscal::json::Value nodes = root["data"]["mods"]["nodes"];
    if (!nodes.isArray()) {
        details.error = "Response has no data.mods.nodes array";
        return details;
    }
    const xscal::json::Value node = nodes.at(0);
    if (!node) {
        details.error = uiText("msg_no_mod", "Nexus Mods has no mod {0}", {std::to_string(modId)});
        return details;
    }
    if (!node.isObject()) {
        details.error = "mod is not an object";
        return details;
    }
    // An answer for another mod (a result that raced a newer request) is not shown under this mod.
    if (const xscal::json::Value nodeModId = node["modId"];
        nodeModId.isInt() && nodeModId.getSint() != modId) {
        details.error = "The answer is for mod " + std::to_string(nodeModId.getSint()) + ", not " +
            std::to_string(modId);
        return details;
    }

    constexpr std::string_view where = "mod";
    std::string& error = details.error;
    if (!(readText(node, "name", where, details.name, error) &&
            readText(node, "author", where, details.author, error) &&
            readText(node, "version", where, details.version, error) &&
            readText(node, "updatedAt", where, details.updatedAt, error) &&
            readText(node, "createdAt", where, details.createdAt, error) &&
            readInteger(node, "fileSize", where, details.fileSize, error) &&
            readInteger(node, "downloads", where, details.downloads, error) &&
            readInteger(node, "endorsements", where, details.endorsements, error) &&
            readText(node, "description", where, details.description, error) &&
            readText(node, "thumbnailLargeUrl", where, details.thumbnailLargeUrl, error) &&
            readText(node, "pictureUrl", where, details.pictureUrl, error)))
        return details;

    const xscal::json::Value tags = node["tags"];
    if (!tags || tags.isNull())
        return details;
    if (!tags.isArray()) {
        error = "mod.tags is not an array";
        return details;
    }
    std::size_t position = 0;
    for (xscal::json::Value tag : tags.items())
    {
        const xscal::json::Value name = tag["name"];
        if (!name.isString()) {
            error = "mod.tags[" + std::to_string(position) + "].name is missing or not a string";
            details.tags.clear();
            return details;
        }
        details.tags.emplace_back(name.getString());
        ++position;
    }
    return details;
}

ModDetails readDetailsResponse(std::int64_t modId, int httpStatus, std::string_view body,
    std::string_view networkError)
{
    if (!networkError.empty()) {
        ModDetails details;
        details.modId = modId;
        details.error = std::string{networkError};
        return details;
    }
    ModDetails details = parseModDetails(modId, body);
    applyHttpStatus(httpStatus, details.error);
    return details;
}

std::string writeDetailsJson(const ModDetails& details, const std::vector<DescriptionBlock>& blocks,
    int imageCount)
{
    std::string output = "{\"modId\":";
    appendInteger(output, details.modId);
    appendKeyedString(output, "name", details.name);
    appendKeyedString(output, "author", details.author);
    appendKeyedString(output, "version", details.version);
    appendKeyedString(output, "updatedAt", details.updatedAt);
    appendKeyedString(output, "createdAt", details.createdAt);
    appendKeyedInteger(output, "fileSize", details.fileSize);
    appendKeyedInteger(output, "downloads", details.downloads);
    appendKeyedInteger(output, "endorsements", details.endorsements);
    output += ",\"tags\":[";
    for (std::size_t i = 0; i < details.tags.size(); ++i) {
        if (i != 0)
            output += ',';
        appendJsonString(output, details.tags[i]);
    }
    output += "],\"blocks\":[";
    for (std::size_t i = 0; i < blocks.size(); ++i) {
        const DescriptionBlock& block = blocks[i];
        if (i != 0)
            output += ',';
        output += "{\"type\":";
        switch (block.type) {
        case DescriptionBlock::Type::Heading:
            output += "\"heading\",\"text\":";
            appendJsonString(output, block.text);
            break;
        case DescriptionBlock::Type::Paragraph:
            output += "\"paragraph\",\"text\":";
            appendJsonString(output, block.text);
            break;
        case DescriptionBlock::Type::List:
            output += "\"list\",\"items\":[";
            for (std::size_t item = 0; item < block.items.size(); ++item) {
                if (item != 0)
                    output += ',';
                appendJsonString(output, block.items[item]);
            }
            output += ']';
            break;
        }
        output += '}';
    }
    output += "],\"imageCount\":";
    appendInteger(output, imageCount);
    output += ",\"error\":";
    appendJsonString(output, details.error);
    output += '}';
    return output;
}

}
