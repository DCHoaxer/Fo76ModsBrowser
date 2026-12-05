#include "account_client.hpp"
#include "account_worker.hpp"
#include "browser_settings.hpp"
#include "description_blocks.hpp"
#include "detail_image_loader.hpp"
#include "download_link.hpp"
#include "file_io.hpp"
#include "gamepad_buttons.hpp"
#include "image_decoder.hpp"
#include "image_swf.hpp"
#include "ini_edit.hpp"
#include "install_record.hpp"
#include "install_worker.hpp"
#include "mod_archive.hpp"
#include "mod_cache.hpp"
#include "mod_files.hpp"
#include "mod_installer.hpp"
#include "mod_page.hpp"
#include "nexus_client.hpp"
#include "thumbnail_data.hpp"
#include "thumbnail_loader.hpp"
#include "thumbnail_store.hpp"
#include "ui_language.hpp"
#include "viewer_state.hpp"

#include "miniz.h"
#include "xscal/json.hpp"
#include "api/json_interface.hpp"
#include "src/webp/decode.h"

#include <Windows.h>
#include <objbase.h>

#include <algorithm>
#include <cstdio>
#include <iterator>
#include <map>
#include <optional>
#include <set>
#include <vector>
#include <memory>
#include <string>
#include <string_view>

#include "test_support.hpp"

namespace mb = fallout76::modBrowser;
using namespace testSupport;

namespace {

xscal::json::Document readJson(const std::string& text)
{
    return xscal::json::Document::parse(text);
}

std::string stringAt(xscal::json::Value object, const char* key)
{
    const xscal::json::Value value = object[key];
    return value.isString() ? std::string{value.getString()} : std::string{"<not a string>"};
}

std::int64_t integerAt(xscal::json::Value object, const char* key)
{
    const xscal::json::Value value = object[key];
    return value.isInt() ? value.getSint() : -999999;
}



// Wraps node objects in the GraphQL envelope.
std::string responseWithNodes(std::string_view nodes, std::string_view totalCount = "5")
{
    return "{\"data\":{\"mods\":{\"totalCount\":" + std::string{totalCount} + ",\"nodes\":[" +
        std::string{nodes} + "]}}}";
}

void testParseRealResponse()
{
    const std::string json = readTestFile(L"data\\mods_page_3.json");
    CHECK(!json.empty());
    const mb::ModPage page = mb::parseModPage(json);
    CHECK(page.error.empty());
    CHECK(page.totalCount == 3087);
    CHECK(page.mods.size() == 3);
    if (page.mods.size() != 3)
        return;
    const mb::ModSummary& first = page.mods[0];
    CHECK(first.modId == 287);
    CHECK(first.name == "SFE");
    CHECK(first.author == "Keretus");
    CHECK(first.version == "0.0.116");
    CHECK(first.summary.starts_with("A component required for functionality"));
    CHECK(first.endorsements == 9949);
    CHECK(first.downloads == 651247);
    CHECK(first.updatedAt == "2026-03-17T20:04:30Z");
    CHECK(first.category == "ENB and ReShade");
    CHECK(first.thumbnailUrl.starts_with("https://staticdelivery.nexusmods.com/mods/2590/"));
    CHECK(page.mods[1].modId == 546);
    CHECK(page.mods[1].name == "Fallout 76 Quick Configuration - INI-Editor and Mod Manager");
    CHECK(page.mods[2].version == "2.22");
    CHECK(page.mods[2].category == "User Interface");
}

void testMissingOptionalFields()
{
    const mb::ModPage page = mb::parseModPage(responseWithNodes(R"({"modId":7,"name":"Only name"})"));
    CHECK(page.error.empty());
    CHECK(page.mods.size() == 1);
    CHECK(page.mods[0].modId == 7);
    CHECK(page.mods[0].author.empty());
    CHECK(page.mods[0].version.empty());
    CHECK(page.mods[0].summary.empty());
    CHECK(page.mods[0].endorsements == 0);
    CHECK(page.mods[0].downloads == 0);
    CHECK(page.mods[0].updatedAt.empty());
    CHECK(page.mods[0].thumbnailUrl.empty());
}

void testNullOptionalFields()
{
    const mb::ModPage page = mb::parseModPage(responseWithNodes(
        R"({"modId":7,"name":"N","author":null,"version":null,"summary":null,"endorsements":null,)"
        R"("downloads":null,"thumbnailUrl":null,"updatedAt":null,"category":null})"));
    CHECK(page.error.empty());
    CHECK(page.mods.size() == 1);
    CHECK(page.mods[0].author.empty());
    CHECK(page.mods[0].downloads == 0);
}

void testEmptyPage()
{
    const mb::ModPage page = mb::parseModPage(responseWithNodes("", "0"));
    CHECK(page.error.empty());
    CHECK(page.totalCount == 0);
    CHECK(page.mods.empty());
}

void testMissingRequiredFields()
{
    mb::ModPage page = mb::parseModPage(responseWithNodes(R"({"name":"No id"})"));
    CHECK(page.error == "nodes[0].modId is missing or not an integer");
    CHECK(page.mods.empty());

    page = mb::parseModPage(responseWithNodes(R"({"modId":1,"name":"A"},{"modId":2})"));
    CHECK(page.error == "nodes[1].name is missing or not a string");
    CHECK(page.mods.empty());

    page = mb::parseModPage(R"({"data":{"mods":{"nodes":[]}}})");
    CHECK(page.error == "mods.totalCount is missing or not an integer");

    page = mb::parseModPage(R"({"data":{"mods":{"totalCount":3}}})");
    CHECK(page.error == "mods.nodes is missing or not an array");

    page = mb::parseModPage(R"({"data":{"mods":null}})");
    CHECK(page.error == "Response has no data.mods object");

    page = mb::parseModPage(R"({})");
    CHECK(page.error == "Response has no data.mods object");
}

void testWrongTypes()
{
    mb::ModPage page = mb::parseModPage(responseWithNodes(R"({"modId":"7","name":"A"})"));
    CHECK(page.error == "nodes[0].modId is missing or not an integer");

    page = mb::parseModPage(responseWithNodes(R"({"modId":7,"name":12})"));
    CHECK(page.error == "nodes[0].name is missing or not a string");

    page = mb::parseModPage(responseWithNodes(R"({"modId":7,"name":"A","endorsements":"9"})"));
    CHECK(page.error == "nodes[0].endorsements is not an integer");

    page = mb::parseModPage(responseWithNodes(R"({"modId":7,"name":"A","downloads":1.5})"));
    CHECK(page.error == "nodes[0].downloads is not an integer");

    page = mb::parseModPage(responseWithNodes(R"({"modId":7,"name":"A","author":["x"]})"));
    CHECK(page.error == "nodes[0].author is not a string");

    page = mb::parseModPage(responseWithNodes("5"));
    CHECK(page.error == "nodes[0] is not an object");

    page = mb::parseModPage(R"({"data":{"mods":{"totalCount":"3","nodes":[]}}})");
    CHECK(page.error == "mods.totalCount is missing or not an integer");

    page = mb::parseModPage(R"({"data":{"mods":{"totalCount":3,"nodes":{}}}})");
    CHECK(page.error == "mods.nodes is missing or not an array");

    page = mb::parseModPage("[1,2]");
    CHECK(page.error == "Response is not a JSON object");

    page = mb::parseModPage("<html>502 Bad Gateway</html>");
    CHECK(page.error.starts_with("Response is not valid JSON"));

    page = mb::parseModPage("");
    CHECK(page.error.starts_with("Response is not valid JSON"));
}

void testGraphqlErrors()
{
    mb::ModPage page = mb::parseModPage(
        R"({"errors":[{"message":"Rate limit exceeded","extensions":{"code":"RATE_LIMITED"}}],"data":null})");
    CHECK(page.error == "Nexus Mods: Rate limit exceeded");
    CHECK(page.mods.empty());

    // An errors array wins over data that is also present.
    page = mb::parseModPage(
        R"({"errors":[{"message":"Partial"}],"data":{"mods":{"totalCount":1,"nodes":[{"modId":1,"name":"A"}]}}})");
    CHECK(page.error == "Nexus Mods: Partial");

    page = mb::parseModPage(R"({"errors":[{"code":5}]})");
    CHECK(page.error == "Nexus Mods: unreadable errors entry");

    page = mb::parseModPage(R"({"errors":"nope"})");
    CHECK(page.error == "Nexus Mods: unreadable errors entry");

    page = mb::parseModPage(R"({"errors":null,"data":{"mods":{"totalCount":0,"nodes":[]}}})");
    CHECK(page.error.empty());
}

void testReadResponse()
{
    const std::string good = responseWithNodes(R"({"modId":1,"name":"A"})");
    mb::ModPage page = mb::readResponse(200, good, "");
    CHECK(page.error.empty());
    CHECK(page.mods.size() == 1);

    page = mb::readResponse(0, "", "WinHttpSendRequest failed with error 12007");
    CHECK(page.error == "WinHttpSendRequest failed with error 12007");

    page = mb::readResponse(401, "Unauthorized", "");
    CHECK(page.error == "Nexus Mods returned HTTP 401");

    page = mb::readResponse(502, "<html>Bad Gateway</html>", "");
    CHECK(page.error == "Nexus Mods returned HTTP 502");

    // A GraphQL message is more specific than the status.
    page = mb::readResponse(429, R"({"errors":[{"message":"Too many requests"}]})", "");
    CHECK(page.error == "Nexus Mods: Too many requests");
}

void testSortKeys()
{
    mb::ModSort sort{};
    CHECK(mb::parseSortKey("endorsements", sort) && sort == mb::ModSort::Endorsements);
    CHECK(mb::parseSortKey("downloads", sort) && sort == mb::ModSort::Downloads);
    CHECK(mb::parseSortKey("updatedAt", sort) && sort == mb::ModSort::UpdatedAt);
    CHECK(mb::parseSortKey("createdAt", sort) && sort == mb::ModSort::CreatedAt);
    CHECK(!mb::parseSortKey("Downloads", sort));
    CHECK(!mb::parseSortKey("", sort));
    CHECK(mb::sortKey(mb::ModSort::UpdatedAt) == "updatedAt");
}

void testAppendJsonString()
{
    std::string out;
    mb::appendJsonString(out, "a\"b\\c\n\r\t\b\f\x01\x1f/ \xc3\xa9\xe2\x82\xac");
    CHECK(out == "\"a\\\"b\\\\c\\n\\r\\t\\b\\f\\u0001\\u001f/ \xc3\xa9\xe2\x82\xac\"");
    out.clear();
    mb::appendJsonString(out, "");
    CHECK(out == "\"\"");
}

void testRequestBody()
{
    mb::ModQuery query;
    query.sort = mb::ModSort::Downloads;
    query.category = "Body, Face, and Hair";
    query.offset = 40;
    query.count = 20;
    query.includeAdult = false;
    std::string body = mb::buildRequestBody(query);
    xscal::json::Document doc = readJson(body);
    CHECK(static_cast<bool>(doc));
    if (!doc)
        return;
    xscal::json::Value root = doc.root();
    CHECK(stringAt(root, "query").starts_with("query Mods("));
    xscal::json::Value variables = root["variables"];
    xscal::json::Value filter = variables["filter"];
    CHECK(stringAt(filter["gameDomainName"].at(0), "value") ==
        "fallout76");
    CHECK(stringAt(filter["categoryName"].at(0), "value") ==
        "Body, Face, and Hair");
    xscal::json::Value adult = filter["adultContent"].at(0)["value"];
    CHECK(adult.isBool() && !adult.getBool());
    xscal::json::Value sort = variables["sort"].at(0);
    CHECK(stringAt(sort["downloads"], "direction") == "DESC");
    CHECK(integerAt(variables, "offset") == 40);
    CHECK(integerAt(variables, "count") == 20);

    // No category and adult content allowed: both filters are left out.
    query.category.clear();
    query.includeAdult = true;
    query.sort = mb::ModSort::CreatedAt;
    body = mb::buildRequestBody(query);
    doc = readJson(body);
    CHECK(static_cast<bool>(doc));
    if (!doc)
        return;
    filter = doc.root()["variables"]["filter"]["gameDomainName"];
    CHECK(static_cast<bool>(filter));
    CHECK(body.find("categoryName") == std::string::npos);
    CHECK(body.find("adultContent\":[{\"value\":false") == std::string::npos);
    CHECK(body.find("\"createdAt\":{\"direction\":\"DESC\"}") != std::string::npos);
}

void testRequestBodyEscaping()
{
    mb::ModQuery query;
    query.category = "Say \"hi\"\\\n\tend\x01";
    const std::string body = mb::buildRequestBody(query);
    // Raw control characters would make the body invalid JSON.
    CHECK(body.find('\n') == std::string::npos);
    CHECK(body.find('\t') == std::string::npos);
    CHECK(body.find('\x01') == std::string::npos);
    const xscal::json::Document doc = readJson(body);
    CHECK(static_cast<bool>(doc));
    if (!doc)
        return;
    xscal::json::Value filter = doc.root()["variables"]["filter"];
    CHECK(stringAt(filter["categoryName"].at(0), "value") ==
        query.category);
}

void testPageJsonRoundTrip()
{
    mb::ModQuery query;
    query.sort = mb::ModSort::UpdatedAt;
    query.category = "User Interface";
    query.offset = 20;
    query.count = 20;

    mb::ModPage page;
    page.totalCount = 308;
    mb::ModSummary mod;
    mod.modId = 287;
    mod.name = "Name with \"quotes\" and \\ and <b>tags</b>";
    mod.author = "Keretus";
    mod.version = "0.0.116";
    mod.summary = "Line one\nLine two\ttabbed \xc3\xa9\xe2\x82\xac";
    mod.endorsements = 9949;
    mod.downloads = 651246;
    mod.fileSize = 1417;
    mod.updatedAt = "2026-03-17T20:04:30Z";
    mod.createdAt = "2019-04-14T11:21:18Z";
    mod.category = "User Interface";
    mod.thumbnailUrl = "https://staticdelivery.nexusmods.com/a.png";
    page.mods.push_back(mod);
    mod.modId = 2;
    mod.name = "Second";
    page.mods.push_back(mod);

    const std::string json = mb::writePageJson(query, page, 120);
    const xscal::json::Document doc = readJson(json);
    CHECK(static_cast<bool>(doc));
    if (!doc)
        return;
    xscal::json::Value root = doc.root();
    xscal::json::Value queryObject = root["query"];
    CHECK(stringAt(queryObject, "sort") == "updatedAt");
    CHECK(stringAt(queryObject, "category") == "User Interface");
    CHECK(integerAt(queryObject, "offset") == 20);
    CHECK(integerAt(queryObject, "count") == 20);
    CHECK(integerAt(root, "totalCount") == 308);
    CHECK(stringAt(root, "error").empty());
    CHECK(integerAt(root, "cachedAgeSeconds") == 120);
    xscal::json::Value mods = root["mods"];
    CHECK(mods.length() == 2);
    xscal::json::Value first = mods.at(0);
    CHECK(integerAt(first, "modId") == 287);
    CHECK(stringAt(first, "name") == page.mods[0].name);
    CHECK(stringAt(first, "author") == "Keretus");
    CHECK(stringAt(first, "version") == "0.0.116");
    CHECK(stringAt(first, "summary") == page.mods[0].summary);
    CHECK(integerAt(first, "endorsements") == 9949);
    CHECK(integerAt(first, "downloads") == 651246);
    CHECK(integerAt(first, "fileSize") == 1417);
    CHECK(stringAt(first, "updatedAt") == "2026-03-17T20:04:30Z");
    CHECK(stringAt(first, "createdAt") == "2019-04-14T11:21:18Z");
    CHECK(stringAt(first, "category") == "User Interface");
    CHECK(stringAt(first, "thumbnailUrl") == page.mods[0].thumbnailUrl);
    CHECK(integerAt(mods.at(1), "modId") == 2);
}

void testPageJsonExactText()
{
    // The key order and spelling are the contract with ModBrowser.swf.
    mb::ModQuery query;
    query.sort = mb::ModSort::Endorsements;
    mb::ModPage page;
    page.totalCount = 3280;
    mb::ModSummary mod;
    mod.modId = 287;
    mod.name = "SFE";
    mod.author = "Keretus";
    mod.version = "0.0.116";
    mod.summary = "S";
    mod.endorsements = 9949;
    mod.downloads = 651246;
    mod.fileSize = 1417;
    mod.updatedAt = "2026-03-17T20:04:30Z";
    mod.createdAt = "2019-04-14T11:21:18Z";
    mod.category = "User Interface";
    mod.thumbnailUrl = "U";
    page.mods.push_back(mod);
    CHECK(mb::writePageJson(query, page, -1) ==
        R"({"query":{"sort":"endorsements","category":"","offset":0,"count":20},"totalCount":3280,)"
        R"("mods":[{"modId":287,"name":"SFE","author":"Keretus","version":"0.0.116","summary":"S",)"
        R"("endorsements":9949,"downloads":651246,"fileSize":1417,"updatedAt":"2026-03-17T20:04:30Z",)"
        R"("createdAt":"2019-04-14T11:21:18Z","category":"User Interface","thumbnailUrl":"U"}],)"
        R"("error":"","cachedAgeSeconds":-1})");
}

void testPageJsonWithError()
{
    mb::ModQuery query;
    mb::ModPage page;
    page.error = "Nexus Mods returned HTTP 401";
    const std::string json = mb::writePageJson(query, page, -1);
    CHECK(json ==
        R"({"query":{"sort":"endorsements","category":"","offset":0,"count":20},"totalCount":0,)"
        R"("mods":[],"error":"Nexus Mods returned HTTP 401","cachedAgeSeconds":-1})");
    CHECK(static_cast<bool>(readJson(json)));
}

void testCacheKey()
{
    mb::ModQuery a;
    mb::ModQuery b = a;
    CHECK(mb::makeCacheKey(a) == mb::makeCacheKey(b));
    CHECK(mb::makeCacheKey(a) == "endorsements-safe-o0-n20-all");
    b.sort = mb::ModSort::Downloads;
    CHECK(mb::makeCacheKey(a) != mb::makeCacheKey(b));
    b = a;
    b.offset = 20;
    CHECK(mb::makeCacheKey(a) != mb::makeCacheKey(b));
    b = a;
    b.count = 10;
    CHECK(mb::makeCacheKey(a) != mb::makeCacheKey(b));
    b = a;
    b.includeAdult = true;
    CHECK(mb::makeCacheKey(a) != mb::makeCacheKey(b));
    b = a;
    b.category = "Pip-Boy";
    mb::ModQuery c = a;
    c.category = "Radio";
    CHECK(mb::makeCacheKey(b) != mb::makeCacheKey(a));
    CHECK(mb::makeCacheKey(b) != mb::makeCacheKey(c));
    // Only file name characters.
    c.category = "../..\\x:*?\"<>|";
    const std::string key = mb::makeCacheKey(c);
    CHECK(key.find_first_of("/\\:*?\"<>|") == std::string::npos);
}

void testIsFresh()
{
    CHECK(mb::isFresh(1000, 1000, 30));
    CHECK(mb::isFresh(1000, 1000 + 30 * 60 - 1, 30));
    CHECK(!mb::isFresh(1000, 1000 + 30 * 60, 30));
    CHECK(!mb::isFresh(1000, 1000, 0));
    CHECK(!mb::isFresh(2000, 1000, 30));
}


void testCacheFiles()
{
    const std::wstring directory = makeTempDirectory();
    const mb::ModCache cache{directory + L"\\nested"};
    mb::CacheEntry entry;
    CHECK(!cache.read("missing", entry));

    // The parent directory does not exist, so the write fails.
    CHECK(!cache.write("k", "body", 5));

    CreateDirectoryW(directory.c_str(), nullptr);
    CHECK(cache.write("k", "{\"a\":1}\nsecond line", 1700000000));
    CHECK(cache.read("k", entry));
    CHECK(entry.savedAt == 1700000000);
    CHECK(entry.body == "{\"a\":1}\nsecond line");

    CHECK(cache.write("k", "new", 1700000100));
    CHECK(cache.read("k", entry));
    CHECK(entry.savedAt == 1700000100);
    CHECK(entry.body == "new");

    // A file without the time line is not an entry.
    const std::wstring badPath = directory + L"\\nested\\bad.json";
    const HANDLE file = CreateFileW(badPath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
        FILE_ATTRIBUTE_NORMAL, nullptr);
    DWORD count = 0;
    WriteFile(file, "no time here", 12, &count, nullptr);
    CloseHandle(file);
    CHECK(!cache.read("bad", entry));

    DeleteFileW((directory + L"\\nested\\k.json").c_str());
    DeleteFileW(badPath.c_str());
    RemoveDirectoryW((directory + L"\\nested").c_str());
    RemoveDirectoryW(directory.c_str());
}

void testSettingsDefaults()
{
    mb::BrowserSettings settings;
    CHECK(settings.enabled);
    CHECK(settings.pageSize == 15);
    CHECK(settings.defaultSort == mb::ModSort::Endorsements);
    CHECK(!settings.showAdult);
    CHECK(settings.cacheMinutes == 30);
    CHECK(settings.thumbnails);
    CHECK(settings.apiKey.empty());
    CHECK(settings.swfPath == "ModBrowser.swf");

    const mb::SettingsParseResult parsed = mb::parseSettings("{}", settings);
    CHECK(parsed.ok);
    CHECK(parsed.warnings.empty());
    CHECK(settings.pageSize == 15);
}

void testSettingsShippedFile()
{
    const std::string json = readTestFile(L"data\\ModBrowser.json");
    CHECK(!json.empty());
    mb::BrowserSettings settings;
    const mb::SettingsParseResult parsed = mb::parseSettings(json, settings);
    CHECK(parsed.ok);
    CHECK(parsed.warnings.empty());
    CHECK(settings.enabled);
    CHECK(settings.pageSize == 15);
    CHECK(settings.defaultSort == mb::ModSort::Endorsements);
    CHECK(!settings.showAdult);
    CHECK(settings.cacheMinutes == 30);
    CHECK(settings.thumbnails);
    CHECK(settings.apiKey.empty());
    CHECK(settings.swfPath == "ModBrowser.swf");
}

void testSettingsValues()
{
    mb::BrowserSettings settings;
    const mb::SettingsParseResult parsed = mb::parseSettings(R"({
        // comment
        "enabled": false,
        "pageSize": 10,
        "defaultSort": "downloads",
        "showAdult": true,
        "cacheMinutes": 5,
        "thumbnails": false,
        "apiKey": "abc123",
        "swfPath": "Components/ModBrowser.swf",
    })", settings);
    CHECK(parsed.ok);
    CHECK(parsed.warnings.empty());
    CHECK(!settings.enabled);
    CHECK(settings.pageSize == 10);
    CHECK(settings.defaultSort == mb::ModSort::Downloads);
    CHECK(settings.showAdult);
    CHECK(settings.cacheMinutes == 5);
    CHECK(!settings.thumbnails);
    CHECK(settings.apiKey == "abc123");
    CHECK(settings.swfPath == "Components/ModBrowser.swf");
}

void testSettingsBadValues()
{
    mb::BrowserSettings settings;
    mb::SettingsParseResult parsed = mb::parseSettings(
        R"({"pageSize":500,"cacheMinutes":-3})", settings);
    CHECK(parsed.ok);
    CHECK(parsed.warnings.size() == 2);
    CHECK(settings.pageSize == mb::kMaxPageSize);
    CHECK(settings.cacheMinutes == 0);

    settings = {};
    parsed = mb::parseSettings(
        R"({"enabled":"yes","pageSize":"big","defaultSort":"newest","apiKey":5,"showAdult":1})",
        settings);
    CHECK(parsed.ok);
    CHECK(parsed.warnings.size() == 5);
    CHECK(settings.enabled);
    CHECK(settings.pageSize == 15);
    CHECK(settings.defaultSort == mb::ModSort::Endorsements);
    CHECK(settings.apiKey.empty());
    CHECK(!settings.showAdult);

    settings = {};
    parsed = mb::parseSettings(R"({"thumbnails":"yes"})", settings);
    CHECK(parsed.ok && parsed.warnings.size() == 1);
    CHECK(settings.thumbnails);

    settings = {};
    parsed = mb::parseSettings(R"({"apiKey":null})", settings);
    CHECK(parsed.ok && parsed.warnings.empty());

    parsed = mb::parseSettings(R"({"swfPath":""})", settings);
    CHECK(parsed.ok && parsed.warnings.size() == 1);
    parsed = mb::parseSettings(R"({"swfPath":7})", settings);
    CHECK(parsed.ok && parsed.warnings.size() == 1);
    CHECK(settings.swfPath == "ModBrowser.swf");

    parsed = mb::parseSettings("[1]", settings);
    CHECK(!parsed.ok);
    parsed = mb::parseSettings("{oops", settings);
    CHECK(!parsed.ok);
}

void testCategories()
{
    const std::string json = readTestFile(L"data\\categories.json");
    CHECK(!json.empty());
    mb::CategoryList list = mb::parseCategories(json);
    CHECK(list.error.empty());
    CHECK(list.names.size() == 18);
    if (list.names.size() == 18) {
        CHECK(list.names.front() == "Models and Textures");
        CHECK(list.names[9] == "Body, Face, and Hair");
        CHECK(list.names.back() == "Patches");
    }

    list = mb::parseCategories(R"({"data":{"mods":{"facetsData":{"categoryName":{}}}}})");
    CHECK(list.error.empty() && list.names.empty());
    list = mb::parseCategories(R"({"data":{"mods":{"facetsData":{}}}})");
    CHECK(list.error == "mods.facetsData.categoryName is missing or not an object");
    list = mb::parseCategories(R"({"data":{"mods":{"facetsData":{"categoryName":[1]}}}})");
    CHECK(list.error == "mods.facetsData.categoryName is missing or not an object");
    list = mb::parseCategories(R"({"errors":[{"message":"Nope"}]})");
    CHECK(list.error == "Nexus Mods: Nope");
    list = mb::parseCategories("not json");
    CHECK(list.error.starts_with("Response is not valid JSON"));

    list = mb::readCategoriesResponse(0, "", "WinHttpConnect failed with error 12007");
    CHECK(list.error == "WinHttpConnect failed with error 12007");
    list = mb::readCategoriesResponse(503, "<html>", "");
    CHECK(list.error == "Nexus Mods returned HTTP 503");
    list = mb::readCategoriesResponse(200, json, "");
    CHECK(list.error.empty() && list.names.size() == 18);

    CHECK(mb::writeCategoriesJson({}) == "[]");
    CHECK(mb::writeCategoriesJson({"A", "B \"q\"", "Body, Face"}) ==
        R"(["A","B \"q\"","Body, Face"])");

    const xscal::json::Document doc = readJson(mb::buildCategoriesRequestBody());
    CHECK(static_cast<bool>(doc));
    if (doc) {
        xscal::json::Value root = doc.root();
        CHECK(stringAt(root, "query").find("facets: {categoryName: []}") != std::string::npos);
        xscal::json::Value filter = root["variables"]["filter"];
        CHECK(stringAt(filter["gameDomainName"].at(0), "value") ==
            "fallout76");
    }
}

void testPressedSince()
{
    mb::PadButtons none;
    mb::PadButtons held;
    held.leftShoulder = true;
    held.rightShoulder = true;
    mb::PadButtons pressed = mb::pressedSince(none, held);
    CHECK(pressed.leftShoulder && pressed.rightShoulder);
    CHECK(!pressed.leftTrigger && !pressed.rightTrigger);
    // A button that stays down is not pressed again.
    CHECK(mb::pressedSince(held, held) == none);
    // Releasing is not a press.
    CHECK(mb::pressedSince(held, none) == none);
    mb::PadButtons triggers;
    triggers.leftTrigger = true;
    triggers.rightTrigger = true;
    pressed = mb::pressedSince(none, triggers);
    CHECK(pressed.leftTrigger && pressed.rightTrigger && !pressed.leftShoulder);
    CHECK(mb::kTriggerThreshold == 128);

    // The X button is forwarded as a press of its own.
    mb::PadButtons xHeld;
    xHeld.x = true;
    pressed = mb::pressedSince(none, xHeld);
    CHECK(pressed.x && !pressed.leftShoulder && !pressed.rightTrigger);
    CHECK(mb::pressedSince(xHeld, xHeld) == none);
    CHECK(mb::pressedSince(xHeld, none) == none);
    CHECK(std::string{mb::kXButtonName} == "XButton");
}

// A fake XInputGetState: the slots in fakePadSlots have a pad with that slot's buttons; calls are counted.
std::uint32_t fakePadSlots = 0;
WORD fakePadButtons[XUSER_MAX_COUNT]{};
int fakePadCalls = 0;

DWORD WINAPI fakeXInputGetState(DWORD index, XINPUT_STATE* state)
{
    ++fakePadCalls;
    if ((fakePadSlots & (1u << index)) == 0)
        return ERROR_DEVICE_NOT_CONNECTED;
    *state = {};
    state->Gamepad.wButtons = fakePadButtons[index];
    state->Gamepad.bRightTrigger = index == 2 ? 200 : 0;
    return ERROR_SUCCESS;
}

void testPadReader()
{
    XINPUT_GAMEPAD pad{};
    pad.wButtons = XINPUT_GAMEPAD_LEFT_SHOULDER | XINPUT_GAMEPAD_Y;
    pad.bLeftTrigger = 127;
    pad.bRightTrigger = 128;
    const mb::PadButtons buttons = mb::buttonsFromGamepad(pad);
    CHECK(buttons.leftShoulder && buttons.y && buttons.rightTrigger);
    CHECK(!buttons.rightShoulder && !buttons.x && !buttons.leftTrigger);

    mb::PadButtons read;
    CHECK(!mb::PadReader{nullptr}.read(read));

    mb::PadReader reader{&fakeXInputGetState};
    fakePadCalls = 0;
    CHECK(!reader.read(read));
    CHECK(!reader.isConnected());
    CHECK(fakePadCalls == 4);
    // No new search until kPadSearchCalls calls have passed.
    for (std::uint32_t i = 0; i < mb::kPadSearchCalls; ++i)
        CHECK(!reader.read(read));
    CHECK(fakePadCalls == 4);
    // A pad in slot 2 is found by the next search and then read directly.
    fakePadSlots = 1u << 2;
    fakePadButtons[2] = XINPUT_GAMEPAD_X;
    CHECK(reader.read(read));
    CHECK(reader.isConnected() && reader.connectedSlots() == (1u << 2));
    CHECK(read.x && read.rightTrigger && !read.y);
    fakePadCalls = 0;
    CHECK(reader.read(read));
    CHECK(fakePadCalls == 1);
    // A second pad, idle in slot 0, is found by a later search; the buttons of both are combined, so
    // the idle one does not hide the presses of the other.
    fakePadSlots |= 1u;
    for (std::uint32_t i = 0; i < mb::kPadSearchCalls; ++i)
        CHECK(reader.read(read));
    CHECK(reader.connectedSlots() == ((1u << 2) | 1u));
    fakePadButtons[2] = XINPUT_GAMEPAD_LEFT_SHOULDER;
    CHECK(reader.read(read));
    CHECK(read.leftShoulder && read.rightTrigger && !read.x);
    // The last pad going away starts a new search at once.
    fakePadSlots = 0;
    fakePadCalls = 0;
    CHECK(!reader.read(read));
    CHECK(!reader.isConnected());
    CHECK(fakePadCalls == 6);
    CHECK(mb::findXInputGetState() != nullptr);
}

void testUiLanguage()
{
    CHECK(std::string{mb::languageCodeForGame("pl")} == "pl");
    CHECK(std::string{mb::languageCodeForGame("zhhans")} == "zh");
    CHECK(std::string{mb::languageCodeForGame("zhhant")} == "zh2");
    CHECK(std::string{mb::languageCodeForGame("ja")} == "en");
    CHECK(std::string{mb::languageCodeForGame("")} == "en");

    const std::string json = R"({"language":"auto","menu_entry":{"en":"Browse mods","pl":"Przegl\u0105daj mody","de":""}})";
    mb::LanguageText text = mb::pickLanguageText(json, "menu_entry", "pl", "Fallback");
    CHECK(text.text == "Przegl\xc4\x85" "daj mody" && text.code == "pl" && text.error.empty());
    // A language without the text, or with an empty one, uses English.
    CHECK(mb::pickLanguageText(json, "menu_entry", "fr", "Fallback").text == "Browse mods");
    CHECK(mb::pickLanguageText(json, "menu_entry", "de", "Fallback").code == "en");
    // A code in the file wins over the game language; an unknown code falls back to the game's.
    const std::string fixed = R"({"language":"pl","menu_entry":{"en":"Browse mods","pl":"Mody"}})";
    CHECK(mb::pickLanguageText(fixed, "menu_entry", "en", "Fallback").text == "Mody");
    const std::string unknown = R"({"language":"xx","menu_entry":{"en":"Browse mods","pl":"Mody"}})";
    CHECK(mb::pickLanguageText(unknown, "menu_entry", "pl", "Fallback").text == "Mody");
    // A missing key or a broken file gives the fallback.
    text = mb::pickLanguageText(json, "other", "pl", "Fallback");
    CHECK(text.text == "Fallback" && text.code.empty());
    text = mb::pickLanguageText("{broken", "menu_entry", "pl", "Fallback");
    CHECK(text.text == "Fallback" && !text.error.empty());

    CHECK(mb::toUpperText("Browse mods") == "BROWSE MODS");
    CHECK(mb::toUpperText("Przegl\xc4\x85" "daj mody") == "PRZEGL\xc4\x84" "DAJ MODY");
    CHECK(mb::toUpperText("\xd0\x9e\xd0\xb1\xd0\xb7\xd0\xbe\xd1\x80") == "\xd0\x9e\xd0\x91\xd0\x97\xd0\x9e\xd0\xa0");

    // The shipped file has the entry in every language the game value table names.
    const std::string shipped = readTestFile(L"data\\ModBrowser_lang.json");
    for (const char* game : {"en", "pl", "de", "fr", "it", "es", "ru", "zhhans", "zhhant"}) {
        const mb::LanguageText entry = mb::pickLanguageText(shipped, "menu_entry", game, "Fallback");
        CHECK(entry.error.empty());
        CHECK(entry.code == mb::languageCodeForGame(game));
    }
    CHECK(mb::pickLanguageText(shipped, "menu_entry", "en", "").text == "Browse mods");

    // Every uiText() key of the plugin is in the shipped file in every language.
    const char* const pluginKeys[] = {"msg_api_key_rejected", "msg_download_http", "msg_download_short",
        "msg_download_size", "msg_install_needs_premium", "msg_invalid_ids", "msg_login_to_install",
        "msg_names_more", "msg_nexus_http", "msg_no_ba2", "msg_no_documents", "msg_no_download_link",
        "msg_no_game_folder", "msg_no_mod", "msg_not_archive", "msg_not_installed", "msg_not_logged_in",
        "msg_not_ours", "msg_other_files", "msg_owned_by_mod", "msg_owned_pending", "msg_password",
        "msg_premium_needed", "msg_rate_limit", "msg_record_write", "msg_request_failed"};
    for (const char* game : {"en", "pl", "de", "fr", "it", "es", "ru", "zhhans", "zhhant"}) {
        const mb::LanguageTexts all = mb::pickLanguageTexts(shipped, game);
        CHECK(all.error.empty() && all.code == mb::languageCodeForGame(game));
        for (const char* key : pluginKeys) {
            const mb::LanguageText text = mb::pickLanguageText(shipped, key, game, "");
            if (text.code != all.code)
                reportFailure(__FILE__, __LINE__, key);
        }
    }
}

void testUiTexts()
{
    // Without loaded texts the English text is used, with the placeholders filled.
    CHECK(mb::uiText("missing", "Mod {0} is not installed", {"287"}) == "Mod 287 is not installed");
    CHECK(mb::uiText("x", "{1} of {0}, {0}", {"a", "b"}) == "b of a, a");
    CHECK(mb::uiText("x", "no args") == "no args");

    const std::string json = R"({"language":"auto","menu_entry":{"en":"Browse mods","pl":"Mody"},)"
                             R"("msg_a":{"en":"A {0}","pl":"P {0}"},"msg_b":{"en":"English only","pl":""},"bad":"x"})";
    mb::LanguageTexts texts = mb::pickLanguageTexts(json, "pl");
    CHECK(texts.error.empty() && texts.code == "pl");
    CHECK(texts.texts.size() == 3);
    CHECK(texts.texts["menu_entry"] == "Mody");
    CHECK(texts.texts["msg_a"] == "P {0}");
    CHECK(texts.texts["msg_b"] == "English only");
    CHECK(mb::pickLanguageTexts(json, "ja").texts["msg_a"] == "A {0}");
    CHECK(!mb::pickLanguageTexts("[]", "pl").error.empty());

    const xscal::json::Document doc = readJson(mb::writeTextsJson(texts.texts));
    CHECK(static_cast<bool>(doc));
    if (static_cast<bool>(doc))
        CHECK(stringAt(doc.root(), "msg_a") == "P {0}");

    // Loaded texts replace the English ones; the table is cleared again for the other tests.
    mb::setUiTexts(texts.texts);
    CHECK(mb::uiText("msg_a", "A {0}", {"x"}) == "P x");
    CHECK(mb::uiText("msg_c", "C") == "C");
    mb::setUiTexts({});
    CHECK(mb::uiText("msg_a", "A {0}", {"x"}) == "A x");
}

void testClientWithoutNetwork()
{
    mb::NexusClient client{"test"};
    mb::NexusResult result;
    CHECK(!client.takeResult(result));
    client.cancelRequests();
    client.shutdown();
    client.shutdown();
    // The worker is stopped, so a new request is refused.
    CHECK(client.request(mb::ModQuery{}) == 0);
    CHECK(!client.takeResult(result));
}


std::string asString(const std::vector<std::uint8_t>& bytes)
{
    return std::string{bytes.begin(), bytes.end()};
}

void testBase64()
{
    CHECK(mb::encodeBase64("") == "");
    CHECK(mb::encodeBase64("f") == "Zg==");
    CHECK(mb::encodeBase64("fo") == "Zm8=");
    CHECK(mb::encodeBase64("foo") == "Zm9v");
    CHECK(mb::encodeBase64("foob") == "Zm9vYg==");
    CHECK(mb::encodeBase64("fooba") == "Zm9vYmE=");
    CHECK(mb::encodeBase64("foobar") == "Zm9vYmFy");
    const std::uint8_t binary[]{0xFF, 0xFE, 0xFD, 0x00, 0x01};
    CHECK(mb::encodeBase64(binary, 3) == "//79");
    CHECK(mb::encodeBase64(binary, 5) == "//79AAE=");
    // Embedded zero bytes are encoded, not treated as the end.
    CHECK(mb::encodeBase64(std::string_view{"a\0b", 3}) == "YQBi");
}

void testChecksums()
{
    // Standard check values of the two algorithms.
    CHECK(mb::crc32("123456789", 9) == 0xCBF43926u);
    CHECK(mb::crc32("", 0) == 0u);
    CHECK(mb::adler32("Wikipedia", 9) == 0x11E60398u);
    CHECK(mb::adler32("", 0) == 1u);
    // The chunk CRC of an empty IEND chunk, as it appears at the end of every PNG file.
    CHECK(mb::crc32("IEND", 4) == 0xAE426082u);
}

// Pixel (x, y) of the 320x180 test picture: A = 0xFF, R = x * 255 / 319, G = y * 255 / 179,
// B = (x + y) & 0xFF. The same formula is in tests/data/base64_expected.txt's generator
// (see tests/data/README.md).
std::vector<std::uint8_t> makePatternArgb()
{
    std::vector<std::uint8_t> argb;
    argb.reserve(std::size_t{320} * 180 * 4);
    for (int y = 0; y < 180; ++y) {
        for (int x = 0; x < 320; ++x) {
            argb.push_back(0xFF);
            argb.push_back(static_cast<std::uint8_t>(x * 255 / 319));
            argb.push_back(static_cast<std::uint8_t>(y * 255 / 179));
            argb.push_back(static_cast<std::uint8_t>((x + y) & 0xFF));
        }
    }
    return argb;
}

std::string hexText(std::uint32_t value)
{
    char text[16];
    std::snprintf(text, sizeof(text), "0x%08X", static_cast<unsigned>(value));
    return text;
}

// tests/data/base64_expected.txt holds values produced by Python's base64 and zlib modules. The SWF
// decoder (swf/src/Base64Bytes.as) has to turn these texts back into the same bytes.
void testBase64Payloads()
{
    std::string expectedText = readTestFile(L"data\\base64_expected.txt");
    CHECK(!expectedText.empty());
    std::map<std::string, std::string> expected;
    std::size_t lineStart = 0;
    while (lineStart < expectedText.size()) {
        std::size_t lineEnd = expectedText.find('\n', lineStart);
        if (lineEnd == std::string::npos)
            lineEnd = expectedText.size();
        const std::string line = expectedText.substr(lineStart, lineEnd - lineStart);
        const std::size_t equals = line.find('=');
        if (equals != std::string::npos)
            expected[line.substr(0, equals)] = line.substr(equals + 1);
        lineStart = lineEnd + 1;
    }

    std::string sequence;
    for (int value = 0; value < 256; ++value)
        sequence += static_cast<char>(value);
    CHECK(mb::encodeBase64(sequence) == expected["bytes0to255.base64"]);

    const std::vector<std::uint8_t> argb = makePatternArgb();
    const std::string payload = mb::makeBgraPayload(320, 180, argb);
    CHECK(std::to_string(payload.size()) == expected["argb320x180.payloadLength"]);
    CHECK(payload.substr(0, 48) == expected["argb320x180.payloadHead"]);
    CHECK(payload.substr(payload.size() - 16) == expected["argb320x180.payloadTail"]);
    CHECK(hexText(mb::crc32(payload.data(), payload.size())) == expected["argb320x180.payloadCrc32"]);
    CHECK(std::to_string(argb.size()) == expected["argb320x180.rawLength"]);
    CHECK(hexText(mb::crc32(argb.data(), argb.size())) == expected["argb320x180.rawCrc32"]);
    CHECK(hexText(mb::adler32(argb.data(), argb.size())) == expected["argb320x180.rawAdler32"]);

    // The whole payload is also written next to the executable for a manual comparison.
    const std::wstring path = executableDirectory() + L"data\\argb_320x180_payload.txt";
    const HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
        FILE_ATTRIBUTE_NORMAL, nullptr);
    CHECK(file != INVALID_HANDLE_VALUE);
    if (file != INVALID_HANDLE_VALUE) {
        DWORD written = 0;
        CHECK(WriteFile(file, payload.data(), static_cast<DWORD>(payload.size()), &written, nullptr) &&
            written == payload.size());
        CloseHandle(file);
    }
}

void testPackArgb()
{
    const std::uint8_t bgra[]{1, 2, 3, 200, 10, 20, 30, 0};
    std::vector<std::uint8_t> argb;
    mb::packArgbBigEndian(bgra, 2, argb);
    CHECK(argb.size() == 8);
    const std::uint8_t expected[]{0xFF, 3, 2, 1, 0xFF, 30, 20, 10};
    CHECK(argb == std::vector<std::uint8_t>(std::begin(expected), std::end(expected)));
    // Read as the big-endian uint32 that BitmapData.setPixels() reads.
    const std::uint32_t first = (std::uint32_t{argb[0]} << 24) | (std::uint32_t{argb[1]} << 16) |
        (std::uint32_t{argb[2]} << 8) | argb[3];
    CHECK(first == 0xFF030201u);

    CHECK(mb::makeBgraPayload(2, 1, argb) == "2,1," + mb::encodeBase64(asString(argb)));
    CHECK(mb::makeBgraPayload(320, 180, {}) == "320,180,");
}

void testCoverCrop()
{
    using Crop = mb::CropRect;
    // 385x212 is wider than 16:9: full height, cut the sides.
    CHECK(mb::coverCropRect(385, 212, 320, 180) == (Crop{4, 0, 377, 212}));
    CHECK(mb::coverCropRect(320, 180, 320, 180) == (Crop{0, 0, 320, 180}));
    CHECK(mb::coverCropRect(640, 360, 320, 180) == (Crop{0, 0, 640, 360}));
    // Taller than 16:9: full width, cut top and bottom.
    CHECK(mb::coverCropRect(100, 100, 320, 180) == (Crop{0, 22, 100, 56}));
    CHECK(mb::coverCropRect(180, 320, 320, 180) == (Crop{0, 109, 180, 101}));
    CHECK(mb::coverCropRect(64, 48, 320, 180) == (Crop{0, 6, 64, 36}));
    // Very wide and very tall sources keep at least one pixel.
    CHECK(mb::coverCropRect(3000, 1, 320, 180) == (Crop{1499, 0, 2, 1}));
    CHECK(mb::coverCropRect(1, 3000, 320, 180) == (Crop{0, 1499, 1, 1}));
    CHECK(mb::coverCropRect(0, 10, 320, 180) == Crop{});
    CHECK(mb::coverCropRect(10, 10, 0, 180) == Crop{});
    // The crop is inside the source for every shape.
    for (int width = 1; width <= 90; width += 7) {
        for (int height = 1; height <= 90; height += 5) {
            const Crop crop = mb::coverCropRect(width, height, 320, 180);
            CHECK(crop.x >= 0 && crop.y >= 0 && crop.width >= 1 && crop.height >= 1);
            CHECK(crop.x + crop.width <= width && crop.y + crop.height <= height);
        }
    }
}

void testThumbnailUrl()
{
    std::string host;
    std::string target;
    CHECK(mb::parseThumbnailUrl(
        "https://staticdelivery.nexusmods.com/mods/2590/images/thumbnails/124/124-1.png", host, target));
    CHECK(host == "staticdelivery.nexusmods.com");
    CHECK(target == "/mods/2590/images/thumbnails/124/124-1.png");
    CHECK(mb::parseThumbnailUrl("HTTPS://Staticdelivery.NexusMods.com:443/a?b=1#frag", host, target));
    CHECK(host == "staticdelivery.nexusmods.com");
    CHECK(target == "/a?b=1");
    CHECK(mb::parseThumbnailUrl("https://images.nexusmods.com", host, target));
    CHECK(target == "/");
    CHECK(mb::parseThumbnailUrl("https://images.nexusmods.com?x=1", host, target));
    CHECK(target == "/?x=1");

    CHECK(mb::isAllowedThumbnailUrl("https://a.b.nexusmods.com/x"));
    CHECK(!mb::isAllowedThumbnailUrl(""));
    CHECK(!mb::isAllowedThumbnailUrl("https://"));
    CHECK(!mb::isAllowedThumbnailUrl("http://staticdelivery.nexusmods.com/x.png"));
    CHECK(!mb::isAllowedThumbnailUrl("ftp://staticdelivery.nexusmods.com/x.png"));
    CHECK(!mb::isAllowedThumbnailUrl("//staticdelivery.nexusmods.com/x.png"));
    CHECK(!mb::isAllowedThumbnailUrl("https://nexusmods.com/x.png"));
    CHECK(!mb::isAllowedThumbnailUrl("https://.nexusmods.com/x.png"));
    CHECK(!mb::isAllowedThumbnailUrl("https://evilnexusmods.com/x.png"));
    CHECK(!mb::isAllowedThumbnailUrl("https://staticdelivery.nexusmods.com.evil.com/x.png"));
    CHECK(!mb::isAllowedThumbnailUrl("https://staticdelivery.nexusmods.com@evil.com/x.png"));
    CHECK(!mb::isAllowedThumbnailUrl("https://evil.com@staticdelivery.nexusmods.com/x.png"));
    CHECK(!mb::isAllowedThumbnailUrl("https://staticdelivery.nexusmods.com:8443/x.png"));
    CHECK(!mb::isAllowedThumbnailUrl("https://staticdelivery.nexusmods.com\\@evil.com/x.png"));
    CHECK(!mb::isAllowedThumbnailUrl("https://staticdelivery.nexusmods.com/a b.png"));
    CHECK(!mb::isAllowedThumbnailUrl("https://staticdelivery.nexusmods.com/\r\nHost: x"));
}

void testImageFormatAndFileNames()
{
    CHECK(mb::sniffImageFormat(std::string_view{"\x89PNG\r\n\x1A\nrest", 12}) == mb::ImageFormat::Png);
    CHECK(mb::sniffImageFormat("\xFF\xD8\xFF\xE0xx") == mb::ImageFormat::Jpeg);
    CHECK(mb::sniffImageFormat("GIF89a....") == mb::ImageFormat::Gif);
    CHECK(mb::sniffImageFormat(std::string_view{"RIFF\x10\0\0\0WEBPVP8 ", 16}) == mb::ImageFormat::WebP);
    CHECK(mb::sniffImageFormat("<html>") == mb::ImageFormat::Unknown);
    CHECK(mb::sniffImageFormat("") == mb::ImageFormat::Unknown);
    CHECK(mb::imageExtension(mb::ImageFormat::Jpeg) == "jpg");
    CHECK(mb::imageExtension(mb::ImageFormat::WebP) == "webp");
    CHECK(mb::imageExtension(mb::ImageFormat::Unknown) == "bin");
    CHECK(mb::isFlashFormat(mb::ImageFormat::Png) && mb::isFlashFormat(mb::ImageFormat::Jpeg) &&
        mb::isFlashFormat(mb::ImageFormat::Gif));
    CHECK(!mb::isFlashFormat(mb::ImageFormat::WebP) && !mb::isFlashFormat(mb::ImageFormat::Unknown));

    const std::string a = mb::thumbnailFileStem(287, "https://a.nexusmods.com/1.png");
    const std::string b = mb::thumbnailFileStem(287, "https://a.nexusmods.com/2.png");
    CHECK(a.size() == 4 + 16);
    CHECK(a.starts_with("287-") && mb::thumbnailModPrefix(287) == "287-");
    CHECK(a == mb::thumbnailFileStem(287, "https://a.nexusmods.com/1.png"));
    CHECK(a != b);
    CHECK(a != mb::thumbnailFileStem(288, "https://a.nexusmods.com/1.png"));
    // 28 and 287 do not share a prefix.
    CHECK(!a.starts_with(mb::thumbnailModPrefix(28)));
}

void testChooseFilesToDelete()
{
    const std::vector<mb::ThumbnailFile> files{
        {"e", 50}, {"b", 10}, {"d", 40}, {"a", 10}, {"c", 30}};
    CHECK(mb::chooseFilesToDelete(files, 5).empty());
    CHECK(mb::chooseFilesToDelete(files, 9).empty());
    // The oldest first; equal times are ordered by name.
    CHECK((mb::chooseFilesToDelete(files, 3) == std::vector<std::string>{"a", "b"}));
    CHECK((mb::chooseFilesToDelete(files, 1) == std::vector<std::string>{"a", "b", "c", "d"}));
    CHECK(mb::chooseFilesToDelete(files, 0).size() == 5);
    CHECK(mb::chooseFilesToDelete({}, 3).empty());
}

void testGenerationQueue()
{
    mb::GenerationQueue<std::string> queue;
    std::string item;
    std::uint64_t generation = 0;
    CHECK(queue.empty() && !queue.pop(item, generation));

    queue.push(1, "old-a");
    queue.push(1, "old-b");
    queue.push(2, "new-a");
    queue.push(2, "new-b");
    queue.push(1, "old-c");
    CHECK(queue.size() == 5);
    // The newest page first, push order inside a page, the oldest page last.
    CHECK(queue.pop(item, generation) && item == "new-a" && generation == 2);
    queue.push(2, "new-c");
    CHECK(queue.pop(item, generation) && item == "new-b");
    CHECK(queue.pop(item, generation) && item == "new-c");
    CHECK(queue.pop(item, generation) && item == "old-a" && generation == 1);
    CHECK(queue.size() == 2);

    // A page that is no longer shown loses its queued items.
    queue.push(3, "page3-a");
    queue.push(2, "page2-a");
    queue.dropOlderThan(3);
    CHECK(queue.size() == 1);
    CHECK(queue.pop(item, generation) && item == "page3-a" && generation == 3);
    CHECK(queue.empty() && !queue.pop(item, generation));

    queue.push(5, "x");
    queue.clear();
    CHECK(queue.empty());
}

void testRecentPayloads()
{
    mb::RecentPayloads recent{2};
    std::string payload;
    recent.put(1, 100, "one");
    recent.put(2, 200, "two");
    CHECK(recent.size() == 2);
    CHECK(recent.get(1, 100, payload) && payload == "one");
    // Mod 1 was read last, so mod 2 is the oldest and leaves first.
    recent.put(3, 300, "three");
    CHECK(recent.size() == 2);
    CHECK(!recent.get(2, 200, payload));
    CHECK(recent.get(1, 100, payload) && recent.get(3, 300, payload) && payload == "three");
    // Another URL hash is a different thumbnail.
    CHECK(!recent.get(1, 101, payload));
    recent.put(1, 101, "one-new");
    CHECK(recent.size() == 2);
    CHECK(recent.get(1, 101, payload) && payload == "one-new");
    CHECK(!recent.get(1, 100, payload));

    mb::RecentPayloads full{mb::kMemoryThumbnailCount};
    for (int i = 0; i < 100; ++i)
        full.put(i, 7, "x");
    CHECK(full.size() == mb::kMemoryThumbnailCount);
    CHECK(full.get(99, 7, payload) && !full.get(54, 7, payload) && full.get(55, 7, payload));
}

std::vector<std::wstring> listDirectory(const std::wstring& directory)
{
    std::vector<std::wstring> names;
    WIN32_FIND_DATAW data{};
    const HANDLE find = FindFirstFileW((directory + L"\\*").c_str(), &data);
    if (find == INVALID_HANDLE_VALUE)
        return names;
    do {
        if ((data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0)
            names.emplace_back(data.cFileName);
    } while (FindNextFileW(find, &data) != 0);
    FindClose(find);
    return names;
}

void testThumbnailStore()
{
    const std::wstring root = makeTempDirectory() + L"_thumbs";
    const std::wstring directory = root + L"\\cache\\thumbs";
    const mb::ThumbnailStore store{directory, 3};
    std::string bytes;
    mb::ImageFormat format = mb::ImageFormat::Unknown;
    const std::string png = std::string{"\x89PNG\r\n\x1A\n", 8} + "data";
    const std::string jpeg = std::string{"\xFF\xD8\xFF\xE0", 4} + "data";
    CHECK(!store.find(1, "https://a.nexusmods.com/1.png", bytes, format));

    // The cache folder and the thumbnail folder do not exist yet; the plugin
    // folder above them does.
    CreateDirectoryW(root.c_str(), nullptr);
    CHECK(store.save(1, "https://a.nexusmods.com/1.png", mb::ImageFormat::Png, png));
    CHECK(store.find(1, "https://a.nexusmods.com/1.png", bytes, format));
    CHECK(bytes == png && format == mb::ImageFormat::Png);
    CHECK(!store.find(1, "https://a.nexusmods.com/other.png", bytes, format));
    CHECK(!store.find(2, "https://a.nexusmods.com/1.png", bytes, format));

    // A changed thumbnail URL replaces the file of the mod.
    Sleep(30);
    CHECK(store.save(1, "https://a.nexusmods.com/1b.jpg", mb::ImageFormat::Jpeg, jpeg));
    CHECK(!store.find(1, "https://a.nexusmods.com/1.png", bytes, format));
    CHECK(store.find(1, "https://a.nexusmods.com/1b.jpg", bytes, format));
    CHECK(bytes == jpeg && format == mb::ImageFormat::Jpeg);
    CHECK(listDirectory(directory).size() == 1);

    // The cap removes the oldest files.
    for (int modId = 2; modId <= 5; ++modId) {
        Sleep(30);
        CHECK(store.save(modId, "https://a.nexusmods.com/m.png", mb::ImageFormat::Png, png));
    }
    CHECK(listDirectory(directory).size() == 3);
    CHECK(!store.find(1, "https://a.nexusmods.com/1b.jpg", bytes, format));
    CHECK(!store.find(2, "https://a.nexusmods.com/m.png", bytes, format));
    CHECK(store.find(3, "https://a.nexusmods.com/m.png", bytes, format));
    CHECK(store.find(5, "https://a.nexusmods.com/m.png", bytes, format));

    for (const std::wstring& name : listDirectory(directory))
        DeleteFileW((directory + L"\\" + name).c_str());
    RemoveDirectoryW(directory.c_str());
    RemoveDirectoryW((root + L"\\cache").c_str());
    RemoveDirectoryW(root.c_str());
}

// Waits until the loader has `count` ready thumbnails, at most 10 seconds.
std::vector<mb::ReadyThumbnail> waitForReady(mb::ThumbnailLoader& loader, std::size_t count)
{
    std::vector<mb::ReadyThumbnail> ready;
    for (int i = 0; i < 1000 && ready.size() < count; ++i) {
        loader.takeReady(count - ready.size(), ready);
        if (ready.size() < count)
            Sleep(10);
    }
    return ready;
}

std::size_t countLinesContaining(const std::vector<std::string>& lines, const char* text)
{
    std::size_t count = 0;
    for (const std::string& line : lines)
        if (line.find(text) != std::string::npos)
            ++count;
    return count;
}

// Runs the worker against thumbnail files that are already in the folder, so
// no request goes to the network.
void testThumbnailLoader()
{
    const std::wstring root = makeTempDirectory() + L"_loader";
    const std::wstring directory = root + L"\\thumbs";
    CreateDirectoryW(root.c_str(), nullptr);
    const std::string url = "https://staticdelivery.nexusmods.com/mods/2590/images/thumbnails/7/7-1.png";
    const std::string png = readTestFile(L"data\\thumb_red_blue_64x48.png");
    CHECK(!png.empty());
    CHECK((mb::ThumbnailStore{directory}.save(7, url, mb::ImageFormat::Png, png)));

    {
        mb::ThumbnailLoader loader{directory, "test"};
        loader.startSession();
        const std::vector<mb::ThumbnailRequest> page{
            {7, url}, {8, "http://staticdelivery.nexusmods.com/8.png"}, {9, ""}};
        loader.showPage(page);
        std::vector<mb::ReadyThumbnail> ready = waitForReady(loader, 1);
        CHECK(ready.size() == 1);
        if (ready.size() == 1) {
            CHECK(ready[0].modId == 7 && !ready[0].bgra);
            // Encoded mode sends a 320x180 SWF made by the plugin, not the file from the folder.
            const mb::DecodedThumbnail expected = mb::decodeThumbnail(png);
            CHECK(expected.ok());
            const std::vector<std::uint8_t> expectedSwf = mb::encodeImageSwf(
                expected.bgra.data(), mb::kThumbnailWidth, mb::kThumbnailHeight);
            CHECK(ready[0].payload == mb::encodeBase64(expectedSwf.data(), expectedSwf.size()));
            // "FWS" followed by version 10 starts the base64 text with "RldT".
            CHECK(ready[0].payload.starts_with("RldT"));
            loader.noteSent(false);
        }
        // Mod 8 has a rejected URL and mod 9 has none: nothing else arrives.
        Sleep(50);
        std::vector<mb::ReadyThumbnail> more;
        loader.takeReady(5, more);
        CHECK(more.empty());
        std::vector<std::string> lines = loader.takeLogLines();
        CHECK(countLinesContaining(lines, "not an https URL on a nexusmods.com host") == 1);
        CHECK(countLinesContaining(lines, "first thumbnail sent as encoded SWF (DefineBitsLossless2 320x180)") == 1);

        // The same failure is logged once.
        loader.showPage(page);
        ready = waitForReady(loader, 1);
        CHECK(ready.size() == 1);
        Sleep(50);
        CHECK(countLinesContaining(loader.takeLogLines(), "not an https URL") == 0);
        const std::optional<std::string> summary = loader.takeChangedSummary();
        CHECK(summary && summary->find("cache hits 2") != std::string::npos);
        CHECK(summary && summary->find("failures 2") != std::string::npos);
        CHECK(summary && summary->find("sent encoded 1") != std::string::npos);
        CHECK(!loader.takeChangedSummary());

        // thumbnailFailed: this mod and every later one is sent as pixels.
        loader.reportDecodeFailure(7, "encoded:loadBytes: Error(1): test reason");
        ready = waitForReady(loader, 1);
        CHECK(ready.size() == 1);
        if (ready.size() == 1) {
            CHECK(ready[0].modId == 7 && ready[0].bgra);
            CHECK(ready[0].payload.starts_with("320,180,"));
            CHECK(ready[0].payload.size() == 8 + 320 * 180 * 4 / 3 * 4);
            loader.noteSent(true);
        }
        lines = loader.takeLogLines();
        CHECK(countLinesContaining(lines, "thumbnailFailed for mod 7: encoded:loadBytes: Error(1): test reason") == 1);
        CHECK(countLinesContaining(lines, "sending bgra pixels from now on") == 1);

        loader.showPage(page);
        ready = waitForReady(loader, 1);
        CHECK(ready.size() == 1 && ready[0].bgra);
        Sleep(50);
        // Decoding read the file (3 cache hits so far); this page came from the
        // memory cache (the 4th).
        const std::optional<std::string> after = loader.takeChangedSummary();
        CHECK(after && after->find("cache hits 4") != std::string::npos);
        CHECK(after && after->find("sent bgra 1") != std::string::npos);

        // A failure of the pixels themselves is logged but not sent again. Only the first 5
        // distinct reasons are logged; one was logged already.
        loader.reportDecodeFailure(7, "bgra:setPixels: boom");
        for (int i = 1; i <= 6; ++i)
            loader.reportDecodeFailure(7, "bgra:reason " + std::to_string(i));
        Sleep(100);
        std::vector<mb::ReadyThumbnail> none;
        loader.takeReady(5, none);
        CHECK(none.empty());
        lines = loader.takeLogLines();
        CHECK(countLinesContaining(lines, "thumbnailFailed for mod 7") == 4);
        CHECK(countLinesContaining(lines, "bgra:setPixels: boom") == 1);

        // A page that is replaced before it is read leaves nothing to send.
        loader.showPage(page);
        loader.showPage({});
        Sleep(100);
        std::vector<mb::ReadyThumbnail> dropped;
        loader.takeReady(5, dropped);
        CHECK(dropped.empty());

        // A new movie goes back to encoded files.
        loader.startSession();
        loader.showPage(page);
        ready = waitForReady(loader, 1);
        CHECK(ready.size() == 1 && !ready[0].bgra);
    }

    const std::vector<std::wstring> names = listDirectory(directory);
    for (const std::wstring& name : names)
        DeleteFileW((directory + L"\\" + name).c_str());
    RemoveDirectoryW(directory.c_str());
    RemoveDirectoryW(root.c_str());
}

bool isAlpha255(const std::vector<std::uint8_t>& bgra)
{
    for (std::size_t i = 3; i < bgra.size(); i += 4)
        if (bgra[i] != 0xFF)
            return false;
    return true;
}

void testDecodeThumbnails()
{
    constexpr std::size_t kPixelBytes = std::size_t{mb::kThumbnailWidth} * mb::kThumbnailHeight * 4;
    const auto pixelAt = [](const mb::DecodedThumbnail& image, int x, int y) {
        const std::size_t offset = (static_cast<std::size_t>(y) * mb::kThumbnailWidth + x) * 4;
        return &image.bgra[offset];
    };

    // 64x48 PNG, left half red and right half blue. The crop keeps 64x36.
    const std::string png = readTestFile(L"data\\thumb_red_blue_64x48.png");
    CHECK(!png.empty());
    const mb::DecodedThumbnail decodedPng = mb::decodeThumbnail(png);
    CHECK(decodedPng.ok());
    CHECK(decodedPng.result == 0);
    CHECK(decodedPng.sourceWidth == 64 && decodedPng.sourceHeight == 48);
    CHECK(decodedPng.bgra.size() == kPixelBytes);
    if (decodedPng.ok()) {
        const std::uint8_t* left = pixelAt(decodedPng, 10, 90);
        const std::uint8_t* right = pixelAt(decodedPng, 310, 90);
        // B, G, R, A in memory.
        CHECK(left[0] == 0 && left[1] == 0 && left[2] == 255 && left[3] == 255);
        CHECK(right[0] == 255 && right[1] == 0 && right[2] == 0 && right[3] == 255);
        CHECK(isAlpha255(decodedPng.bgra));

        std::vector<std::uint8_t> argb;
        mb::packArgbBigEndian(decodedPng.bgra.data(), decodedPng.bgra.size() / 4, argb);
        CHECK(argb.size() == kPixelBytes);
        const std::size_t leftOffset = (90 * mb::kThumbnailWidth + 10) * 4;
        CHECK(argb[leftOffset] == 0xFF && argb[leftOffset + 1] == 255 && argb[leftOffset + 2] == 0 &&
            argb[leftOffset + 3] == 0);
    }

    // A real Nexus Mods thumbnail (385x212), re-encoded as JPEG.
    const std::string jpeg = readTestFile(L"data\\thumb_nexus_546.jpg");
    CHECK(!jpeg.empty());
    const mb::DecodedThumbnail decodedJpeg = mb::decodeThumbnail(jpeg);
    CHECK(decodedJpeg.ok());
    CHECK(decodedJpeg.sourceWidth == 385 && decodedJpeg.sourceHeight == 212);
    CHECK(decodedJpeg.bgra.size() == kPixelBytes);
    if (decodedJpeg.ok()) {
        CHECK(isAlpha255(decodedJpeg.bgra));
        bool anyColor = false;
        for (std::size_t i = 0; i + 3 < decodedJpeg.bgra.size(); i += 4)
            anyColor = anyColor || decodedJpeg.bgra[i] != 0 || decodedJpeg.bgra[i + 1] != 0 ||
                decodedJpeg.bgra[i + 2] != 0;
        CHECK(anyColor);
    }

    const mb::DecodedThumbnail decodedText = mb::decodeThumbnail("this is not an image");
    CHECK(!decodedText.ok());
    CHECK(decodedText.result != 0);
    CHECK(decodedText.bgra.empty());
    CHECK(!mb::decodeThumbnail("").ok());

    // Nexus Mods serves WebP. libwebp decodes it on every platform.
    const std::string webp = readTestFile(L"data\\thumb_nexus_287.webp");
    CHECK(mb::sniffImageFormat(webp) == mb::ImageFormat::WebP);
    int webpWidth = 0;
    int webpHeight = 0;
    CHECK(WebPGetInfo(reinterpret_cast<const std::uint8_t*>(webp.data()), webp.size(), &webpWidth,
              &webpHeight) != 0);
    const mb::DecodedThumbnail decodedWebp = mb::decodeThumbnail(webp);
    CHECK(decodedWebp.ok());
    CHECK(std::string_view{decodedWebp.decoder} == "libwebp");
    CHECK(decodedWebp.sourceWidth == webpWidth && decodedWebp.sourceHeight == webpHeight);
    CHECK(webpWidth > 0 && webpHeight > 0);
    CHECK(decodedWebp.bgra.size() == kPixelBytes);
    if (decodedWebp.ok()) {
        CHECK(isAlpha255(decodedWebp.bgra));
        bool anyColor = false;
        for (std::size_t i = 0; i + 3 < decodedWebp.bgra.size(); i += 4)
            anyColor = anyColor || decodedWebp.bgra[i] != 0 || decodedWebp.bgra[i + 1] != 0 ||
                decodedWebp.bgra[i + 2] != 0;
        CHECK(anyColor);
    }

    // Damaged WebP data fails without crashing and leaves no pixels.
    const std::string truncatedHalf = webp.substr(0, webp.size() / 2);
    const std::string truncatedHeader = webp.substr(0, 20);
    std::string garbage = webp;
    for (std::size_t i = 30; i < garbage.size(); ++i)
        garbage[i] = static_cast<char>(garbage[i] ^ 0x5A);
    const std::string riffOnly = std::string{"RIFF\x04\0\0\0WEBP", 12};
    for (const std::string* damaged : {&truncatedHalf, &truncatedHeader, &riffOnly}) {
        const mb::DecodedThumbnail failed = mb::decodeThumbnail(*damaged);
        CHECK(!failed.ok());
        CHECK(failed.result != 0);
        CHECK(failed.bgra.empty());
        CHECK(std::string_view{failed.decoder} == "libwebp");
    }
    // XOR noise may still produce a picture, but must not crash or return a short buffer.
    const mb::DecodedThumbnail noisy = mb::decodeThumbnail(garbage);
    CHECK(noisy.ok() ? noisy.bgra.size() == kPixelBytes : noisy.bgra.empty());
}

// Reads SWF fields back out of generated bytes. It shares no code with the encoder.
class SwfBitReader final {
public:
    SwfBitReader(const std::vector<std::uint8_t>& bytes, std::size_t offset) : bytes_(bytes), bit_(offset * 8) {}

    std::uint32_t unsignedBits(int count)
    {
        std::uint32_t value = 0;
        for (int i = 0; i < count; ++i, ++bit_) {
            const std::size_t byte = bit_ / 8;
            const bool set = byte < bytes_.size() && ((bytes_[byte] >> (7 - bit_ % 8)) & 1) != 0;
            value = (value << 1) | (set ? 1u : 0u);
        }
        return value;
    }
    std::int32_t signedBits(int count)
    {
        const std::uint32_t raw = unsignedBits(count);
        if (count == 0 || (raw >> (count - 1)) == 0)
            return static_cast<std::int32_t>(raw);
        return static_cast<std::int32_t>(raw) - static_cast<std::int32_t>(1u << count);
    }
    void align() { bit_ = (bit_ + 7) / 8 * 8; }
    std::size_t byteOffset() const { return bit_ / 8; }

private:
    const std::vector<std::uint8_t>& bytes_;
    std::size_t bit_;
};

struct SwfTag final {
    int code{};
    bool longForm{};
    std::vector<std::uint8_t> body;
};

struct ParsedSwf final {
    // Empty when the file has the expected header, tag sequence and bitmap data.
    std::string problem;
    int frameWidthTwips{};
    int frameHeightTwips{};
    std::vector<SwfTag> tags;
    int bitmapWidth{};
    int bitmapHeight{};
    std::vector<std::uint8_t> argb;
};

std::uint32_t littleEndianAt(const std::vector<std::uint8_t>& bytes, std::size_t index, int count)
{
    std::uint32_t value = 0;
    for (int i = count - 1; i >= 0; --i)
        value = (value << 8) | bytes[index + static_cast<std::size_t>(i)];
    return value;
}

// Checks the header, splits the tags, and decodes the DefineBitsLossless2 zlib stream (stored blocks
// only) after verifying the block lengths and the Adler-32.
ParsedSwf parseSwf(const std::vector<std::uint8_t>& swf)
{
    ParsedSwf parsed;
    const auto fail = [&](const char* problem) {
        parsed.problem = problem;
        return parsed;
    };
    if (swf.size() < 21 || swf[0] != 'F' || swf[1] != 'W' || swf[2] != 'S')
        return fail("signature");
    if (swf[3] != 10)
        return fail("version");
    if (littleEndianAt(swf, 4, 4) != swf.size())
        return fail("file length");

    SwfBitReader rect{swf, 8};
    const int fieldBits = static_cast<int>(rect.unsignedBits(5));
    if (rect.signedBits(fieldBits) != 0)
        return fail("frame xMin");
    parsed.frameWidthTwips = rect.signedBits(fieldBits);
    if (rect.signedBits(fieldBits) != 0)
        return fail("frame yMin");
    parsed.frameHeightTwips = rect.signedBits(fieldBits);
    rect.align();
    std::size_t position = rect.byteOffset();
    if (position + 4 > swf.size() || swf[position] != 0x00 || swf[position + 1] != 0x01)
        return fail("frame rate");
    if (littleEndianAt(swf, position + 2, 2) != 1)
        return fail("frame count");
    position += 4;

    bool sawEnd = false;
    while (!sawEnd && position + 2 <= swf.size()) {
        const std::uint32_t header = littleEndianAt(swf, position, 2);
        SwfTag tag;
        tag.code = static_cast<int>(header >> 6);
        std::size_t length = header & 0x3F;
        position += 2;
        if (length == 0x3F) {
            if (position + 4 > swf.size())
                return fail("long tag header");
            length = littleEndianAt(swf, position, 4);
            position += 4;
            tag.longForm = true;
        }
        if (position + length > swf.size())
            return fail("tag length");
        tag.body.assign(swf.begin() + static_cast<std::ptrdiff_t>(position),
            swf.begin() + static_cast<std::ptrdiff_t>(position + length));
        position += length;
        sawEnd = tag.code == 0;
        parsed.tags.push_back(std::move(tag));
    }
    if (!sawEnd || position != swf.size())
        return fail("missing End tag or data after it");

    const std::vector<int> expectedCodes{69, 36, 32, 26, 1, 0};
    std::vector<int> codes;
    for (const SwfTag& tag : parsed.tags)
        codes.push_back(tag.code);
    if (codes != expectedCodes)
        return fail("tag sequence");

    // DefineBitsLossless2: id, format, width, height, zlib stream.
    const std::vector<std::uint8_t>& bitmap = parsed.tags[1].body;
    if (!parsed.tags[1].longForm || bitmap.size() < 7 + 2 + 5 + 4)
        return fail("bitmap tag form");
    if (littleEndianAt(bitmap, 0, 2) != 1 || bitmap[2] != 5)
        return fail("bitmap id or format");
    parsed.bitmapWidth = static_cast<int>(littleEndianAt(bitmap, 3, 2));
    parsed.bitmapHeight = static_cast<int>(littleEndianAt(bitmap, 5, 2));
    if (bitmap[7] != 0x78 || ((bitmap[7] << 8) | bitmap[8]) % 31 != 0)
        return fail("zlib header");
    // tinfl checks the zlib header and the Adler-32.
    parsed.argb.resize(static_cast<std::size_t>(parsed.bitmapWidth) * static_cast<std::size_t>(parsed.bitmapHeight) * 4);
    const std::size_t inflated = tinfl_decompress_mem_to_mem(parsed.argb.data(), parsed.argb.size(),
        bitmap.data() + 7, bitmap.size() - 7, TINFL_FLAG_PARSE_ZLIB_HEADER);
    if (inflated != parsed.argb.size())
        return fail("inflate");
    if (parsed.argb.size() != static_cast<std::size_t>(parsed.bitmapWidth) *
            static_cast<std::size_t>(parsed.bitmapHeight) * 4)
        return fail("raw size");
    return parsed;
}

// Reads the DefineShape3 body field by field and checks it against the format description.
// Returns an empty text when everything matches, otherwise the name of the first mismatch.
std::string checkShapeTag(const std::vector<std::uint8_t>& body, int width, int height)
{
    const std::int32_t w = width * 20;
    const std::int32_t h = height * 20;
    if (body.size() < 2 || littleEndianAt(body, 0, 2) != 2)
        return "shape id";
    SwfBitReader r{body, 2};
    const int rectBits = static_cast<int>(r.unsignedBits(5));
    if (r.signedBits(rectBits) != 0 || r.signedBits(rectBits) != w || r.signedBits(rectBits) != 0 ||
        r.signedBits(rectBits) != h)
        return "shape bounds";
    r.align();
    if (r.unsignedBits(8) != 1)
        return "fill style count";
    if (r.unsignedBits(8) != 0x41)
        return "fill style type";
    if (r.unsignedBits(8) != 1 || r.unsignedBits(8) != 0)
        return "bitmap id";
    if (r.unsignedBits(1) != 1)
        return "HasScale";
    const int scaleBits = static_cast<int>(r.unsignedBits(5));
    if (scaleBits < 22 || r.signedBits(scaleBits) != (20 << 16) || r.signedBits(scaleBits) != (20 << 16))
        return "matrix scale";
    if (r.unsignedBits(1) != 0)
        return "HasRotate";
    if (r.unsignedBits(5) != 0)
        return "NTranslateBits";
    r.align();
    if (r.unsignedBits(8) != 0)
        return "line style count";
    if (r.unsignedBits(4) != 1 || r.unsignedBits(4) != 0)
        return "NumFillBits or NumLineBits";
    // StyleChangeRecord: TypeFlag 0, then StateFillStyle0 and StateMoveTo set.
    if (r.unsignedBits(6) != 0x03)
        return "style change flags";
    const int moveBits = static_cast<int>(r.unsignedBits(5));
    if (r.signedBits(moveBits) != 0 || r.signedBits(moveBits) != 0)
        return "move to";
    if (r.unsignedBits(1) != 1)
        return "fill style 0";
    // Down, right, up, left.
    const struct {
        bool vertical;
        std::int32_t delta;
    } edges[]{{true, h}, {false, w}, {true, -h}, {false, -w}};
    std::int32_t x = 0;
    std::int32_t y = 0;
    for (const auto& edge : edges) {
        if (r.unsignedBits(2) != 3)
            return "edge record flags";
        const int deltaBits = static_cast<int>(r.unsignedBits(4)) + 2;
        if (r.unsignedBits(1) != 0)
            return "general line flag";
        if ((r.unsignedBits(1) != 0) != edge.vertical)
            return "vertical line flag";
        const std::int32_t delta = r.signedBits(deltaBits);
        if (delta != edge.delta)
            return "edge delta";
        (edge.vertical ? y : x) += delta;
    }
    if (x != 0 || y != 0)
        return "outline is not closed";
    if (r.unsignedBits(6) != 0)
        return "end shape record";
    r.align();
    if (r.byteOffset() != body.size())
        return "shape length";
    return {};
}

void checkSwfStructure(const std::vector<std::uint8_t>& swf, const std::vector<std::uint8_t>& expectedArgb,
    int width, int height)
{
    const ParsedSwf parsed = parseSwf(swf);
    if (!parsed.problem.empty())
        std::fprintf(stderr, "SWF problem: %s\n", parsed.problem.c_str());
    CHECK(parsed.problem.empty());
    if (!parsed.problem.empty())
        return;
    CHECK(parsed.frameWidthTwips == width * 20 && parsed.frameHeightTwips == height * 20);
    CHECK(parsed.bitmapWidth == width && parsed.bitmapHeight == height);
    CHECK(parsed.argb == expectedArgb);
    // FileAttributes: ActionScript3 only, three reserved bytes.
    CHECK(parsed.tags[0].body == (std::vector<std::uint8_t>{0x08, 0, 0, 0}));
    const std::string shapeProblem = checkShapeTag(parsed.tags[2].body, width, height);
    if (!shapeProblem.empty())
        std::fprintf(stderr, "shape problem: %s\n", shapeProblem.c_str());
    CHECK(shapeProblem.empty());
    // PlaceObject2: PlaceFlagHasCharacter, depth 1, character 2.
    CHECK(parsed.tags[3].body == (std::vector<std::uint8_t>{0x02, 0x01, 0x00, 0x02, 0x00}));
    CHECK(parsed.tags[4].body.empty() && parsed.tags[5].body.empty());
}

// Writes the generated files for the FFDec check when MOD_BROWSER_SWF_DIR is set.
void writeSwfForInspection(const char* name, const std::vector<std::uint8_t>& swf)
{
    char directory[MAX_PATH]{};
    if (GetEnvironmentVariableA("MOD_BROWSER_SWF_DIR", directory, MAX_PATH) == 0)
        return;
    const std::string path = std::string{directory} + "\\" + name;
    const HANDLE file = CreateFileA(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
        FILE_ATTRIBUTE_NORMAL, nullptr);
    DWORD written = 0;
    if (file == INVALID_HANDLE_VALUE ||
        !WriteFile(file, swf.data(), static_cast<DWORD>(swf.size()), &written, nullptr))
        std::fprintf(stderr, "could not write %s\n", path.c_str());
    if (file != INVALID_HANDLE_VALUE)
        CloseHandle(file);
}

void testBitWriter()
{
    mb::BitWriter fields;
    fields.writeUnsigned(5, 3);
    fields.writeUnsigned(1, 1);
    fields.writeSigned(-2, 3);
    CHECK(fields.bitCount() == 7);
    CHECK(fields.bytes() == (std::vector<std::uint8_t>{0xBC}));

    // Only the low bits of a value are written, and alignToByte() pads with zero bits.
    mb::BitWriter masked;
    masked.writeUnsigned(0xFF, 4);
    masked.alignToByte();
    masked.writeUnsigned(1, 1);
    masked.alignToByte();
    masked.alignToByte();
    CHECK(masked.bytes() == (std::vector<std::uint8_t>{0xF0, 0x80}));
    CHECK(masked.bitCount() == 16);

    // Expected bytes computed with a separate Python script.
    mb::BitWriter rect;
    rect.writeRect(0, 40, 0, 40);
    CHECK(rect.bytes() == (std::vector<std::uint8_t>{0x38, 0x05, 0x00, 0x14, 0x00}));
    mb::BitWriter frame;
    frame.writeRect(0, 19200, 0, 10800);
    CHECK(frame.bytes() == (std::vector<std::uint8_t>{0x80, 0x00, 0x02, 0x58, 0x00, 0x00, 0x01, 0x51, 0x80}));

    CHECK(mb::signedBitCount(0) == 1 && mb::signedBitCount(1) == 2 && mb::signedBitCount(-1) == 1);
    CHECK(mb::signedBitCount(-2) == 2 && mb::signedBitCount(127) == 8 && mb::signedBitCount(-128) == 8);
    CHECK(mb::signedBitCount(128) == 9 && mb::signedBitCount(-129) == 9);
    CHECK(mb::signedBitCount(40) == 7 && mb::signedBitCount(-40) == 7);
    CHECK(mb::signedBitCount(20 << 16) == 22);
    CHECK(mb::unsignedBitCount(0) == 0 && mb::unsignedBitCount(1) == 1);
    CHECK(mb::unsignedBitCount(255) == 8 && mb::unsignedBitCount(256) == 9);
}

void testImageSwf()
{
    // 2x2 image, B G R A in memory: red, green / blue, white.
    const std::uint8_t quad[]{0, 0, 255, 9, 0, 255, 0, 9, 255, 0, 0, 9, 255, 255, 255, 9};
    const std::vector<std::uint8_t> quadSwf = mb::encodeImageSwf(quad, 2, 2);
    // A, R, G, B per pixel; the alpha byte of the input is replaced by 255.
    const std::vector<std::uint8_t> quadArgb{255, 255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255, 255, 255, 255};
    checkSwfStructure(quadSwf, quadArgb, 2, 2);
    writeSwfForInspection("quad_2x2.swf", quadSwf);

    // 320x180 gradient: 230,400 bytes need four stored blocks.
    const std::vector<std::uint8_t> argb = makePatternArgb();
    std::vector<std::uint8_t> bgra;
    for (std::size_t i = 0; i < argb.size(); i += 4) {
        bgra.push_back(argb[i + 3]);
        bgra.push_back(argb[i + 2]);
        bgra.push_back(argb[i + 1]);
        bgra.push_back(0x00);
    }
    const std::vector<std::uint8_t> gradientSwf = mb::encodeImageSwf(bgra.data(), 320, 180);
    checkSwfStructure(gradientSwf, argb, 320, 180);
    writeSwfForInspection("gradient_320x180.swf", gradientSwf);

    // Detail image size: 2,073,600 bytes need 32 stored blocks.
    const std::vector<std::uint8_t> flatBgra(std::size_t{960} * 540 * 4, 0x80);
    std::vector<std::uint8_t> flatArgb;
    for (std::size_t i = 0; i < flatBgra.size(); i += 4)
        flatArgb.insert(flatArgb.end(), {0xFF, 0x80, 0x80, 0x80});
    const std::vector<std::uint8_t> flatSwf = mb::encodeImageSwf(flatBgra.data(), 960, 540);
    checkSwfStructure(flatSwf, flatArgb, 960, 540);
    writeSwfForInspection("flat_960x540.swf", flatSwf);

    // The largest accepted width: 65,520 twips, 17 bits per edge delta.
    const std::vector<std::uint8_t> widest(std::size_t{mb::kMaxImageSwfSize} * 2 * 4, 0x10);
    const ParsedSwf widestParsed = parseSwf(mb::encodeImageSwf(widest.data(), mb::kMaxImageSwfSize, 2));
    CHECK(widestParsed.problem.empty());
    if (widestParsed.problem.empty())
        CHECK(checkShapeTag(widestParsed.tags[2].body, mb::kMaxImageSwfSize, 2).empty());

    CHECK(mb::encodeImageSwf(quad, 0, 2).empty());
    CHECK(mb::encodeImageSwf(quad, 2, 0).empty());
    CHECK(mb::encodeImageSwf(quad, -1, 2).empty());
    CHECK(mb::encodeImageSwf(quad, mb::kMaxImageSwfSize + 1, 2).empty());
    CHECK(mb::encodeImageSwf(quad, 2, mb::kMaxImageSwfSize + 1).empty());

    // The checker notices a damaged byte in the file length, in the pixels and in the shape.
    const ParsedSwf gradientParsed = parseSwf(gradientSwf);
    const std::size_t shapeEnd = gradientSwf.size() - 2 - 2 - 7;
    for (const std::size_t damagedIndex : {std::size_t{4}, std::size_t{200}, shapeEnd - 3}) {
        std::vector<std::uint8_t> damaged = gradientSwf;
        damaged[damagedIndex] = static_cast<std::uint8_t>(damaged[damagedIndex] ^ 0x01);
        const ParsedSwf damagedParsed = parseSwf(damaged);
        CHECK(!damagedParsed.problem.empty() || damagedParsed.argb != argb ||
            !checkShapeTag(damagedParsed.tags[2].body, 320, 180).empty());
    }
    CHECK(gradientParsed.problem.empty());
}

}

// Compares two texts and prints both when they differ.
void checkText(const char* file, int line, const std::string& actual, const std::string& expected)
{
    ++checkCount;
    if (actual == expected)
        return;
    std::fprintf(stderr, "%s:%d: text differs\n  actual:   %s\n  expected: %s\n", file, line,
        actual.c_str(), expected.c_str());
    ++failures;
}

#define CHECK_TEXT(actual, expected) checkText(__FILE__, __LINE__, (actual), (expected))

// One line per block: "H:text", "P:text" (line breaks shown as "|") or "L:item;item".
std::string describeBlocks(const std::vector<mb::DescriptionBlock>& blocks)
{
    std::string text;
    for (const mb::DescriptionBlock& block : blocks) {
        if (!text.empty())
            text += '\n';
        if (block.type == mb::DescriptionBlock::Type::List) {
            text += "L:";
            for (std::size_t i = 0; i < block.items.size(); ++i) {
                if (i != 0)
                    text += ';';
                text += block.items[i];
            }
            continue;
        }
        text += block.type == mb::DescriptionBlock::Type::Heading ? "H:" : "P:";
        for (const char c : block.text)
            text += c == '\n' ? '|' : c;
    }
    return text;
}

std::string convertToText(std::string_view bbcode)
{
    return describeBlocks(mb::convertDescription(bbcode));
}

void testPageFileSizeAndCreatedAt()
{
    const std::string json = responseWithNodes(
        R"({"modId":287,"name":"SFE","fileSize":1417,"createdAt":"2019-04-14T11:21:18Z"},)"
        R"({"modId":2,"name":"B","fileSize":null})");
    const mb::ModPage page = mb::parseModPage(json);
    CHECK(page.error.empty());
    CHECK(page.mods.size() == 2);
    if (page.mods.size() != 2)
        return;
    CHECK(page.mods[0].fileSize == 1417);
    CHECK(page.mods[0].createdAt == "2019-04-14T11:21:18Z");
    CHECK(page.mods[1].fileSize == 0 && page.mods[1].createdAt.empty());
    CHECK(mb::parseModPage(responseWithNodes(R"({"modId":1,"name":"A","fileSize":"big"})")).error ==
        "nodes[0].fileSize is not an integer");
    CHECK(mb::parseModPage(responseWithNodes(R"({"modId":1,"name":"A","createdAt":5})")).error ==
        "nodes[0].createdAt is not a string");

    const std::string body = mb::buildRequestBody(mb::ModQuery{});
    CHECK(body.find("createdAt fileSize category") != std::string::npos);
}

// An answer whose node is another mod is an error, not that mod's page.
void testDetailsForOtherMod()
{
    const std::string body = R"({"data":{"mods":{"nodes":[{"modId":546,"name":"Other","author":"a","version":"1",)"
                             R"("updatedAt":"2026-01-01T00:00:00Z","createdAt":"2026-01-01T00:00:00Z","fileSize":1,)"
                             R"("downloads":1,"endorsements":1,"summary":"","description":"","pictureUrl":"","tags":[]}]}}})";
    const mb::ModDetails details = mb::parseModDetails(287, body);
    CHECK(!details.error.empty());
    CHECK(details.error.find("546") != std::string::npos);
}

void testParseDetailsResponse()
{
    const std::string json = readTestFile(L"data\\mod_287_details.json");
    CHECK(!json.empty());
    const mb::ModDetails details = mb::readDetailsResponse(287, 200, json, "");
    CHECK(details.error.empty());
    CHECK(details.modId == 287);
    CHECK(details.name == "SFE");
    CHECK(details.author == "Keretus");
    CHECK(details.version == "0.0.116");
    CHECK(details.updatedAt == "2026-03-17T20:04:30Z");
    CHECK(details.createdAt == "2019-04-14T11:21:18Z");
    CHECK(details.fileSize == 1417);
    CHECK(details.downloads == 651249);
    CHECK(details.endorsements == 9949);
    CHECK(details.tags.size() == 6);
    if (details.tags.size() == 6) {
        CHECK(details.tags[0] == "Gameplay");
        CHECK(details.tags[1] == "English");
        CHECK(details.tags[5] == "Quality of Life");
    }
    CHECK(details.thumbnailLargeUrl ==
        "https://images.nexusmods.com/mod-images/2590/t/large/28/287/287-1555240315-783971075.png");
    CHECK(details.pictureUrl ==
        "https://staticdelivery.nexusmods.com/mods/2590/images/287/287-1555240315-783971075.png");
    CHECK(details.description == readTestFile(L"data\\mod_287_description.txt"));
    CHECK(details.description.size() > 2000);

    // The request body filters by game ID and mod ID, both as strings.
    const std::string body = mb::buildDetailsRequestBody(287);
    const xscal::json::Document doc = readJson(body);
    CHECK(static_cast<bool>(doc));
    if (doc) {
        xscal::json::Value root = doc.root();
        CHECK(stringAt(root, "query").starts_with("query ModDetails("));
        xscal::json::Value filter = root["variables"]["filter"];
        CHECK(stringAt(filter["gameId"].at(0), "value") == "2590");
        CHECK(stringAt(filter["modId"].at(0), "value") == "287");
    }
    CHECK(body.find("description tags { name } thumbnailLargeUrl pictureUrl") != std::string::npos);

    // Optional fields may be absent or null.
    const mb::ModDetails sparse = mb::parseModDetails(5,
        R"({"data":{"mods":{"nodes":[{"modId":5,"name":"N","fileSize":null,"tags":null}]}}})");
    CHECK(sparse.error.empty() && sparse.modId == 5 && sparse.name == "N");
    CHECK(sparse.fileSize == 0 && sparse.tags.empty() && sparse.description.empty());

    // Failures keep the requested mod ID.
    mb::ModDetails failed = mb::parseModDetails(
        42, R"({"data":{"mods":{"nodes":[]}}})");
    CHECK(failed.modId == 42 && failed.error == "Nexus Mods has no mod 42");
    failed = mb::parseModDetails(42, R"({"errors":[{"message":"Rate limit"}]})");
    CHECK(failed.modId == 42 && failed.error == "Nexus Mods: Rate limit");
    failed = mb::readDetailsResponse(42, 502, "<html>Bad gateway</html>", "");
    CHECK(failed.modId == 42 && failed.error == "Nexus Mods returned HTTP 502");
    failed = mb::readDetailsResponse(42, 0, "", "WinHttpSendRequest failed with error 12007");
    CHECK(failed.modId == 42 && failed.error == "WinHttpSendRequest failed with error 12007");
    failed = mb::parseModDetails(42, R"({"data":{"mods":{"nodes":[{"fileSize":"x"}]}}})");
    CHECK(failed.error == "mod.fileSize is not an integer");
    failed = mb::parseModDetails(42, R"({"data":{"mods":{"nodes":[{"tags":{}}]}}})");
    CHECK(failed.error == "mod.tags is not an array");
    failed = mb::parseModDetails(42, R"({"data":{"mods":{"nodes":[{"tags":[{"name":1}]}]}}})");
    CHECK(failed.error == "mod.tags[0].name is missing or not a string");
    failed = mb::parseModDetails(42, R"({"data":{}})");
    CHECK(failed.error == "Response has no data.mods.nodes array");
}

void testDetailsJson()
{
    mb::ModDetails details;
    details.modId = 287;
    details.name = "SFE";
    details.author = "Keretus";
    details.version = "0.0.116";
    details.updatedAt = "2026-03-17T20:04:30Z";
    details.createdAt = "2019-04-14T11:21:18Z";
    details.fileSize = 1417;
    details.downloads = 651246;
    details.endorsements = 9949;
    details.tags = {"Gameplay", "English"};
    std::vector<mb::DescriptionBlock> blocks(3);
    blocks[0].type = mb::DescriptionBlock::Type::Heading;
    blocks[0].text = "Purpose";
    blocks[1].type = mb::DescriptionBlock::Type::Paragraph;
    blocks[1].text = "Line \"one\"\nLine two";
    blocks[2].type = mb::DescriptionBlock::Type::List;
    blocks[2].items = {"First", "Second \\ item"};
    CHECK_TEXT(mb::writeDetailsJson(details, blocks, 2),
        R"({"modId":287,"name":"SFE","author":"Keretus","version":"0.0.116",)"
        R"("updatedAt":"2026-03-17T20:04:30Z","createdAt":"2019-04-14T11:21:18Z","fileSize":1417,)"
        R"("downloads":651246,"endorsements":9949,"tags":["Gameplay","English"],)"
        R"("blocks":[{"type":"heading","text":"Purpose"},)"
        R"({"type":"paragraph","text":"Line \"one\"\nLine two"},)"
        R"({"type":"list","items":["First","Second \\ item"]}],"imageCount":2,"error":""})");

    // A failed request has the same shape with the error text and no blocks.
    mb::ModDetails failed;
    failed.modId = 12;
    failed.error = "Nexus Mods returned HTTP 502";
    CHECK_TEXT(mb::writeDetailsJson(failed, {}, 0),
        R"({"modId":12,"name":"","author":"","version":"","updatedAt":"","createdAt":"","fileSize":0,)"
        R"("downloads":0,"endorsements":0,"tags":[],"blocks":[],"imageCount":0,)"
        R"("error":"Nexus Mods returned HTTP 502"})");

    // The real mod parses back as valid JSON with the blocks of the converter.
    const mb::ModDetails real = mb::parseModDetails(287, readTestFile(L"data\\mod_287_details.json"));
    const std::vector<mb::DescriptionBlock> realBlocks = mb::convertDescription(real.description);
    const xscal::json::Document doc = readJson(mb::writeDetailsJson(real, realBlocks, 1));
    CHECK(static_cast<bool>(doc));
    if (doc) {
        xscal::json::Value root = doc.root();
        CHECK(integerAt(root, "modId") == 287);
        CHECK(integerAt(root, "imageCount") == 1);
        CHECK(root["blocks"].length() == realBlocks.size());
        CHECK(root["tags"].length() == 6);
    }
}

void testDescriptionOfMod287()
{
    const std::string description = readTestFile(L"data\\mod_287_description.txt");
    CHECK(!description.empty());
    const std::vector<mb::DescriptionBlock> blocks = mb::convertDescription(description);
    CHECK_TEXT(describeBlocks(blocks),
        "H:Purpose\n"
        "L:This mod does nothing on its own -- it is a requirement for other mods, uploaded separately "
        "to centralize future updates.;Provides core functionality for the mod Text Chat and saving "
        "functionality for Perk Loadout Manager.\n"
        "H:Installation Guide\n"
        "P:Extract dxgi.dll to your Fallout 76 directory, typically "
        "C:\\Program Files (x86)\\Steam\\SteamApps\\common\\Fallout76\n"
        "H:Compatibility\n"
        "P:This mod modifies the dxgi.dll file and will not be compatible with any other mod that does so.\n"
        "P:Game updates will require an update to the mod for continued functionality.\n"
        "P:If you use both ReShade and an overlay (such as the Steam overlay), rename your ReShade binary "
        "to ReShade64.dll\n"
        "H:Credits\n"
        "L:The F4SE team for making this possible (by developing F4SE, a huge effort on their end) and "
        "permitting the use of F4SE in the project. For more information about F4SE please visit: "
        "https://f4se.silverlock.org/;"
        "Reg2k for his very helpful DXGI shim (https://www.nexusmods.com/fallout76/users/17152929).;"
        "OpenSSL is used under the Apache License, Version 2.0: "
        "https://www.openssl.org/source/apache-license-2.0.txt\n"
        "H:FAQ\n"
        "L:Is this mod allowed? Please refer to Bethesda's article on mods: "
        "https://help.bethesda.net/app/answers/detail/a_id/44429/kw/mod\n"
        "H:Additional Information\n"
        "P:Project source: https://github.com/keretus/sfe");
}

// Hostile descriptions finish quickly: unclosed content tags and "&" without ";" were quadratic.
void testDescriptionWorstCases()
{
    std::string unclosed;
    for (int i = 0; i < 20000; ++i)
        unclosed += "[img]x";
    const DWORD start = GetTickCount();
    const std::vector<mb::DescriptionBlock> blocks = mb::convertDescription(unclosed, 20000);
    CHECK(!blocks.empty());
    std::string ampersands(200000, '&');
    ampersands += "x";
    CHECK(mb::decodeHtmlEntities(ampersands) == ampersands);
    CHECK(mb::decodeHtmlEntities("a&amp;b&#65;&#x42;&lt;") == "a&bAB<");
    CHECK(mb::decodeHtmlEntities("&verylongname;") == "&verylongname;");
    CHECK(GetTickCount() - start < 5000);
    // A closed tag still hides its content.
    const std::vector<mb::DescriptionBlock> closed = mb::convertDescription("A[img]http://x/y.png[/img]B", 1000);
    std::string text;
    for (const mb::DescriptionBlock& block : closed)
        text += block.text;
    CHECK(text.find("http") == std::string::npos);
}

void testDescriptionBlocks()
{
    // Line breaks.
    CHECK_TEXT(convertToText("a<br>b<br/>c<BR />d"), "P:a|b|c|d");
    CHECK_TEXT(convertToText("a\r\nb\nc"), "P:a|b|c");
    CHECK_TEXT(convertToText("a\n<br />b<br />\nc"), "P:a|b|c");
    CHECK_TEXT(convertToText("a<br /><br />b"), "P:a\nP:b");
    CHECK_TEXT(convertToText("a\n<br />\n<br />b"), "P:a\nP:b");
    CHECK_TEXT(convertToText("a\n\nb"), "P:a\nP:b");
    CHECK_TEXT(convertToText(""), "");
    CHECK_TEXT(convertToText("<br /><br />\n  \n"), "");

    // Whitespace.
    CHECK_TEXT(convertToText("  a \t b\xC2\xA0 c  "), "P:a b c");
    CHECK_TEXT(convertToText("a\xEF\xBB\xBF" "b\xE2\x80\x8B" "c"), "P:abc");

    // Headings.
    CHECK_TEXT(convertToText("[size=6]Title[/size]<br />text"), "H:Title\nP:text");
    CHECK_TEXT(convertToText("[size=5]Five[/size]"), "H:Five");
    CHECK_TEXT(convertToText("[size=7]Seven[/size]"), "H:Seven");
    CHECK_TEXT(convertToText("[size=4]Four[/size]"), "P:Four");
    CHECK_TEXT(convertToText("[SIZE=6]Upper[/SIZE]"), "H:Upper");
    CHECK_TEXT(convertToText("[heading]Title[/heading]<br />text"), "H:Title\nP:text");
    CHECK_TEXT(convertToText("[h2]Title[/h2]"), "H:Title");
    CHECK_TEXT(convertToText("[b]Bold line[/b]<br />text"), "H:Bold line\nP:text");
    CHECK_TEXT(convertToText("[b][i]Both[/i][/b]"), "H:Both");
    CHECK_TEXT(convertToText("Plain [b]bold[/b] text"), "P:Plain bold text");
    CHECK_TEXT(convertToText("[size=6]Big[/size] and small"), "P:Big and small");
    // A bold sentence of more than 100 characters is a paragraph.
    CHECK_TEXT(convertToText("[b]" + std::string(101, 'x') + "[/b]"), "P:" + std::string(101, 'x'));
    CHECK_TEXT(convertToText("[b]" + std::string(100, 'x') + "[/b]"), "H:" + std::string(100, 'x'));
    // A size tag that closes after a line break still styles the first line only.
    CHECK_TEXT(convertToText("[size=6]Head<br />[/size][size=3]body[/size]"), "H:Head\nP:body");

    // Lists.
    CHECK_TEXT(convertToText("[list][*]one[*]two[/list]"), "L:one;two");
    CHECK_TEXT(convertToText("[list=1]<br />[*]one<br />[*]two<br />[/list]"), "L:one;two");
    CHECK_TEXT(convertToText("Intro<br />[list][*]a[/list]After"), "P:Intro\nL:a\nP:After");
    CHECK_TEXT(convertToText("[list][*]first<br />second[*]third[/list]"), "L:first second;third");
    CHECK_TEXT(convertToText("[list][*]a[list][*]b[/list][*]c[/list]"), "L:a;b;c");
    CHECK_TEXT(convertToText("[list][/list]"), "");
    CHECK_TEXT(convertToText("[*]stray item"), "P:stray item");

    // Links and media.
    CHECK_TEXT(convertToText("[url=http://a.com]site[/url] and [url]http://b.com[/url]"),
        "P:site and http://b.com");
    CHECK_TEXT(convertToText("Before [img]http://x.com/y.png[/img] after"), "P:Before after");
    CHECK_TEXT(convertToText("[img]http://x.com/y.png[/img]"), "");
    CHECK_TEXT(convertToText("[img=100x50]http://x.com/y.png[/img]text"), "P:text");
    CHECK_TEXT(convertToText("[youtube]abc123[/youtube]<br />after"), "P:after");
    CHECK_TEXT(convertToText("[IMG]http://x.com/y.png[/IMG]x"), "P:x");
    CHECK_TEXT(convertToText("[spoiler]hidden[/spoiler] [quote]quoted[/quote] [color=red]red[/color]"),
        "P:hidden quoted red");
    CHECK_TEXT(convertToText("[center][i]styled[/i][/center]"), "P:styled");

    // Nested and unclosed tags.
    CHECK_TEXT(convertToText("[b][i][u]deep[/u][/i][/b] end"), "P:deep end");
    CHECK_TEXT(convertToText("[b]unclosed bold text"), "H:unclosed bold text");
    CHECK_TEXT(convertToText("[size=3]text [url=http://x.com]link"), "P:text link");
    CHECK_TEXT(convertToText("[list][*]a[*]b"), "L:a;b");
    CHECK_TEXT(convertToText("[img]no end"), "P:no end");
    CHECK_TEXT(convertToText("close only[/b][/size][/list] done"), "P:close only done");
    CHECK_TEXT(convertToText("[b]a[/b][/b][/b]b"), "P:ab");

    // Square brackets that are not BBCode tags stay.
    CHECK_TEXT(convertToText("[WIP] version [1.0] a [b"), "P:[WIP] version [1.0] a [b");
    CHECK_TEXT(convertToText("[url=" + std::string(400, 'u') + "]x[/url]"),
        "P:[url=" + std::string(400, 'u') + "]x");

    // Entities.
    CHECK_TEXT(convertToText("a &amp; b &lt;tag&gt; &quot;q&quot; it&apos;s"), "P:a & b <tag> \"q\" it's");
    CHECK_TEXT(convertToText("C:&#92;dir &#x41;&#66; &#x1F600; &hellip; &ndash; &nbsp;x"),
        "P:C:\\dir AB \xF0\x9F\x98\x80 \xE2\x80\xA6 \xE2\x80\x93 x");
    // Decoded text is not read again, and a decoded bracket is not a tag.
    CHECK_TEXT(convertToText("&amp;lt; &#91;b]x&#91;/b]"), "P:&lt; [b]x[/b]");
    CHECK_TEXT(convertToText("&unknown; &#0; &#xD800; &#x110000; & &amp"),
        "P:&unknown; &#0; &#xD800; &#x110000; & &amp");
    CHECK_TEXT(mb::decodeHtmlEntities("&#92;&#x5C;&#X5c;&copy;"), "\\\\\\\xC2\xA9");

    // The length cap.
    const std::vector<mb::DescriptionBlock> cut = mb::convertDescription("aaaa<br /><br />bbbbbbbb<br /><br />c", 6);
    CHECK_TEXT(describeBlocks(cut), "P:aaaa\nP:bb...");
    CHECK_TEXT(describeBlocks(mb::convertDescription("[list][*]aaaa[*]bbbbbb[*]cc[/list]", 8)),
        "L:aaaa;bbbb...");
    CHECK_TEXT(describeBlocks(mb::convertDescription("a\xC3\xA9\xC3\xA9\xC3\xA9", 3)), "P:a\xC3\xA9\xC3\xA9...");
    std::string long300;
    for (int i = 0; i < 100; ++i)
        long300 += std::string(300, 'x') + "<br /><br />";
    const std::vector<mb::DescriptionBlock> capped = mb::convertDescription(long300);
    std::size_t characters = 0;
    for (const mb::DescriptionBlock& block : capped)
        characters += block.text.size();
    CHECK(characters == mb::kMaxDescriptionCharacters + 3);
    CHECK(!capped.empty() && capped.back().text.ends_with("..."));
    CHECK(capped.size() == 67);
}

void testDetailImageSizeAndUrls()
{
    CHECK((mb::detailImageSize(0) == mb::ImageSize{960, 540}));
    CHECK((mb::detailImageSize(1) == mb::ImageSize{640, 360}));
    CHECK((mb::detailImageSize(4) == mb::ImageSize{640, 360}));
    CHECK(mb::kMaxDetailImages == 5);

    const std::string large = "https://images.nexusmods.com/mod-images/2590/t/large/28/287/287-1.png";
    const std::string picture = "https://staticdelivery.nexusmods.com/mods/2590/images/287/287-1.png";
    mb::ModDetails details;
    CHECK(mb::collectDetailImageUrls(details).empty());
    details.thumbnailLargeUrl = large;
    details.pictureUrl = picture;
    CHECK((mb::collectDetailImageUrls(details) == std::vector<std::string>{large}));
    // The picture is the cover only when there is no usable large thumbnail.
    details.thumbnailLargeUrl.clear();
    CHECK((mb::collectDetailImageUrls(details) == std::vector<std::string>{picture}));
    details.thumbnailLargeUrl = "http://images.nexusmods.com/large.png";
    CHECK((mb::collectDetailImageUrls(details) == std::vector<std::string>{picture}));
    details.thumbnailLargeUrl = "https://images.example.com/large.png";
    CHECK((mb::collectDetailImageUrls(details) == std::vector<std::string>{picture}));

    // Gallery images follow the cover; repeats of the cover and refused hosts are skipped; at most 5.
    details.thumbnailLargeUrl = large;
    const std::vector<std::string> gallery{large, "https://evil.com/a.png", "https://a.nexusmods.com/1.png",
        "https://a.nexusmods.com/1.png", "https://a.nexusmods.com/2.png", "https://a.nexusmods.com/3.png",
        "https://a.nexusmods.com/4.png", "https://a.nexusmods.com/5.png"};
    const std::vector<std::string> urls = mb::collectDetailImageUrls(details, gallery);
    CHECK(urls.size() == 5);
    if (urls.size() == 5) {
        CHECK(urls[0] == large);
        CHECK(urls[1] == "https://a.nexusmods.com/1.png");
        CHECK(urls[4] == "https://a.nexusmods.com/4.png");
    }

    // Hosts of the details images.
    std::string host;
    std::string target;
    CHECK(mb::parseThumbnailUrl(large, host, target));
    CHECK(host == "images.nexusmods.com");
    CHECK(target == "/mod-images/2590/t/large/28/287/287-1.png");
    CHECK(mb::isAllowedThumbnailUrl(
        "https://images.nexusmods.com/mod-images/2590/t/large/28/287/287-1555240315-783971075.png"));
    CHECK(mb::isAllowedThumbnailUrl("https://staticdelivery.nexusmods.com/images/2590/1.png"));
    CHECK(!mb::isAllowedThumbnailUrl("http://images.nexusmods.com/a.png"));
    CHECK(!mb::isAllowedThumbnailUrl("https://images.nexusmods.com.evil.com/a.png"));
}

void testDetailImageLoader()
{
    const std::wstring root = makeTempDirectory() + L"_details";
    const std::wstring directory = root + L"\\details";
    CreateDirectoryW(root.c_str(), nullptr);
    const std::string url0 = "https://images.nexusmods.com/mod-images/2590/t/large/28/7/7-1.png";
    const std::string url1 = "https://images.nexusmods.com/mod-images/2590/t/large/28/7/7-2.png";
    const std::string url8 = "https://images.nexusmods.com/mod-images/2590/t/large/28/8/8-1.png";
    const std::string png = readTestFile(L"data\\thumb_red_blue_64x48.png");
    CHECK(!png.empty());
    const mb::ThumbnailStore store{directory, mb::kMaxDetailImageFiles, true};
    CHECK(store.save(7, url0, mb::ImageFormat::Png, png));
    CHECK(store.save(7, url1, mb::ImageFormat::Png, png));
    CHECK(store.save(8, url8, mb::ImageFormat::Png, png));
    // Images of one mod with other URLs stay.
    CHECK(listDirectory(directory).size() == 3);

    const auto waitForImages = [](mb::DetailImageLoader& loader, std::size_t count) {
        std::vector<mb::ReadyDetailImage> images;
        for (int i = 0; i < 1000 && images.size() < count; ++i) {
            mb::ReadyDetailImage image;
            if (loader.takeReady(image))
                images.push_back(std::move(image));
            else
                Sleep(10);
        }
        return images;
    };

    {
        mb::DetailImageLoader loader{directory, "test"};
        loader.startSession();

        // Cover 960x540, second image 640x360; both as SWF at the start of a session.
        loader.show(7, {url0, url1}, false);
        std::vector<mb::ReadyDetailImage> images = waitForImages(loader, 2);
        CHECK(images.size() == 2);
        if (images.size() == 2) {
            std::sort(images.begin(), images.end(),
                [](const auto& a, const auto& b) { return a.index < b.index; });
            const mb::DecodedThumbnail cover = mb::decodeImage(png, 960, 540);
            const mb::DecodedThumbnail second = mb::decodeImage(png, 640, 360);
            CHECK(cover.ok() && second.ok());
            CHECK(images[0].modId == 7 && images[0].index == 0 && !images[0].bgra);
            const std::vector<std::uint8_t> coverSwf = mb::encodeImageSwf(cover.bgra.data(), 960, 540);
            CHECK(images[0].payload == mb::encodeBase64(coverSwf.data(), coverSwf.size()));
            CHECK(images[1].modId == 7 && images[1].index == 1 && !images[1].bgra);
            const std::vector<std::uint8_t> secondSwf = mb::encodeImageSwf(second.bgra.data(), 640, 360);
            CHECK(images[1].payload == mb::encodeBase64(secondSwf.data(), secondSwf.size()));
            loader.noteSent(false);
        }
        std::vector<std::string> lines = loader.takeLogLines();
        CHECK(countLinesContaining(lines, "first image decode: mod 7") == 1);
        CHECK(countLinesContaining(lines, "source 64x48, target ") == 1);
        CHECK(countLinesContaining(lines, "first image sent as encoded SWF") == 1);
        // The files came from the folder, so there was no download.
        CHECK(countLinesContaining(lines, "first image download") == 0);

        // A newer mod replaces the images of the one before, ready or not.
        loader.show(7, {url0, url1}, false);
        loader.show(8, {url8}, false);
        images = waitForImages(loader, 1);
        Sleep(100);
        mb::ReadyDetailImage extra;
        while (loader.takeReady(extra))
            images.push_back(extra);
        CHECK(images.size() == 1);
        for (const mb::ReadyDetailImage& image : images)
            CHECK(image.modId == 8 && image.index == 0);

        // cancel() drops what is queued or ready.
        loader.show(7, {url0, url1}, false);
        loader.cancel();
        Sleep(150);
        CHECK(!loader.takeReady(extra));

        // A refused URL is logged once and sends nothing.
        loader.show(9, {"http://images.nexusmods.com/9.png"}, false);
        loader.show(9, {"http://images.nexusmods.com/9.png"}, false);
        Sleep(150);
        CHECK(!loader.takeReady(extra));
        lines = loader.takeLogLines();
        CHECK(countLinesContaining(lines, "not an https URL on a nexusmods.com host") == 1);

        // "detail:encoded:" switches to pixels and sends the mod again.
        loader.show(7, {url0}, false);
        images = waitForImages(loader, 1);
        CHECK(images.size() == 1 && !images[0].bgra);
        loader.reportFailure(7, "detail:encoded:loadBytes: Error(1): test reason");
        CHECK(loader.isBgraOnly());
        images = waitForImages(loader, 1);
        CHECK(images.size() == 1);
        if (images.size() == 1) {
            CHECK(images[0].modId == 7 && images[0].index == 0 && images[0].bgra);
            CHECK(images[0].payload.starts_with("960,540,"));
            CHECK(images[0].payload.size() == 8 + 960 * 540 * 4 / 3 * 4);
        }
        lines = loader.takeLogLines();
        CHECK(countLinesContaining(
                  lines, "thumbnailFailed for mod 7: detail:encoded:loadBytes: Error(1): test reason") == 1);
        CHECK(countLinesContaining(lines, "sending bgra pixels from now on") == 1);

        // A pixel failure is logged but not sent again.
        loader.reportFailure(7, "detail:bgra:setPixels: boom");
        Sleep(150);
        CHECK(!loader.takeReady(extra));
        CHECK(countLinesContaining(loader.takeLogLines(), "detail:bgra:setPixels: boom") == 1);

        // The next mod goes out as pixels directly.
        loader.show(8, {url8}, false);
        images = waitForImages(loader, 1);
        CHECK(images.size() == 1 && images[0].bgra && images[0].payload.starts_with("960,540,"));

        // A new movie goes back to encoded SWF, unless the thumbnails already use pixels.
        loader.startSession();
        CHECK(!loader.isBgraOnly());
        loader.show(8, {url8}, true);
        images = waitForImages(loader, 1);
        CHECK(images.size() == 1 && images[0].bgra);
        CHECK(loader.isBgraOnly());
    }

    for (const std::wstring& name : listDirectory(directory))
        DeleteFileW((directory + L"\\" + name).c_str());
    RemoveDirectoryW(directory.c_str());
    RemoveDirectoryW(root.c_str());
}

void testRestRequests()
{
    const mb::RestRequest validate = mb::buildValidateRequest();
    CHECK(validate.method == mb::RestMethod::Get);
    CHECK(validate.target == "/v1/users/validate.json");
    CHECK(validate.body.empty());

    const mb::RestRequest endorsements = mb::buildEndorsementsRequest();
    CHECK(endorsements.method == mb::RestMethod::Get);
    CHECK(endorsements.target == "/v1/user/endorsements.json");
    const mb::RestRequest tracked = mb::buildTrackedModsRequest();
    CHECK(tracked.method == mb::RestMethod::Get);
    CHECK(tracked.target == "/v1/user/tracked_mods.json");

    const mb::RestRequest endorse = mb::buildEndorsementRequest(287, true, "0.0.116");
    CHECK(endorse.method == mb::RestMethod::Post);
    CHECK(endorse.target == "/v1/games/fallout76/mods/287/endorse.json");
    CHECK(endorse.body == "version=0.0.116");
    const mb::RestRequest abstain = mb::buildEndorsementRequest(287, false, "1.0 beta/2");
    CHECK(abstain.method == mb::RestMethod::Post);
    CHECK(abstain.target == "/v1/games/fallout76/mods/287/abstain.json");
    CHECK(abstain.body == "version=1.0%20beta%2F2");
    // No version: no form field.
    CHECK(mb::buildEndorsementRequest(5, true, "").body.empty());

    const mb::RestRequest track = mb::buildTrackingRequest(912, true);
    CHECK(track.method == mb::RestMethod::Post);
    CHECK(track.target == "/v1/user/tracked_mods.json?domain_name=fallout76");
    CHECK(track.body == "mod_id=912");
    const mb::RestRequest untrack = mb::buildTrackingRequest(912, false);
    CHECK(untrack.method == mb::RestMethod::Delete);
    CHECK(untrack.target == track.target);
    CHECK(untrack.body == "mod_id=912");

    CHECK(mb::methodName(mb::RestMethod::Get) == "GET");
    CHECK(mb::methodName(mb::RestMethod::Post) == "POST");
    CHECK(mb::methodName(mb::RestMethod::Delete) == "DELETE");
    CHECK(mb::actionName(mb::ModAction::Endorse) == "endorse");
    CHECK(mb::actionName(mb::ModAction::Abstain) == "abstain");
    CHECK(mb::actionName(mb::ModAction::Track) == "track");
    CHECK(mb::actionName(mb::ModAction::Untrack) == "untrack");
}

void testFormUrlEncode()
{
    CHECK(mb::formUrlEncode("") == "");
    CHECK(mb::formUrlEncode("AZaz09-._~") == "AZaz09-._~");
    CHECK(mb::formUrlEncode("a b&c=d") == "a%20b%26c%3Dd");
    // UTF-8 bytes are encoded one by one.
    CHECK(mb::formUrlEncode("\xC3\xA9") == "%C3%A9");
}

void testRestHeadersAndLogText()
{
    const std::string headers = mb::buildRestHeaders(mb::apiKeyHeader("SECRET-KEY-123"), "0.1.0", false);
    CHECK(headers.find("apikey: SECRET-KEY-123\r\n") != std::string::npos);
    CHECK(headers.find("Application-Name: xScal ModBrowser\r\n") != std::string::npos);
    CHECK(headers.find("Application-Version: 0.1.0\r\n") != std::string::npos);
    CHECK(headers.find("Accept: application/json\r\n") != std::string::npos);
    CHECK(headers.find("Content-Type") == std::string::npos);
    CHECK(mb::buildRestHeaders(mb::apiKeyHeader("SECRET-KEY-123"), "0.1.0", true)
              .find("Content-Type: application/x-www-form-urlencoded\r\n") != std::string::npos);

    // A request holds no key, and its log text names only the method, target and body size.
    const mb::RestRequest track = mb::buildTrackingRequest(912, true);
    CHECK(mb::describeRequest(track) ==
        "POST /v1/user/tracked_mods.json?domain_name=fallout76 (10 body bytes)");
    CHECK(mb::describeRequest(mb::buildValidateRequest()) == "GET /v1/users/validate.json");
}

void testReadValidateResponse()
{
    mb::RestResponse response;
    response.httpStatus = 200;
    response.body = readTestFile(L"data\\account_validate.json");
    CHECK(!response.body.empty());
    mb::AccountInfo account = mb::readValidateResponse(response);
    CHECK(account.loggedIn);
    CHECK(account.name == "VaultDweller76");
    CHECK(!account.premium);
    CHECK(account.error.empty());

    response.body = readTestFile(L"data\\account_validate_premium.json");
    account = mb::readValidateResponse(response);
    CHECK(account.loggedIn && account.premium && account.name == "Overseer");

    // The key in the response never goes into the account.
    CHECK(mb::writeAccountJson(account).find("SECRET") == std::string::npos);

    response.httpStatus = 401;
    response.body = "{\"message\":\"Please provide a valid API Key\"}";
    account = mb::readValidateResponse(response);
    CHECK(!account.loggedIn && account.name.empty());
    CHECK(account.error == "API key rejected by Nexus");

    response.httpStatus = 429;
    account = mb::readValidateResponse(response);
    CHECK(!account.loggedIn && account.error == "Nexus rate limit reached");

    response.httpStatus = 200;
    response.body = "<html>proxy</html>";
    account = mb::readValidateResponse(response);
    CHECK(!account.loggedIn && account.error == "Nexus returned no user name");
    response.body = "{\"user_id\":1,\"is_premium\":true}";
    CHECK(!mb::readValidateResponse(response).loggedIn);

    mb::RestResponse failed;
    failed.networkError = "WinHttpSendRequest failed with error 12007";
    account = mb::readValidateResponse(failed);
    CHECK(!account.loggedIn);
    CHECK(account.error == "Nexus request failed: WinHttpSendRequest failed with error 12007");
}

void testParseEndorsementsAndTracked()
{
    const mb::ModIdList endorsements =
        mb::parseEndorsements(readTestFile(L"data\\account_endorsements.json"), mb::kFallout76Domain);
    CHECK(endorsements.error.empty());
    // 287 and 300 are endorsed for fallout76; 1421 abstained, 88 undecided, 5 is another game.
    CHECK(endorsements.modIds == (std::set<std::int64_t>{287, 300}));

    const mb::ModIdList skyrim = mb::parseEndorsements(
        readTestFile(L"data\\account_endorsements.json"), "skyrimspecialedition");
    CHECK(skyrim.modIds == (std::set<std::int64_t>{5}));

    const mb::ModIdList tracked =
        mb::parseTrackedMods(readTestFile(L"data\\account_tracked_mods.json"), mb::kFallout76Domain);
    CHECK(tracked.error.empty());
    CHECK(tracked.modIds == (std::set<std::int64_t>{287, 912}));

    CHECK(mb::parseTrackedMods("[]", mb::kFallout76Domain).error.empty());
    CHECK(mb::parseTrackedMods("[]", mb::kFallout76Domain).modIds.empty());
    CHECK(!mb::parseTrackedMods("{\"message\":\"x\"}", mb::kFallout76Domain).error.empty());
    CHECK(!mb::parseTrackedMods("not json", mb::kFallout76Domain).error.empty());
    // An entry without a mod_id makes the list unreadable and drops what was read before it.
    const mb::ModIdList broken = mb::parseEndorsements(
        "[{\"mod_id\":1,\"domain_name\":\"fallout76\",\"status\":\"Endorsed\"},{\"domain_name\":\"fallout76\"}]",
        mb::kFallout76Domain);
    CHECK(!broken.error.empty() && broken.modIds.empty());
}

void testViewerAccountActionJson()
{
    mb::ViewerState state;
    CHECK(mb::writeViewerStateJson(state) == "{\"endorsed\":[],\"tracked\":[]}");
    state.endorsed = {300, 287};
    state.tracked = {912};
    CHECK(mb::writeViewerStateJson(state) == "{\"endorsed\":[287,300],\"tracked\":[912]}");

    mb::AccountInfo account;
    CHECK(mb::writeAccountJson(account) == "{\"loggedIn\":false,\"name\":\"\",\"premium\":false,\"error\":\"\",\"loginAvailable\":false,\"loginPending\":false,\"canLogOut\":false}");
    CHECK(account == mb::accountWithoutKey());
    account.loggedIn = true;
    account.name = "Vault \"Dweller\"";
    CHECK(mb::writeAccountJson(account) ==
        "{\"loggedIn\":true,\"name\":\"Vault \\\"Dweller\\\"\",\"premium\":false,\"error\":\"\",\"loginAvailable\":false,\"loginPending\":false,\"canLogOut\":false}");
    account.premium = true;
    CHECK(mb::writeAccountJson(account).find("\"premium\":true") != std::string::npos);
    account = {};
    account.error = "API key rejected by Nexus";
    CHECK(mb::writeAccountJson(account) ==
        "{\"loggedIn\":false,\"name\":\"\",\"premium\":false,\"error\":\"API key rejected by Nexus\",\"loginAvailable\":false,\"loginPending\":false,\"canLogOut\":false}");

    CHECK(mb::writeActionResultJson(287, mb::ModAction::Endorse, true, "") ==
        "{\"modId\":287,\"action\":\"endorse\",\"ok\":true,\"error\":\"\"}");
    CHECK(mb::writeActionResultJson(287, mb::ModAction::Abstain, true, "") ==
        "{\"modId\":287,\"action\":\"abstain\",\"ok\":true,\"error\":\"\"}");
    CHECK(mb::writeActionResultJson(5, mb::ModAction::Track, true, "") ==
        "{\"modId\":5,\"action\":\"track\",\"ok\":true,\"error\":\"\"}");
    CHECK(mb::writeActionResultJson(5, mb::ModAction::Untrack, false, "No \"such\" mod") ==
        "{\"modId\":5,\"action\":\"untrack\",\"ok\":false,\"error\":\"No \\\"such\\\" mod\"}");
}

void testMapRestError()
{
    mb::RestResponse response;
    response.httpStatus = 401;
    response.body = "{\"message\":\"Please provide a valid API Key\"}";
    CHECK(mb::mapRestError(response) == "API key rejected by Nexus");
    response.httpStatus = 429;
    response.body = "{\"message\":\"You have exceeded your daily rate limit\"}";
    CHECK(mb::mapRestError(response) == "Nexus rate limit reached");

    // The text of a Nexus error body is passed through.
    response.httpStatus = 403;
    response.body = readTestFile(L"data\\account_error_not_downloaded.json");
    CHECK(mb::mapRestError(response) ==
        "You have not downloaded this mod from this game, so you can not endorse it.");
    response.body = "{\"message\":\"  padded  \\n\"}";
    CHECK(mb::mapRestError(response) == "padded");
    response.body = "{\"error\":\"Mod not found\"}";
    CHECK(mb::mapRestError(response) == "Mod not found");
    // "message" wins over "error".
    response.body = "{\"error\":\"second\",\"message\":\"first\"}";
    CHECK(mb::mapRestError(response) == "first");

    // Text without a message: the status.
    response.httpStatus = 404;
    response.body = "<html>Not Found</html>";
    CHECK(mb::mapRestError(response) == "Nexus returned HTTP 404");
    response.body = "{\"message\":\"\"}";
    CHECK(mb::mapRestError(response) == "Nexus returned HTTP 404");
    response.body = "[]";
    CHECK(mb::mapRestError(response) == "Nexus returned HTTP 404");
    response.httpStatus = 500;
    response.body.clear();
    CHECK(mb::mapRestError(response) == "Nexus returned HTTP 500");

    // Cut to 200 characters; a multi-byte character is never split.
    response.httpStatus = 400;
    response.body = "{\"message\":\"" + std::string(300, 'a') + "\"}";
    CHECK(mb::mapRestError(response) == std::string(200, 'a'));
    std::string accents;
    for (int i = 0; i < 250; ++i)
        accents += "\xC3\xA9";
    response.body = "{\"message\":\"" + accents + "\"}";
    CHECK(mb::mapRestError(response).size() == 400);
    CHECK(mb::mapRestError(response).substr(398) == "\xC3\xA9");

    mb::RestResponse network;
    network.networkError = "WinHttpReceiveResponse failed with error 12002";
    CHECK(mb::mapRestError(network) ==
        "Nexus request failed: WinHttpReceiveResponse failed with error 12002");

    CHECK(mb::isSuccessStatus(200));
    CHECK(mb::isSuccessStatus(201));
    CHECK(!mb::isSuccessStatus(0));
    CHECK(!mb::isSuccessStatus(204));
    CHECK(!mb::isSuccessStatus(403));
}

void testPadYButton()
{
    mb::PadButtons none;
    mb::PadButtons yHeld;
    yHeld.y = true;
    const mb::PadButtons pressed = mb::pressedSince(none, yHeld);
    CHECK(pressed.y && !pressed.x && !pressed.leftShoulder);
    CHECK(mb::pressedSince(yHeld, yHeld) == none);
    CHECK(mb::pressedSince(yHeld, none) == none);
    CHECK(std::string{mb::kYButtonName} == "YButton");
}

// Answers the requests of an AccountWorker from a table and records what was asked.
struct FakeNexus final {
    std::map<std::string, mb::RestResponse> answers;
    std::vector<mb::RestRequest> requests;
    std::uint64_t nowMs{1000};

    mb::AccountWorker makeWorker(const std::string& apiKey)
    {
        return mb::AccountWorker{[apiKey] { return !apiKey.empty(); },
            [this](const mb::RestRequest& request) {
                requests.push_back(request);
                const std::string key = std::string{mb::methodName(request.method)} + " " + request.target;
                const auto found = answers.find(key);
                if (found == answers.end()) {
                    mb::RestResponse missing;
                    missing.httpStatus = 404;
                    return missing;
                }
                return found->second;
            },
            [this] { return nowMs; }};
    }
};

mb::RestResponse okResponse(int status, std::string body, std::int64_t daily = -1, std::int64_t hourly = -1)
{
    mb::RestResponse response;
    response.httpStatus = status;
    response.body = std::move(body);
    response.dailyRemaining = daily;
    response.hourlyRemaining = hourly;
    return response;
}

void runAllJobs(mb::AccountWorker& worker)
{
    while (worker.runNextJob()) {
    }
}

bool anyLineContains(const std::vector<std::string>& lines, std::string_view text)
{
    return std::any_of(lines.begin(), lines.end(),
        [&](const std::string& line) { return line.find(text) != std::string::npos; });
}

void fillSignedInAnswers(FakeNexus& nexus)
{
    nexus.answers["GET /v1/users/validate.json"] =
        okResponse(200, readTestFile(L"data\\account_validate.json"), -1, -1);
    nexus.answers["GET /v1/user/endorsements.json"] =
        okResponse(200, readTestFile(L"data\\account_endorsements.json"), 2499, 99);
    nexus.answers["GET /v1/user/tracked_mods.json"] =
        okResponse(200, readTestFile(L"data\\account_tracked_mods.json"), 2498, 98);
}

void testAccountWorkerWithoutKey()
{
    FakeNexus nexus;
    mb::AccountWorker worker = nexus.makeWorker("");
    std::uint64_t seen = 0;
    const auto account = worker.takeAccountIfChanged(seen);
    CHECK(account.has_value() && !account->account.loggedIn && account->account.error.empty());
    CHECK(!worker.takeAccountIfChanged(seen).has_value());
    worker.queueValidation();
    CHECK(!worker.runNextJob());
    CHECK(nexus.requests.empty());
    std::uint64_t viewerSeen = 0;
    CHECK(!worker.takeViewerStateIfChanged(viewerSeen).has_value());

    // Actions are answered with an error and send nothing.
    worker.queueEndorsement(287, true, "1.0");
    worker.queueTracking(287, true);
    runAllJobs(worker);
    CHECK(nexus.requests.empty());
    const std::vector<mb::ActionResult> results = worker.takeActionResults();
    CHECK(results.size() == 2);
    if (results.size() == 2) {
        CHECK(!results[0].ok && results[0].error == "Not logged in to Nexus");
        CHECK(results[0].action == mb::ModAction::Endorse && results[0].modId == 287);
        CHECK(results[1].action == mb::ModAction::Track);
    }
    // A later window does not try to log in.
    nexus.nowMs += mb::kViewerRefreshIntervalMs * 2;
    worker.queueViewerRefreshIfStale();
    CHECK(!worker.runNextJob());
}

void testAccountWorkerSignIn()
{
    FakeNexus nexus;
    fillSignedInAnswers(nexus);
    mb::AccountWorker worker = nexus.makeWorker("SECRET-KEY-123");
    std::uint64_t accountSeen = 0;
    std::uint64_t viewerSeen = 0;
    // Nothing is known before the validation ran.
    CHECK(!worker.takeAccountIfChanged(accountSeen).has_value());
    CHECK(!worker.takeViewerStateIfChanged(viewerSeen).has_value());

    worker.queueValidation();
    runAllJobs(worker);
    CHECK(nexus.requests.size() == 3);
    if (nexus.requests.size() == 3) {
        CHECK(nexus.requests[0].target == "/v1/users/validate.json");
        CHECK(nexus.requests[1].target == "/v1/user/endorsements.json");
        CHECK(nexus.requests[2].target == "/v1/user/tracked_mods.json");
    }

    const auto account = worker.takeAccountIfChanged(accountSeen);
    CHECK(account.has_value() && account->account.loggedIn && account->account.name == "VaultDweller76");
    const auto viewer = worker.takeViewerStateIfChanged(viewerSeen);
    CHECK(viewer.has_value());
    if (viewer)
        CHECK(mb::writeViewerStateJson(viewer->state) == "{\"endorsed\":[287,300],\"tracked\":[287,912]}");
    // A second take with the same version returns nothing; a new movie starts at 0 and gets it again.
    CHECK(!worker.takeAccountIfChanged(accountSeen).has_value());
    std::uint64_t newMovieSeen = 0;
    CHECK(worker.takeAccountIfChanged(newMovieSeen).has_value());

    const std::vector<std::string> lines = worker.takeLogLines();
    CHECK(anyLineContains(lines, "[account] logged in as VaultDweller76 (premium no)"));
    CHECK(anyLineContains(lines, "[viewer] fallout76: 2 endorsed, 2 tracked"));
    // The headers of the endorsement answer were the first with rate limit values; they are
    // logged once, and 99 left in the hour is under the low limit so the tracked answer logs too.
    CHECK(anyLineContains(lines, "[account] rate limit remaining: daily 2499, hourly 99"));
    CHECK(anyLineContains(lines, "[account] rate limit remaining: daily 2498, hourly 98"));
    for (const std::string& line : lines)
        CHECK(line.find("SECRET") == std::string::npos);
}

void testAccountWorkerRateLimitLogging()
{
    FakeNexus nexus;
    fillSignedInAnswers(nexus);
    nexus.answers["GET /v1/user/endorsements.json"] =
        okResponse(200, "[]", 2400, 90 + 10);
    nexus.answers["GET /v1/user/tracked_mods.json"] =
        okResponse(200, "[]", 2399, 500);
    mb::AccountWorker worker = nexus.makeWorker("SECRET-KEY-123");
    worker.queueValidation();
    runAllJobs(worker);
    std::vector<std::string> lines = worker.takeLogLines();
    // Both limits are above 99: the first answer is logged, the second is not.
    CHECK(anyLineContains(lines, "daily 2400, hourly 100"));
    CHECK(!anyLineContains(lines, "daily 2399"));

    // A later answer with fewer than 100 left is logged.
    nexus.answers["POST /v1/user/tracked_mods.json?domain_name=fallout76"] =
        okResponse(201, "{\"message\":\"Mod is now being tracked\"}", 55, 4000);
    worker.queueTracking(5, true);
    runAllJobs(worker);
    lines = worker.takeLogLines();
    CHECK(anyLineContains(lines, "[account] rate limit remaining: daily 55, hourly 4000"));
}

void testAccountWorkerKeyRejected()
{
    FakeNexus nexus;
    nexus.answers["GET /v1/users/validate.json"] =
        okResponse(401, "{\"message\":\"Please provide a valid API Key\"}");
    mb::AccountWorker worker = nexus.makeWorker("WRONG");
    worker.queueValidation();
    runAllJobs(worker);
    CHECK(nexus.requests.size() == 1);
    std::uint64_t seen = 0;
    const auto account = worker.takeAccountIfChanged(seen);
    CHECK(account.has_value());
    if (account)
        CHECK(mb::writeAccountJson(account->account) ==
            "{\"loggedIn\":false,\"name\":\"\",\"premium\":false,\"error\":\"API key rejected by Nexus\",\"loginAvailable\":false,\"loginPending\":false,\"canLogOut\":false}");
    std::uint64_t viewerSeen = 0;
    CHECK(!worker.takeViewerStateIfChanged(viewerSeen).has_value());
    CHECK(anyLineContains(worker.takeLogLines(), "[account] validation failed: API key rejected by Nexus"));

    // A rejected key is not sent again when a window opens.
    nexus.nowMs += mb::kViewerRefreshIntervalMs * 2;
    worker.queueViewerRefreshIfStale();
    CHECK(!worker.runNextJob());
}

void testAccountWorkerValidationRetry()
{
    FakeNexus nexus;
    mb::RestResponse down;
    down.networkError = "WinHttpSendRequest failed with error 12007";
    nexus.answers["GET /v1/users/validate.json"] = down;
    mb::AccountWorker worker = nexus.makeWorker("SECRET-KEY-123");
    worker.queueValidation();
    runAllJobs(worker);
    std::uint64_t seen = 0;
    const auto first = worker.takeAccountIfChanged(seen);
    CHECK(first.has_value() && !first->account.loggedIn && !first->account.error.empty());

    // Opening the window within 5 minutes does nothing; after that the key is validated again.
    nexus.nowMs += mb::kViewerRefreshIntervalMs - 1;
    worker.queueViewerRefreshIfStale();
    CHECK(!worker.runNextJob());
    nexus.nowMs += 1;
    fillSignedInAnswers(nexus);
    worker.queueViewerRefreshIfStale();
    worker.queueViewerRefreshIfStale();
    runAllJobs(worker);
    // The second call found a load already queued: validate, endorsements and tracked once each.
    CHECK(nexus.requests.size() == 4);
    const auto second = worker.takeAccountIfChanged(seen);
    CHECK(second.has_value() && second->account.loggedIn);
}

void testAccountWorkerViewerRefresh()
{
    FakeNexus nexus;
    fillSignedInAnswers(nexus);
    mb::AccountWorker worker = nexus.makeWorker("SECRET-KEY-123");
    worker.queueValidation();
    runAllJobs(worker);
    nexus.requests.clear();
    (void)worker.takeLogLines();

    // Less than 5 minutes after the first load: no request.
    nexus.nowMs += mb::kViewerRefreshIntervalMs - 1;
    worker.queueViewerRefreshIfStale();
    CHECK(!worker.runNextJob());

    nexus.nowMs += 1;
    nexus.answers["GET /v1/user/endorsements.json"] = okResponse(200, "[]");
    worker.queueViewerRefreshIfStale();
    worker.queueViewerRefreshIfStale();
    runAllJobs(worker);
    CHECK(nexus.requests.size() == 2);
    std::uint64_t viewerSeen = 0;
    const auto viewer = worker.takeViewerStateIfChanged(viewerSeen);
    CHECK(viewer.has_value());
    if (viewer)
        CHECK(mb::writeViewerStateJson(viewer->state) == "{\"endorsed\":[],\"tracked\":[287,912]}");

    // The load just made started the next 5 minute period.
    nexus.requests.clear();
    nexus.nowMs += mb::kViewerRefreshIntervalMs - 1;
    worker.queueViewerRefreshIfStale();
    CHECK(!worker.runNextJob());

    // One list failing keeps the old part and still logs the failure.
    nexus.nowMs += 1;
    nexus.answers["GET /v1/user/tracked_mods.json"] = okResponse(500, "oops");
    nexus.answers["GET /v1/user/endorsements.json"] =
        okResponse(200, readTestFile(L"data\\account_endorsements.json"));
    worker.queueViewerRefreshIfStale();
    runAllJobs(worker);
    std::uint64_t seenAfter = 0;
    const auto after = worker.takeViewerStateIfChanged(seenAfter);
    CHECK(after.has_value());
    if (after)
        CHECK(mb::writeViewerStateJson(after->state) == "{\"endorsed\":[287,300],\"tracked\":[287,912]}");
    CHECK(anyLineContains(worker.takeLogLines(), "[viewer] tracked mods request failed: Nexus returned HTTP 500"));
}

void testAccountWorkerActions()
{
    FakeNexus nexus;
    fillSignedInAnswers(nexus);
    mb::AccountWorker worker = nexus.makeWorker("SECRET-KEY-123");
    worker.queueValidation();
    runAllJobs(worker);
    std::uint64_t accountSeen = 0;
    std::uint64_t viewerSeen = 0;
    (void)worker.takeAccountIfChanged(accountSeen);
    (void)worker.takeViewerStateIfChanged(viewerSeen);
    (void)worker.takeLogLines();
    nexus.requests.clear();

    // Endorse mod 4: POST with the version, success adds it to the viewer state.
    nexus.answers["POST /v1/games/fallout76/mods/4/endorse.json"] =
        okResponse(200, "{\"status\":\"Endorsed\",\"message\":\"Endorsed\"}");
    worker.queueEndorsement(4, true, "2.1");
    runAllJobs(worker);
    CHECK(nexus.requests.size() == 1);
    if (!nexus.requests.empty())
        CHECK(nexus.requests[0].body == "version=2.1");
    std::vector<mb::ActionResult> results = worker.takeActionResults();
    CHECK(results.size() == 1);
    if (!results.empty()) {
        CHECK(results[0].ok && results[0].error.empty());
        CHECK(mb::writeActionResultJson(results[0].modId, results[0].action, results[0].ok,
                  results[0].error) == "{\"modId\":4,\"action\":\"endorse\",\"ok\":true,\"error\":\"\"}");
    }
    auto viewer = worker.takeViewerStateIfChanged(viewerSeen);
    CHECK(viewer.has_value() && viewer->state.endorsed.count(4) == 1);

    // Abstain removes it again.
    nexus.answers["POST /v1/games/fallout76/mods/287/abstain.json"] = okResponse(200, "{}");
    worker.queueEndorsement(287, false, "0.0.116");
    runAllJobs(worker);
    viewer = worker.takeViewerStateIfChanged(viewerSeen);
    CHECK(viewer.has_value() && viewer->state.endorsed.count(287) == 0 && viewer->state.endorsed.count(4) == 1);
    CHECK(worker.takeActionResults().size() == 1);

    // Nexus refuses an endorsement: its message is the error and the state does not change.
    nexus.answers["POST /v1/games/fallout76/mods/9/endorse.json"] =
        okResponse(403, readTestFile(L"data\\account_error_not_downloaded.json"));
    worker.queueEndorsement(9, true, "1.0");
    runAllJobs(worker);
    results = worker.takeActionResults();
    CHECK(results.size() == 1);
    if (!results.empty()) {
        CHECK(!results[0].ok);
        CHECK(results[0].error ==
            "You have not downloaded this mod from this game, so you can not endorse it.");
    }
    CHECK(!worker.takeViewerStateIfChanged(viewerSeen).has_value());

    // Track: 201 for a new entry; untrack: DELETE with the form body.
    nexus.requests.clear();
    nexus.answers["POST /v1/user/tracked_mods.json?domain_name=fallout76"] =
        okResponse(201, "{\"message\":\"Mod is now being tracked\"}");
    nexus.answers["DELETE /v1/user/tracked_mods.json?domain_name=fallout76"] =
        okResponse(200, "{\"message\":\"Mod no longer being tracked\"}");
    worker.queueTracking(33, true);
    worker.queueTracking(912, false);
    runAllJobs(worker);
    CHECK(nexus.requests.size() == 2);
    if (nexus.requests.size() == 2) {
        CHECK(nexus.requests[0].method == mb::RestMethod::Post && nexus.requests[0].body == "mod_id=33");
        CHECK(nexus.requests[1].method == mb::RestMethod::Delete && nexus.requests[1].body == "mod_id=912");
    }
    results = worker.takeActionResults();
    CHECK(results.size() == 2 && results[0].ok && results[1].ok);
    viewer = worker.takeViewerStateIfChanged(viewerSeen);
    CHECK(viewer.has_value() && viewer->state.tracked == (std::set<std::int64_t>{33, 287}));

    // A rate limit answer.
    nexus.answers["POST /v1/user/tracked_mods.json?domain_name=fallout76"] =
        okResponse(429, "{\"message\":\"Rate limit exceeded\"}", 0, 0);
    worker.queueTracking(34, true);
    runAllJobs(worker);
    results = worker.takeActionResults();
    CHECK(results.size() == 1 && !results[0].ok && results[0].error == "Nexus rate limit reached");
    const std::vector<std::string> lines = worker.takeLogLines();
    CHECK(anyLineContains(lines, "[viewer] endorse mod 4: ok"));
    CHECK(anyLineContains(lines, "[viewer] abstain mod 287: ok"));
    CHECK(anyLineContains(lines,
        "[viewer] endorse mod 9 failed: You have not downloaded this mod from this game, so you can not endorse it."));
    CHECK(anyLineContains(lines, "[viewer] track mod 33: ok"));
    CHECK(anyLineContains(lines, "[viewer] untrack mod 912: ok"));
    CHECK(anyLineContains(lines, "[viewer] track mod 34 failed: Nexus rate limit reached"));
    CHECK(anyLineContains(lines, "[account] rate limit remaining: daily 0, hourly 0"));
    for (const std::string& line : lines)
        CHECK(line.find("SECRET") == std::string::npos);
}

// ---------------------------------------------------------------- archives




// Names of the files and folders directly inside the directory, sorted.
std::vector<std::wstring> listDirectoryNames(const std::wstring& directory)
{
    std::vector<std::wstring> names;
    WIN32_FIND_DATAW data;
    const HANDLE find = FindFirstFileW((directory + L"\\*").c_str(), &data);
    if (find == INVALID_HANDLE_VALUE)
        return names;
    do {
        const std::wstring name = data.cFileName;
        if (name != L"." && name != L"..")
            names.push_back(name);
    } while (FindNextFileW(find, &data));
    FindClose(find);
    std::sort(names.begin(), names.end());
    return names;
}

void removeDirectoryTree(const std::wstring& directory)
{
    for (const std::wstring& name : listDirectoryNames(directory)) {
        const std::wstring path = directory + L"\\" + name;
        if (GetFileAttributesW(path.c_str()) & FILE_ATTRIBUTE_DIRECTORY)
            removeDirectoryTree(path);
        else
            DeleteFileW(path.c_str());
    }
    RemoveDirectoryW(directory.c_str());
}

// Same bytes as pattern() in tests/data/make_archives.py.
std::string archivePattern(std::size_t size, int step)
{
    std::string bytes(size, '\0');
    for (std::size_t i = 0; i < size; ++i)
        bytes[i] = static_cast<char>((i * static_cast<std::size_t>(step) + 3) & 0xFF);
    return bytes;
}

constexpr std::size_t kNoEntry = static_cast<std::size_t>(-1);

std::size_t findEntry(const mb::ArchiveListing& listing, const std::string& path)
{
    for (std::size_t i = 0; i < listing.entries.size(); ++i) {
        if (listing.entries[i].path == path)
            return i;
    }
    return kNoEntry;
}

mb::ArchiveListing makeListing(const std::vector<std::string>& paths)
{
    mb::ArchiveListing listing;
    listing.format = mb::ArchiveFormat::Zip;
    for (const std::string& path : paths) {
        mb::ArchiveEntry entry;
        entry.path = path;
        entry.size = 10;
        entry.isDirectory = !path.empty() && path.back() == '/';
        listing.entries.push_back(entry);
    }
    return listing;
}

// 12 header bytes (the file starts with NUL bytes, so the literal needs its length), then
// the pattern; same layout as FILES in tests/data/make_archives.py.
std::string ba2Header(const char* kind)
{
    return std::string{"BTDX\x01\0\0\0", 8} + kind;
}

const std::string kMainBa2 = ba2Header("GNRL") + archivePattern(3000, 7);
const std::string kCafeBa2 = ba2Header("GNRL") + archivePattern(100, 11);
const std::string kBigBa2 = ba2Header("DX10") + archivePattern(3000000, 13);

void testArchiveFormats()
{
    CHECK(mb::detectArchiveFormat(archivePath(L"sample.zip")) == mb::ArchiveFormat::Zip);
    CHECK(mb::detectArchiveFormat(archivePath(L"sample.7z")) == mb::ArchiveFormat::SevenZip);
    CHECK(mb::detectArchiveFormat(archivePath(L"test_read_format_rar.rar")) == mb::ArchiveFormat::Rar);
    CHECK(mb::detectArchiveFormat(archivePath(L"test_read_format_rar5_stored.rar"))
        == mb::ArchiveFormat::Rar);
    CHECK(mb::detectArchiveFormat(archivePath(L"not_an_archive.zip")) == mb::ArchiveFormat::Unknown);
    CHECK(mb::detectArchiveFormat(archivePath(L"missing.zip")) == mb::ArchiveFormat::Unknown);

    // The extension does not matter.
    const std::wstring directory = makeTempDirectory() + L"_formats";
    CreateDirectoryW(directory.c_str(), nullptr);
    CHECK(writeWholeFile(directory + L"\\seven.zip", readWholeFile(archivePath(L"sample.7z"))));
    CHECK(writeWholeFile(directory + L"\\zip.rar", readWholeFile(archivePath(L"sample.zip"))));
    CHECK(mb::detectArchiveFormat(directory + L"\\seven.zip") == mb::ArchiveFormat::SevenZip);
    CHECK(mb::detectArchiveFormat(directory + L"\\zip.rar") == mb::ArchiveFormat::Zip);
    removeDirectoryTree(directory);

    const mb::ArchiveListing notArchive = mb::listArchive(archivePath(L"not_an_archive.zip"));
    CHECK(notArchive.format == mb::ArchiveFormat::Unknown);
    CHECK(!notArchive.error.empty());
    CHECK(notArchive.entries.empty());
    const mb::ArchiveListing missing = mb::listArchive(archivePath(L"missing.zip"));
    CHECK(!missing.error.empty());
}

// sample.zip and sample.7z hold the same files; 7z orders its entries differently.
void checkSampleListing(const mb::ArchiveListing& listing, mb::ArchiveFormat format)
{
    CHECK(listing.error.empty());
    CHECK(listing.format == format);
    CHECK(listing.entries.size() == 9);

    const std::size_t mainBa2 = findEntry(listing, "Data/TestMod - Main.ba2");
    CHECK(mainBa2 != kNoEntry);
    if (mainBa2 != kNoEntry) {
        CHECK(listing.entries[mainBa2].size == kMainBa2.size());
        CHECK(!listing.entries[mainBa2].isDirectory);
    }
    const std::size_t big = findEntry(listing, "Extras/Nested/Big - Textures.BA2");
    CHECK(big != kNoEntry);
    if (big != kNoEntry)
        CHECK(listing.entries[big].size == kBigBa2.size());
    const std::size_t cafe = findEntry(listing, "Data/Caf\xC3\xA9 Mod.ba2");
    CHECK(cafe != kNoEntry);
    const std::size_t empty = findEntry(listing, "Data/empty.txt");
    CHECK(empty != kNoEntry);
    if (empty != kNoEntry)
        CHECK(listing.entries[empty].size == 0);
    CHECK(findEntry(listing, "readme.txt") != kNoEntry);
    CHECK(findEntry(listing, "dxgi.dll") != kNoEntry);

    // The directory entries are listed with isDirectory set; ZIP keeps the trailing slash.
    int directories = 0;
    for (const mb::ArchiveEntry& entry : listing.entries) {
        if (entry.isDirectory) {
            ++directories;
            CHECK(entry.size == 0);
        }
    }
    CHECK(directories == 3);

    const mb::Ba2Plan plan = mb::planBa2Install(listing);
    CHECK(plan.error.empty());
    CHECK(plan.ba2Indexes.size() == 3);
    CHECK(plan.ba2Names.size() == 3);
    std::set<std::string> names{plan.ba2Names.begin(), plan.ba2Names.end()};
    CHECK(names.count("TestMod - Main.ba2") == 1);
    CHECK(names.count("Caf\xC3\xA9 Mod.ba2") == 1);
    CHECK(names.count("Big - Textures.BA2") == 1);
    for (std::size_t i = 0; i < plan.ba2Indexes.size() && i < plan.ba2Names.size(); ++i) {
        const std::string& path = listing.entries[plan.ba2Indexes[i]].path;
        CHECK(path.substr(path.size() - plan.ba2Names[i].size()) == plan.ba2Names[i]);
    }
    std::set<std::string> skipped{plan.skipped.begin(), plan.skipped.end()};
    CHECK(plan.skipped.size() == 3);
    CHECK(skipped.count("readme.txt") == 1);
    CHECK(skipped.count("dxgi.dll") == 1);
    CHECK(skipped.count("Data/empty.txt") == 1);
}

void testListZipAnd7z()
{
    checkSampleListing(mb::listArchive(archivePath(L"sample.zip")), mb::ArchiveFormat::Zip);
    checkSampleListing(mb::listArchive(archivePath(L"sample.7z")), mb::ArchiveFormat::SevenZip);
}

void testListRar()
{
    // RAR 4 archive: the symbolic link "testlink" is not listed.
    const mb::ArchiveListing rar4 = mb::listArchive(archivePath(L"test_read_format_rar.rar"));
    CHECK(rar4.error.empty());
    CHECK(rar4.format == mb::ArchiveFormat::Rar);
    CHECK(rar4.entries.size() == 4);
    if (rar4.entries.size() == 4) {
        CHECK(rar4.entries[0].path == "test.txt");
        CHECK(rar4.entries[0].size == 20);
        CHECK(!rar4.entries[0].isDirectory);
        CHECK(rar4.entries[1].path == "testdir/test.txt");
        CHECK(rar4.entries[2].path == "testdir");
        CHECK(rar4.entries[2].isDirectory);
        CHECK(rar4.entries[3].path == "testemptydir");
        CHECK(rar4.entries[3].isDirectory);
    }
    CHECK(findEntry(rar4, "testlink") == kNoEntry);

    const mb::ArchiveListing stored = mb::listArchive(archivePath(L"test_read_format_rar5_stored.rar"));
    CHECK(stored.error.empty());
    CHECK(stored.entries.size() == 1);
    if (stored.entries.size() == 1) {
        CHECK(stored.entries[0].path == "helloworld.txt");
        CHECK(stored.entries[0].size == 29);
    }

    const mb::ArchiveListing compressed = mb::listArchive(archivePath(L"test_read_format_rar5_compressed.rar"));
    CHECK(compressed.error.empty());
    CHECK(compressed.entries.size() == 1);
    if (compressed.entries.size() == 1) {
        CHECK(compressed.entries[0].path == "test.bin");
        CHECK(compressed.entries[0].size == 1200);
    }

    // Four small files; b.txt and d.txt are encrypted, the names are readable.
    const mb::ArchiveListing encrypted = mb::listArchive(archivePath(L"test_read_format_rar5_encrypted.rar"));
    CHECK(encrypted.error.empty());
    CHECK(encrypted.entries.size() == 4);

    // Encrypted file names: the entry table cannot be read.
    const mb::ArchiveListing hidden =
        mb::listArchive(archivePath(L"test_read_format_rar5_encrypted_filenames.rar"));
    CHECK(hidden.error == "Archive is password protected");
    CHECK(hidden.entries.empty());

    // None of the RAR samples holds a .ba2 file.
    const mb::Ba2Plan plan = mb::planBa2Install(rar4);
    CHECK(plan.error.empty());
    CHECK(plan.ba2Indexes.empty());
    CHECK(plan.skipped.size() == 2);
}

void testPlanBa2Install()
{
    {
        const mb::Ba2Plan plan = mb::planBa2Install(makeListing({"Data/", "A - Main.ba2",
            "sub\\B - Textures.BA2", "deep/er/c.Ba2", "Data/a.ba2.txt", "Data/list.txt", "Folder.ba2/"}));
        CHECK(plan.error.empty());
        CHECK((plan.ba2Indexes == std::vector<std::size_t>{1, 2, 3}));
        CHECK((plan.ba2Names == std::vector<std::string>{"A - Main.ba2", "B - Textures.BA2", "c.Ba2"}));
        CHECK((plan.skipped == std::vector<std::string>{"Data/a.ba2.txt", "Data/list.txt"}));
    }
    {
        const mb::Ba2Plan plan = mb::planBa2Install(makeListing({"readme.txt", "x.dll"}));
        CHECK(plan.error.empty());
        CHECK(plan.ba2Indexes.empty());
        CHECK(plan.skipped.size() == 2);
    }
    // An unusable .ba2 name fails the whole plan and leaves no indexes.
    const char* const badPaths[] = {
        "SeventySix - Foo.ba2",
        "Data/seventysix - Interface.BA2",
        "../x.ba2",
        "Data/../x.ba2",
        "..\\x.ba2",
        "C:\\x.ba2",
        "Data/a:b.ba2",
        "Data/ctl\x01.ba2",
        "Data/what?.ba2",
        "Data/.ba2",
        "NUL.ba2",
        "Data/com1.ba2",
    };
    for (const char* bad : badPaths) {
        const mb::Ba2Plan plan = mb::planBa2Install(makeListing({"Data/Fine - Main.ba2", bad}));
        CHECK(!plan.error.empty());
        CHECK(plan.ba2Indexes.empty());
        CHECK(plan.ba2Names.empty());
        if (plan.error.find(bad) == std::string::npos)
            reportFailure(__FILE__, __LINE__, bad);
    }
    // Names that only start like the game's archives are fine.
    CHECK(mb::planBa2Install(makeListing({"Data/MySeventySix.ba2"})).error.empty());

    // Same base name at different depths, compared without case.
    {
        const mb::Ba2Plan plan = mb::planBa2Install(makeListing({"a/Same.ba2", "b/same.BA2"}));
        CHECK(plan.error.find("same.BA2") != std::string::npos);
        CHECK(plan.ba2Indexes.empty());
    }
    // A directory entry is never a .ba2 file.
    CHECK(mb::planBa2Install(makeListing({"../evil.ba2/"})).error.empty());
}

void checkExtractedSample(const std::wstring& archive, mb::ArchiveFormat format)
{
    const mb::ArchiveListing listing = mb::listArchive(archive);
    CHECK(listing.format == format);
    const std::size_t mainBa2 = findEntry(listing, "Data/TestMod - Main.ba2");
    const std::size_t cafe = findEntry(listing, "Data/Caf\xC3\xA9 Mod.ba2");
    const std::size_t big = findEntry(listing, "Extras/Nested/Big - Textures.BA2");
    const std::size_t empty = findEntry(listing, "Data/empty.txt");
    const std::size_t readme = findEntry(listing, "readme.txt");
    if (mainBa2 == kNoEntry || cafe == kNoEntry || big == kNoEntry || empty == kNoEntry
        || readme == kNoEntry) {
        CHECK(false);
        return;
    }

    const std::wstring root = makeTempDirectory() + L"_extract";
    const std::wstring outDir = root + L"\\nested\\out";
    std::vector<std::wstring> written{L"stale"};
    const std::string error =
        mb::extractArchiveFiles(archive, {big, mainBa2, empty, cafe, readme}, outDir, written);
    CHECK(error.empty());
    if (!error.empty())
        std::fprintf(stderr, "extract error: %s\n", error.c_str());

    // Written paths are in ascending entry order.
    std::vector<std::size_t> sorted{big, mainBa2, empty, cafe, readme};
    std::sort(sorted.begin(), sorted.end());
    CHECK(written.size() == 5);
    if (written.size() == 5) {
        for (std::size_t i = 0; i < 5; ++i) {
            const std::string& path = listing.entries[sorted[i]].path;
            const std::string base = path.substr(path.find_last_of('/') + 1);
            std::wstring wideBase(base.size() + 1, L'\0');
            const int length = MultiByteToWideChar(CP_UTF8, 0, base.data(),
                static_cast<int>(base.size()), wideBase.data(), static_cast<int>(wideBase.size()));
            wideBase.resize(static_cast<std::size_t>(length));
            CHECK(written[i] == outDir + L"\\" + wideBase);
        }
    }
    CHECK(readWholeFile(outDir + L"\\TestMod - Main.ba2") == kMainBa2);
    CHECK(readWholeFile(outDir + L"\\Caf\u00e9 Mod.ba2") == kCafeBa2);
    CHECK(readWholeFile(outDir + L"\\Big - Textures.BA2") == kBigBa2);
    CHECK(readWholeFile(outDir + L"\\empty.txt").empty());
    CHECK(readWholeFile(outDir + L"\\readme.txt") == "Install the .ba2 files.\r\n");
    // Only the five files; no ".partial" left over.
    CHECK(listDirectoryNames(outDir).size() == 5);

    // Nothing requested: success, nothing written.
    written.clear();
    CHECK(mb::extractArchiveFiles(archive, {}, outDir, written).empty());
    CHECK(written.empty());

    removeDirectoryTree(root);
}

void testExtractZipAnd7z()
{
    checkExtractedSample(archivePath(L"sample.zip"), mb::ArchiveFormat::Zip);
    checkExtractedSample(archivePath(L"sample.7z"), mb::ArchiveFormat::SevenZip);
}

void testExtractRar()
{
    const std::wstring root = makeTempDirectory() + L"_rar";
    std::vector<std::wstring> written;

    // RAR 4, indexes 0 and 1 are both called test.txt; 2 is a folder.
    const std::wstring rar4 = archivePath(L"test_read_format_rar.rar");
    CHECK(mb::extractArchiveFiles(rar4, {1}, root + L"\\a", written).empty());
    CHECK(written.size() == 1);
    CHECK(readWholeFile(root + L"\\a\\test.txt") == "test text document\r\n");
    CHECK(listDirectoryNames(root + L"\\a").size() == 1);

    CHECK(mb::extractArchiveFiles(archivePath(L"test_read_format_rar5_stored.rar"), {0}, root + L"\\b",
        written).empty());
    CHECK(readWholeFile(root + L"\\b\\helloworld.txt") == "hello libarchive test suite!\n");

    CHECK(mb::extractArchiveFiles(archivePath(L"test_read_format_rar5_compressed.rar"), {0},
        root + L"\\c", written).empty());
    const std::string bin = readWholeFile(root + L"\\c\\test.bin");
    CHECK(bin.size() == 1200);
    CHECK(mb::crc32(bin.data(), bin.size()) == 0x7cca70cd);

    // a.txt and c.txt are not encrypted in this archive.
    const std::wstring encrypted = archivePath(L"test_read_format_rar5_encrypted.rar");
    CHECK(mb::extractArchiveFiles(encrypted, {0, 2}, root + L"\\d", written).empty());
    CHECK(written.size() == 2);
    CHECK(readWholeFile(root + L"\\d\\a.txt") == "This is from a.txt");
    CHECK(readWholeFile(root + L"\\d\\c.txt") == "This is from c.txt");

    removeDirectoryTree(root);
}

void checkExtractFails(const std::wstring& archive, const std::vector<std::size_t>& indexes,
    const std::string& expectedError, const wchar_t* label)
{
    const std::wstring root = makeTempDirectory() + L"_fail";
    const std::wstring outDir = root + L"\\out";
    std::vector<std::wstring> written;
    const std::string error = mb::extractArchiveFiles(archive, indexes, outDir, written);
    if (error.empty() || (!expectedError.empty() && error.find(expectedError) == std::string::npos)) {
        std::fprintf(stderr, "%ls: unexpected result '%s' (wanted '%s')\n", label, error.c_str(),
            expectedError.c_str());
        CHECK(false);
    }
    CHECK(written.empty());
    // The folder may exist, but holds no extracted or partial file.
    CHECK(listDirectoryNames(outDir).empty());
    removeDirectoryTree(root);
}

void testExtractFailures()
{
    const std::wstring zip = archivePath(L"sample.zip");
    const std::wstring sevenZip = archivePath(L"sample.7z");
    const std::wstring rar4 = archivePath(L"test_read_format_rar.rar");
    for (const std::wstring& archive : {zip, sevenZip, rar4}) {
        const mb::ArchiveListing listing = mb::listArchive(archive);
        std::size_t file = 0;
        std::size_t directory = kNoEntry;
        for (std::size_t i = 0; i < listing.entries.size(); ++i) {
            if (listing.entries[i].isDirectory)
                directory = i;
            else
                file = i;
        }
        // A file that is written first, then a folder: the file must be removed again.
        checkExtractFails(archive, {file, directory}, "is a directory", L"directory");
        checkExtractFails(archive, {file, 999}, "does not exist", L"out of range");
        checkExtractFails(archive, {file, file}, "twice", L"duplicate index");
    }

    // Two entries with the same base name (testdir/test.txt and test.txt).
    checkExtractFails(rar4, {0, 1}, "test.txt", L"same base name");
    {
        const mb::ArchiveListing listing = mb::listArchive(zip);
        const std::size_t first = findEntry(listing, "Data/TestMod - Main.ba2");
        checkExtractFails(zip, {first, first}, "twice", L"same entry twice");
    }

    // Corrupt data: the second file in bad_crc.zip fails its CRC-32 after the first one was written.
    {
        const std::wstring badZip = archivePath(L"bad_crc.zip");
        const mb::ArchiveListing listing = mb::listArchive(badZip);
        CHECK(listing.error.empty());
        CHECK(listing.entries.size() == 2);
        checkExtractFails(badZip, {0, 1}, "damaged", L"bad crc");

        // A file that already exists in the output folder is left alone by a failed run.
        const std::wstring root = makeTempDirectory() + L"_keep";
        CreateDirectoryW(root.c_str(), nullptr);
        CHECK(writeWholeFile(root + L"\\Good - Ok.ba2", "old"));
        std::vector<std::wstring> written;
        CHECK(!mb::extractArchiveFiles(badZip, {0, 1}, root, written).empty());
        CHECK(readWholeFile(root + L"\\Good - Ok.ba2") == "old");
        CHECK(listDirectoryNames(root).size() == 1);

        // The good file alone extracts and replaces the old one.
        CHECK(mb::extractArchiveFiles(badZip, {0}, root, written).empty());
        CHECK(readWholeFile(root + L"\\Good - Ok.ba2") == "BTDX-good-data");
        removeDirectoryTree(root);
    }

    // ".." in an entry name is refused, also for extraction.
    {
        const std::wstring traversal = archivePath(L"traversal.zip");
        const mb::ArchiveListing listing = mb::listArchive(traversal);
        CHECK(listing.entries.size() == 1);
        checkExtractFails(traversal, {0}, "..", L"traversal");
        const mb::Ba2Plan plan = mb::planBa2Install(listing);
        CHECK(!plan.error.empty());
    }

    // Backslash separators from Windows tools: the base name is used.
    {
        const std::wstring backslash = archivePath(L"backslash.zip");
        const mb::ArchiveListing listing = mb::listArchive(backslash);
        const mb::Ba2Plan plan = mb::planBa2Install(listing);
        CHECK(plan.error.empty());
        CHECK((plan.ba2Names == std::vector<std::string>{"Back - Slash.ba2"}));
        const std::wstring root = makeTempDirectory() + L"_backslash";
        std::vector<std::wstring> written;
        CHECK(mb::extractArchiveFiles(backslash, plan.ba2Indexes, root, written).empty());
        CHECK(readWholeFile(root + L"\\Back - Slash.ba2") == "BTDX-backslash");
        removeDirectoryTree(root);
    }

    // Not an archive.
    checkExtractFails(archivePath(L"not_an_archive.zip"), {0}, "", L"not an archive");
    checkExtractFails(archivePath(L"missing.zip"), {0}, "", L"missing file");
}

void testArchivePasswords()
{
    const std::string passwordError = "Archive is password protected";
    for (const wchar_t* name : {L"password.zip", L"password_aes.zip", L"password.7z"}) {
        const std::wstring archive = archivePath(name);
        const mb::ArchiveListing listing = mb::listArchive(archive);
        if (!listing.error.empty())
            std::fprintf(stderr, "%ls: %s\n", name, listing.error.c_str());
        CHECK(listing.error.empty());
        const mb::Ba2Plan plan = mb::planBa2Install(listing);
        CHECK(plan.ba2Names.size() == 1);
        checkExtractFails(archive, plan.ba2Indexes, passwordError, name);
    }

    // 7z with encrypted headers cannot be listed.
    const mb::ArchiveListing hidden = mb::listArchive(archivePath(L"password_headers.7z"));
    CHECK(hidden.error == passwordError);
    CHECK(hidden.entries.empty());
    checkExtractFails(archivePath(L"password_headers.7z"), {0}, passwordError, L"7z headers");

    // RAR: b.txt is encrypted, a.txt before it is written and then removed again.
    checkExtractFails(archivePath(L"test_read_format_rar5_encrypted.rar"), {0, 1}, passwordError,
        L"rar password");
    checkExtractFails(archivePath(L"test_read_format_rar5_encrypted_filenames.rar"), {0}, passwordError,
        L"rar header password");
}

std::wstring makeInstallRoot(const wchar_t* suffix)
{
    const std::wstring root = makeTempDirectory() + suffix;
    mb::emptyDirectory(root);
    CHECK(mb::createDirectories(root + L"\\game\\Data"));
    CHECK(mb::createDirectories(root + L"\\docs\\My Games\\Fallout 76"));
    return root;
}

void removeInstallRoot(const std::wstring& root)
{
    mb::emptyDirectory(root);
    RemoveDirectoryW(root.c_str());
}

// sample.zip without its readme.txt, dxgi.dll and Data/empty.txt.
std::wstring sampleZipPath()
{
    return archivePath(L"ba2_only.zip");
}

void testDownloadLinks()
{
    const mb::RestRequest request = mb::buildDownloadLinkRequest(287, 21217);
    CHECK(request.method == mb::RestMethod::Get);
    CHECK(request.target == "/v1/games/fallout76/mods/287/files/21217/download_link.json");

    CHECK(mb::isAllowedDownloadHost("supporter-files.nexus-cdn.com"));
    CHECK(mb::isAllowedDownloadHost("cf-files.nexusmods.com"));
    CHECK(!mb::isAllowedDownloadHost("nexus-cdn.com"));
    CHECK(!mb::isAllowedDownloadHost(".nexusmods.com"));
    CHECK(!mb::isAllowedDownloadHost("evilnexusmods.com"));
    CHECK(!mb::isAllowedDownloadHost("files.nexusmods.com.evil.com"));
    CHECK(!mb::isAllowedDownloadHost(""));

    std::string host;
    std::string target;
    CHECK(mb::parseDownloadUrl("https://Supporter-Files.Nexus-CDN.com/2590/287/SFE 1.zip?md5=ab&expires=1#x", host, target));
    CHECK(host == "supporter-files.nexus-cdn.com");
    CHECK(target == "/2590/287/SFE%201.zip?md5=ab&expires=1");
    CHECK(mb::parseDownloadUrl("https://cf-files.nexusmods.com:443/a.zip", host, target));
    CHECK(target == "/a.zip");
    CHECK(!mb::parseDownloadUrl("http://cf-files.nexusmods.com/a.zip", host, target));
    CHECK(!mb::parseDownloadUrl("https://cf-files.nexusmods.com:8443/a.zip", host, target));
    CHECK(!mb::parseDownloadUrl("https://user:pw@cf-files.nexusmods.com/a.zip", host, target));
    CHECK(!mb::parseDownloadUrl("https://example.com/a.zip", host, target));
    CHECK(!mb::parseDownloadUrl("https://cf-files.nexusmods.com/a\\b.zip", host, target));
    CHECK(!mb::parseDownloadUrl("https://cf-files.nexusmods.com/caf\xc3\xa9.zip", host, target));

    mb::RestResponse response;
    response.httpStatus = 200;
    response.body = R"([{"name":"Nexus CDN","short_name":"Nexus CDN","URI":"https://supporter-files.nexus-cdn.com/2590/287/SFE-287-0-0-116-1773777870.zip?md5=x&expires=9&user_id=1"},)"
                    R"({"name":"Other","short_name":"Other","URI":"https://cf-files.nexusmods.com/b.zip"}])";
    mb::DownloadLink link = mb::readDownloadLinkResponse(response);
    CHECK(link.error.empty());
    CHECK(link.host == "supporter-files.nexus-cdn.com");
    CHECK(link.url.starts_with("https://supporter-files.nexus-cdn.com/2590/287/"));

    response.body = R"([{"URI":"https://example.com/secret-token.zip"}])";
    link = mb::readDownloadLinkResponse(response);
    CHECK(!link.error.empty());
    CHECK(link.url.empty());
    CHECK(link.error.find("secret-token") == std::string::npos);
    response.body = "[]";
    CHECK(!mb::readDownloadLinkResponse(response).error.empty());
    response.body = "not json";
    CHECK(!mb::readDownloadLinkResponse(response).error.empty());
    response.httpStatus = 403;
    response.body = R"({"message":"You don't have permission to get download links from the API without visting nexusmods.com - this is for premium users only."})";
    CHECK(mb::readDownloadLinkResponse(response).error == "Nexus Premium is needed to download in game");
    response.httpStatus = 0;
    response.networkError = "WinHttpSendRequest failed";
    CHECK(!mb::readDownloadLinkResponse(response).error.empty());

    CHECK(mb::sanitizeFileName("a/b:c*d?.zip") == "a_b_c_d_.zip");
    CHECK(mb::sanitizeFileName("  name. . ") == "name");
    CHECK(mb::sanitizeFileName("CON.zip") == "_CON.zip");
    CHECK(mb::sanitizeFileName("..").empty());
    CHECK(mb::sanitizeFileName(std::string(300, 'x') + ".zip").size() == 150);
    CHECK(mb::sanitizeFileName(std::string(300, 'x') + ".zip").ends_with(".zip"));
    CHECK(mb::fileNameFromTarget("/2590/287/My%20Mod-287-1-0.zip?md5=x") == "My Mod-287-1-0.zip");
    CHECK(mb::fileNameFromTarget("/2590/287/a%2F..%2Fb.zip") == "a_.._b.zip");
    CHECK(mb::fileNameFromTarget("/2590/287/?x=1").empty());
}

void testModFiles()
{
    const std::string body = mb::buildModFilesRequestBody(287);
    CHECK(body.find(R"(modFiles(gameId: \"2590\", modId: \"287\"))") != std::string::npos);
    CHECK(body.find("sizeInBytes uri date groupId") != std::string::npos);

    const std::string real = readTestFile(L"data\\mod_287_files.json");
    const mb::ModFileList list = mb::readModFilesResponse(200, real, "");
    CHECK(list.error.empty());
    CHECK(list.files.size() == 107);
    const auto main = std::find_if(list.files.begin(), list.files.end(),
        [](const mb::ModFile& file) { return file.fileId == 21217; });
    CHECK(main != list.files.end());
    if (main != list.files.end()) {
        CHECK(main->category == "MAIN");
        CHECK(main->version == "0.0.116");
        CHECK(main->sizeBytes == 1450579);
        CHECK(main->date == 1773777870);
        CHECK(main->groupId == 1309447);
        CHECK(mb::fileNameFromUri(main->uri) == "SFE-287-0-0-116-1773777870.zip");
    }
    const std::vector<mb::ModFile> offered = mb::selectInstallableFiles(list.files);
    CHECK(offered.size() == 1);
    CHECK(!offered.empty() && offered.front().fileId == 21217);
    // An installed archived version of the same chain has an update; the MAIN file has none.
    CHECK(mb::isUpdateAvailable(1466, list.files));
    CHECK(!mb::isUpdateAvailable(21217, list.files));
    CHECK(!mb::isUpdateAvailable(2516, list.files));
    CHECK(!mb::isUpdateAvailable(5, list.files));

    std::vector<mb::ModFile> files(4);
    files[0] = {1, "Old", "OPTIONAL", "1", 10, 100, 0, "old.zip"};
    files[1] = {2, "Main", "MAIN", "1", 20, 200, 0, "a/b/hashed"};
    files[2] = {3, "Patch", "UPDATE", "2", 30, 300, 0, ""};
    files[3] = {4, "Main 2", "MAIN", "2", 40, 400, 0, "main2.7z"};
    const std::vector<mb::ModFile> ordered = mb::selectInstallableFiles(files);
    CHECK(ordered.size() == 4);
    if (ordered.size() == 4)
        CHECK(ordered[0].fileId == 4 && ordered[1].fileId == 2 && ordered[2].fileId == 1 && ordered[3].fileId == 3);
    // Without group IDs a newer MAIN upload counts.
    CHECK(mb::isUpdateAvailable(2, files));
    CHECK(!mb::isUpdateAvailable(4, files));
    CHECK(mb::fileNameFromUri("a/b/hashed").empty());
    CHECK(mb::fileNameFromUri("noextension").empty());

    const std::string json = mb::writeModFilesJson(287, true, ordered, "");
    const xscal::json::Document doc = readJson(json);
    CHECK(static_cast<bool>(doc));
    if (static_cast<bool>(doc)) {
        xscal::json::Value root = doc.root();
        CHECK(integerAt(root, "modId") == 287);
        CHECK(root["canDownload"].isTrue());
        xscal::json::Value first = root["files"].at(0);
        CHECK(integerAt(first, "fileId") == 4);
        CHECK(stringAt(first, "fileName") == "main2.7z");
        CHECK(integerAt(first, "sizeBytes") == 40);
        CHECK(stringAt(root, "error").empty());
    }

    CHECK(!mb::readModFilesResponse(200, R"({"errors":[{"message":"bad"}],"data":null})", "").error.empty());
    CHECK(!mb::readModFilesResponse(0, "", "timeout").error.empty());
    CHECK(!mb::readModFilesResponse(500, "{}", "").error.empty());
    CHECK(!mb::readModFilesResponse(200, R"({"data":{"modFiles":[{"name":"x"}]}})", "").error.empty());

    const std::string check = mb::buildUpdateCheckRequestBody({287, 546});
    CHECK(check.find(R"(m287: modFiles(gameId: \"2590\", modId: \"287\"))") != std::string::npos);
    CHECK(check.find("m546: modFiles") != std::string::npos);
    const mb::UpdateCheckResult result = mb::readUpdateCheckResponse(200,
        R"({"data":{"m287":[{"fileId":1,"category":"ARCHIVED","date":1,"groupId":7},{"fileId":2,"category":"MAIN","date":2,"groupId":7}],"m999":[]}})",
        "");
    CHECK(result.error.empty());
    CHECK(result.filesByMod.size() == 2);
    CHECK(result.filesByMod.count(999) == 1 && result.filesByMod.at(999).empty());
    CHECK(result.filesByMod.count(287) == 1 && mb::isUpdateAvailable(1, result.filesByMod.at(287)));
    CHECK(!mb::readUpdateCheckResponse(0, "", "offline").error.empty());
}

void testIniEdit()
{
    const std::string crlf = "; comment\r\n[General]\r\nsStartingConsoleCommand=x\r\n\r\n[Archive]\r\n"
                             "sResourceArchive2List = SeventySix - ATX_Main.ba2, Foo.ba2\r\nbInvalidateOlderFiles=1\r\n";
    CHECK((mb::readArchiveList(crlf) == std::vector<std::string>{"SeventySix - ATX_Main.ba2", "Foo.ba2"}));

    mb::IniTextEdit added = mb::addArchiveEntries(crlf, {"New Mod.ba2", "foo.BA2"});
    CHECK((added.changed == std::vector<std::string>{"New Mod.ba2"}));
    CHECK(added.text == "; comment\r\n[General]\r\nsStartingConsoleCommand=x\r\n\r\n[Archive]\r\n"
                        "sResourceArchive2List = SeventySix - ATX_Main.ba2, Foo.ba2, New Mod.ba2\r\nbInvalidateOlderFiles=1\r\n");
    const mb::IniTextEdit removed = mb::removeArchiveEntries(added.text, {"FOO.ba2", "missing.ba2"});
    CHECK((removed.changed == std::vector<std::string>{"FOO.ba2"}));
    CHECK((mb::readArchiveList(removed.text) ==
        std::vector<std::string>{"SeventySix - ATX_Main.ba2", "New Mod.ba2"}));
    CHECK(removed.text.find("bInvalidateOlderFiles=1\r\n") != std::string::npos);
    CHECK(removed.text.starts_with("; comment\r\n[General]\r\n"));

    // Key missing in the section, then the section missing.
    const mb::IniTextEdit keyAdded = mb::addArchiveEntries("[Archive]\nbInvalidateOlderFiles=1\n[Display]\nx=1\n", {"A.ba2"});
    CHECK((mb::readArchiveList(keyAdded.text) == std::vector<std::string>{"A.ba2"}));
    CHECK(keyAdded.text.find("[Display]\nx=1\n") != std::string::npos);
    CHECK(keyAdded.text.find("\r") == std::string::npos);
    const mb::IniTextEdit sectionAdded = mb::addArchiveEntries("[Display]\r\nx=1\r\n", {"A.ba2", "B.ba2"});
    CHECK((mb::readArchiveList(sectionAdded.text) == std::vector<std::string>{"A.ba2", "B.ba2"}));
    CHECK(sectionAdded.text.starts_with("[Display]\r\nx=1\r\n"));
    CHECK((mb::readArchiveList(mb::addArchiveEntries("", {"A.ba2"}).text) == std::vector<std::string>{"A.ba2"}));
    // Case of section and key does not matter; an emptied list keeps its key.
    const std::string lower = "[archive]\nsresourcearchive2list=A.ba2\n";
    const mb::IniTextEdit emptied = mb::removeArchiveEntries(lower, {"a.ba2"});
    CHECK(emptied.changed.size() == 1);
    CHECK(emptied.text.find("sresourcearchive2list") != std::string::npos);
    CHECK(mb::readArchiveList(emptied.text).empty());

    const std::wstring root = makeInstallRoot(L"_ini");
    const std::wstring ini = root + L"\\docs\\Fallout76Custom.ini";
    const std::wstring backup = ini + L".modbrowser-backup";
    CHECK(mb::writeFileViaTemp(ini, crlf));
    mb::IniFileUpdate update = mb::updateArchiveListFile(ini, backup, {"Caf\xc3\xa9 Mod.ba2"}, {"Foo.ba2"});
    CHECK(update.error.empty());
    CHECK(update.added.size() == 1 && update.removed.size() == 1);
    CHECK(readWholeFile(backup) == crlf);
    CHECK((mb::readArchiveList(readWholeFile(ini)) ==
        std::vector<std::string>{"SeventySix - ATX_Main.ba2", "Caf\xe9 Mod.ba2"}));
    // The backup is written once.
    update = mb::updateArchiveListFile(ini, backup, {"Second.ba2"}, {});
    CHECK(update.error.empty());
    CHECK(readWholeFile(backup) == crlf);
    // No change, no write.
    update = mb::updateArchiveListFile(ini, backup, {"second.BA2"}, {"absent.ba2"});
    CHECK(update.error.empty() && update.added.empty() && update.removed.empty());
    // A missing file counts as empty and gets no backup.
    const std::wstring fresh = root + L"\\docs\\Fresh.ini";
    update = mb::updateArchiveListFile(fresh, fresh + L".modbrowser-backup", {"A.ba2"}, {});
    CHECK(update.error.empty());
    CHECK((mb::readArchiveList(readWholeFile(fresh)) == std::vector<std::string>{"A.ba2"}));
    CHECK(!mb::fileExists(fresh + L".modbrowser-backup"));
    removeInstallRoot(root);
}

void testInstallRecord()
{
    mb::InstallRecord record;
    record.installed.push_back({287, 21217, "0.0.116", "SFE.zip", {"SFE - Main.ba2"}, "2026-10-17T12:00:00Z", true});
    record.installed.push_back({546, 3, "1.0", "Q.7z", {"Q - Main.ba2", "Q - Textures.ba2"}, "2026-10-17T12:01:00Z", false});
    record.pendingRemoval.push_back({4389, {"X.ba2"}});
    record.pendingRemoval.push_back({546, {"Q - Old.ba2"}});
    record.pendingReplace.push_back(mb::makePendingReplace("Q - Main.ba2"));
    CHECK(record.pendingReplace[0].from == "ModsVault\\_pending\\Q - Main.ba2");
    CHECK(record.pendingReplace[0].to == "Data\\Q - Main.ba2");
    CHECK(mb::pendingReplaceName(record.pendingReplace[0]) == "Q - Main.ba2");
    CHECK(mb::pendingReplaceName({"ModsVault\\_pending\\a.ba2", "Data\\b.ba2"}).empty());
    CHECK(mb::pendingReplaceName({"C:\\x.ba2", "Data\\x.ba2"}).empty());

    const std::string json = mb::writeInstallRecord(record);
    const mb::InstallRecordParse parsed = mb::parseInstallRecord(json);
    CHECK(parsed.error.empty());
    CHECK(parsed.skippedEntries == 0);
    CHECK(mb::writeInstallRecord(parsed.record) == json);
    CHECK(parsed.record.installed.size() == 2 && parsed.record.installed[0].pendingRestart);

    CHECK(mb::findArchiveOwner(record, "sfe - main.BA2", 0) == 287);
    CHECK(mb::findArchiveOwner(record, "SFE - Main.ba2", 287) == 0);
    CHECK(mb::findArchiveOwner(record, "X.ba2", 0) == 4389);
    CHECK((mb::listRecordedModIds(record) == std::vector<std::int64_t>{287, 546, 4389}));

    const xscal::json::Document state = readJson(mb::writeInstallStateJson(record, {546}));
    CHECK(static_cast<bool>(state));
    if (static_cast<bool>(state)) {
        xscal::json::Value root = state.root();
        xscal::json::Value installed = root["installed"];
        CHECK(installed.length() == 2);
        CHECK(installed.at(0)["updateAvailable"].isFalse());
        CHECK(installed.at(0)["pendingRestart"].isTrue());
        CHECK(installed.at(1)["updateAvailable"].isTrue());
        // 546 is installed again, so only 4389 waits for removal.
        xscal::json::Value removal = root["pendingRemoval"];
        CHECK(removal.length() == 1 && removal.at(0).getSint() == 4389);
    }

    // Entries that are not safe to act on are left out.
    const mb::InstallRecordParse unsafe = mb::parseInstallRecord(
        R"({"version":1,"installed":[{"modId":1,"fileId":1,"archives":["..\\x.ba2"]},)"
        R"({"modId":2,"fileId":1,"archives":["ok.ba2"]},{"modId":"3"}],)"
        R"("pendingRemoval":[{"modId":4,"archives":["C:\\Windows\\x.ba2"]}],)"
        R"("pendingReplace":[{"from":"..\\..\\x.ba2","to":"Data\\x.ba2"}]})");
    CHECK(unsafe.error.empty());
    CHECK(unsafe.record.installed.size() == 1 && unsafe.record.installed[0].modId == 2);
    CHECK(unsafe.record.pendingRemoval.empty());
    CHECK(unsafe.record.pendingReplace.empty());
    CHECK(unsafe.skippedEntries >= 4);
    CHECK(!mb::parseInstallRecord(R"({"version":2})").error.empty());
    CHECK(!mb::parseInstallRecord("[]").error.empty());
    CHECK(!mb::isRecordableArchiveName("a.txt"));
    CHECK(!mb::isRecordableArchiveName("a\\b.ba2"));
    CHECK(mb::isRecordableArchiveName("Caf\xc3\xa9 Mod.BA2"));
    CHECK(mb::isIniSafeArchiveName("A - Main.ba2"));
    CHECK(!mb::isIniSafeArchiveName("A,B.ba2"));
    CHECK(!mb::isIniSafeArchiveName(" A.ba2"));

    const std::wstring root = makeInstallRoot(L"_record");
    const mb::InstallPaths paths = mb::makeInstallPaths(root + L"\\game\\", root + L"\\docs");
    CHECK(paths.recordPath == root + L"\\game\\Data\\modsdata\\modbrowser.installed.json");
    CHECK(paths.customIniPath == root + L"\\docs\\My Games\\Fallout 76\\Fallout76Custom.ini");
    CHECK(paths.vaultDirectory == root + L"\\game\\ModsVault");
    CHECK(mb::loadInstallRecord(paths.recordPath).error.empty());
    CHECK(mb::saveInstallRecord(paths.recordDirectory, paths.recordPath, record));
    const mb::InstallRecordParse loaded = mb::loadInstallRecord(paths.recordPath);
    CHECK(loaded.error.empty() && mb::writeInstallRecord(loaded.record) == json);
    CHECK(mb::writeFileViaTemp(paths.recordPath, "{broken"));
    const mb::InstallRecordParse broken = mb::loadInstallRecord(paths.recordPath);
    CHECK(!broken.error.empty() && broken.record.installed.empty());
    CHECK(mb::fileExists(paths.recordPath + L".bad"));
    CHECK(!mb::fileExists(paths.recordPath));
    removeInstallRoot(root);
}

void testInstallArchive()
{
    const std::wstring root = makeInstallRoot(L"_installer");
    const mb::InstallPaths paths = mb::makeInstallPaths(root + L"\\game", root + L"\\docs");
    const std::string ini = "[Archive]\r\nsResourceArchive2List = SeventySix - ATX_Main.ba2, Other.ba2\r\n";
    CHECK(mb::writeFileViaTemp(paths.customIniPath, ini));
    CHECK(mb::writeFileViaTemp(paths.dataDirectory + L"\\SeventySix - ATX_Main.ba2", "game"));
    std::vector<std::string> log;
    const mb::InstallLog addLog = [&](const std::string& line) { log.push_back(line); };
    std::vector<std::string> stages;
    const mb::InstallStageCallback onStage = [&](std::string_view stage) { stages.emplace_back(stage); };
    std::atomic<bool> cancel{};

    mb::InstallRequest request;
    request.modId = 287;
    request.fileId = 1;
    request.version = "1.0";
    request.archivePath = sampleZipPath();
    request.archiveFileName = "sample.zip";
    request.installedAt = "2026-10-17T12:00:00Z";

    // An archive with other files than .ba2 archives is refused before anything is extracted.
    mb::InstallRecord record;
    request.archivePath = archivePath(L"sample.zip");
    mb::InstallOutcome outcome = mb::installArchive(paths, record, request, cancel, onStage, addLog);
    CHECK(outcome.error.find("files other than .ba2 archives") != std::string::npos);
    // Only dxgi.dll stops it; the .txt files are allowed.
    CHECK(outcome.error.find("dxgi.dll") != std::string::npos);
    CHECK(outcome.error.find("readme.txt") == std::string::npos);
    CHECK(outcome.skipped.size() == 3);
    CHECK(stages.empty());
    CHECK(record.installed.empty());
    CHECK(!mb::fileExists(paths.dataDirectory + L"\\TestMod - Main.ba2"));
    CHECK(!mb::fileExists(paths.recordPath));
    CHECK(readWholeFile(paths.customIniPath) == ini);

    request.archivePath = sampleZipPath();
    outcome = mb::installArchive(paths, record, request, cancel, onStage, addLog);
    CHECK(outcome.error.empty());
    CHECK(!outcome.cancelled);
    CHECK(outcome.archives.size() == 3);
    CHECK(outcome.skipped.empty());
    CHECK((stages == std::vector<std::string>{"extract", "install"}));
    CHECK(mb::fileSize(paths.dataDirectory + L"\\TestMod - Main.ba2") == 3012);
    CHECK(mb::fileSize(paths.dataDirectory + L"\\Big - Textures.BA2") == 3000012);
    CHECK(mb::fileExists(paths.dataDirectory + L"\\Caf\u00e9 Mod.ba2"));
    CHECK(!mb::fileExists(paths.dataDirectory + L"\\dxgi.dll"));
    CHECK(!mb::fileExists(paths.extractDirectory + L"\\287-1"));
    CHECK(!mb::fileExists(paths.extractDirectory));
    const std::vector<std::string> listed = mb::readArchiveList(readWholeFile(paths.customIniPath));
    CHECK(listed.size() == 5);
    CHECK(mb::containsArchive(listed, "TestMod - Main.ba2") && mb::containsArchive(listed, "Other.ba2"));
    CHECK(readWholeFile(paths.customIniBackupPath) == ini);
    CHECK(record.installed.size() == 1 && record.installed[0].pendingRestart);
    CHECK(mb::writeInstallRecord(mb::loadInstallRecord(paths.recordPath).record) == mb::writeInstallRecord(record));

    // Another mod with an archive of the same name is refused, before anything is extracted.
    request.modId = 999;
    outcome = mb::installArchive(paths, record, request, cancel, onStage, addLog);
    CHECK(outcome.error.find("belongs to mod 287") != std::string::npos);
    CHECK(record.installed.size() == 1);

    // A Data file the browser did not install is never replaced. (A byte-identical one counts as left
    // over from an interrupted install of this file, so this one gets different bytes.)
    CHECK(writeWholeFile(paths.dataDirectory + L"\\TestMod - Main.ba2", std::string(3012, 'x')));
    mb::InstallRecord empty;
    const mb::InstallPaths otherGame = paths;
    request.modId = 5;
    outcome = mb::installArchive(otherGame, empty, request, cancel, onStage, addLog);
    CHECK(outcome.error.find("was not installed by the mod browser") != std::string::npos);

    // A cancel before the files go to Data changes nothing.
    request.modId = 287;
    request.fileId = 2;
    cancel = true;
    outcome = mb::installArchive(paths, record, request, cancel, onStage, addLog);
    CHECK(outcome.cancelled && outcome.error.empty());
    CHECK(record.installed[0].fileId == 1);
    cancel = false;

    // Installing a new file of the same mod replaces its archives. One file is open without
    // delete sharing, as the game holds it, so its new version waits in ModsVault\_pending.
    const std::wstring heldPath = paths.dataDirectory + L"\\TestMod - Main.ba2";
    HANDLE held = CreateFileW(heldPath.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL, nullptr);
    CHECK(held != INVALID_HANDLE_VALUE);
    outcome = mb::installArchive(paths, record, request, cancel, onStage, addLog);
    CHECK(outcome.error.empty());
    CHECK(record.installed.size() == 1 && record.installed[0].fileId == 2);
    CHECK((outcome.stagedReplaces == std::vector<std::string>{"TestMod - Main.ba2"}));
    CHECK(record.pendingReplace.size() == 1);
    CHECK(mb::fileExists(paths.pendingDirectory + L"\\TestMod - Main.ba2"));

    // Uninstall while the file is still open: the INI loses the names at once, the open file
    // waits for the next start.
    const mb::UninstallOutcome uninstall = mb::uninstallMod(paths, record, 287, addLog);
    CHECK(uninstall.error.empty());
    CHECK(uninstall.removedFromIni.size() == 3);
    CHECK(uninstall.deleted.size() == 2);
    CHECK((uninstall.pendingRemoval == std::vector<std::string>{"TestMod - Main.ba2"}));
    CHECK(record.installed.empty());
    CHECK(record.pendingReplace.empty());
    CHECK(record.pendingRemoval.size() == 1 && record.pendingRemoval[0].modId == 287);
    CHECK(!mb::fileExists(paths.pendingDirectory + L"\\TestMod - Main.ba2"));
    CHECK((mb::readArchiveList(readWholeFile(paths.customIniPath)) ==
        std::vector<std::string>{"SeventySix - ATX_Main.ba2", "Other.ba2"}));
    CHECK(!mb::uninstallMod(paths, record, 287, addLog).error.empty());

    // The next start, with the file still open, keeps the entry; after it is closed the file goes.
    mb::PendingWorkOutcome pending = mb::applyPendingFileWork(paths, record, addLog);
    CHECK(pending.removalsKept == 1 && pending.removalsDone == 0);
    CloseHandle(held);
    pending = mb::applyPendingFileWork(paths, record, addLog);
    CHECK(pending.removalsDone == 1 && pending.recordChanged);
    CHECK(record.pendingRemoval.empty());
    CHECK(!mb::fileExists(heldPath));
    CHECK(mb::fileExists(paths.dataDirectory + L"\\SeventySix - ATX_Main.ba2"));
    CHECK(mb::loadInstallRecord(paths.recordPath).record.pendingRemoval.empty());

    // A staged replace is swapped in at the next start and the pendingRestart flags are cleared.
    request.fileId = 3;
    outcome = mb::installArchive(paths, record, request, cancel, onStage, addLog);
    CHECK(outcome.error.empty());
    record.pendingReplace.push_back(mb::makePendingReplace("TestMod - Main.ba2"));
    CHECK(mb::writeFileViaTemp(paths.pendingDirectory + L"\\TestMod - Main.ba2", "new"));
    pending = mb::applyPendingFileWork(paths, record, addLog);
    CHECK(pending.replacesDone == 1);
    CHECK(readWholeFile(heldPath) == "new");
    CHECK(record.pendingReplace.empty());
    CHECK(!record.installed.empty() && !record.installed[0].pendingRestart);

    // .ba2 files with a readme and an empty text file install; the .txt files stay out of Data.
    {
        const std::wstring textRoot = makeInstallRoot(L"_installer_text");
        const mb::InstallPaths textPaths = mb::makeInstallPaths(textRoot + L"\\game", textRoot + L"\\docs");
        CHECK(mb::writeFileViaTemp(textPaths.customIniPath, "[Archive]\r\nsResourceArchive2List=\r\n"));
        mb::InstallRecord textRecord;
        mb::InstallRequest textRequest = request;
        textRequest.modId = 77;
        textRequest.archivePath = archivePath(L"ba2_text.zip");
        const mb::InstallOutcome textOutcome =
            mb::installArchive(textPaths, textRecord, textRequest, cancel, onStage, addLog);
        CHECK(textOutcome.error.empty());
        CHECK(textOutcome.archives.size() == 3);
        CHECK((textOutcome.skipped == std::vector<std::string>{"Data/empty.txt", "readme.txt"}) ||
            (textOutcome.skipped == std::vector<std::string>{"readme.txt", "Data/empty.txt"}));
        CHECK(mb::fileExists(textPaths.dataDirectory + L"\\TestMod - Main.ba2"));
        CHECK(!mb::fileExists(textPaths.dataDirectory + L"\\readme.txt"));
        CHECK(!mb::fileExists(textPaths.dataDirectory + L"\\empty.txt"));
        CHECK(textRecord.installed.size() == 1 && textRecord.installed[0].archives.size() == 3);
        removeInstallRoot(textRoot);
    }

    // An archive without .ba2 files is refused.
    request.modId = 6;
    request.archivePath = archivePath(L"traversal.zip");
    mb::InstallRecord other;
    CHECK(!mb::installArchive(paths, other, request, cancel, onStage, addLog).error.empty());
    CHECK(other.installed.empty());
    removeInstallRoot(root);
}

struct FakeNetwork final {
    int linkRequests{};
    int downloads{};
    int linkStatus{200};
    std::wstring source;
    std::string lastUrl;
    // When set, the fake download calls cancelInstall() on this worker, as the window does while a
    // download runs.
    mb::InstallWorker* cancelFrom{};
};

void testInstallWorker()
{
    CHECK(mb::formatIsoUtc(0) == "1970-01-01T00:00:00Z");
    CHECK(mb::formatIsoUtc(1773777870) == "2026-03-17T20:04:30Z");
    CHECK(mb::formatIsoUtc(951782400) == "2000-02-29T00:00:00Z");
    CHECK(mb::formatIsoUtc(-1) == "1969-12-31T23:59:59Z");

    mb::InstallProgress sample;
    sample.modId = 287;
    sample.fileId = 1;
    sample.stage = "done";
    sample.received = 10;
    sample.total = 20;
    sample.skipped = {"dxgi.dll"};
    sample.archives = {"A \"x\".ba2"};
    const xscal::json::Document progressDoc = readJson(mb::writeInstallProgressJson(sample));
    CHECK(static_cast<bool>(progressDoc));
    if (static_cast<bool>(progressDoc)) {
        xscal::json::Value root = progressDoc.root();
        CHECK(stringAt(root, "stage") == "done");
        CHECK(integerAt(root, "total") == 20);
        CHECK(stringAt(root, "error").empty());
        CHECK(std::string{root["archives"].at(0).getCString()} == "A \"x\".ba2");
    }

    const std::wstring root = makeInstallRoot(L"_worker");
    const mb::InstallPaths paths = mb::makeInstallPaths(root + L"\\game", root + L"\\docs");
    CHECK(mb::writeFileViaTemp(paths.customIniPath, "[Archive]\r\nsResourceArchive2List=\r\n"));
    auto network = std::make_shared<FakeNetwork>();
    network->source = sampleZipPath();
    const std::int64_t sampleSize = mb::fileSize(network->source);
    CHECK(sampleSize > 0);
    std::uint64_t now = 1000;

    mb::InstallWorker worker{paths,
        [network](const mb::RestRequest& request) {
            ++network->linkRequests;
            mb::RestResponse response;
            response.httpStatus = network->linkStatus;
            response.body = network->linkStatus == 200
                ? R"([{"name":"CDN","short_name":"CDN","URI":"https://supporter-files.nexus-cdn.com/2590/287/Sample%20Mod-287-1.zip?md5=a&expires=1"}])"
                : R"({"message":"premium only"})";
            CHECK(request.target.ends_with("/download_link.json"));
            return response;
        },
        [network, sampleSize](std::string_view url, const std::wstring& partPath, std::int64_t,
            const std::atomic<bool>& cancel,
            const mb::DownloadProgress& progress) {
            ++network->downloads;
            network->lastUrl = std::string{url};
            mb::FileDownloadResult result;
            CHECK(partPath.ends_with(L".part"));
            progress(0, sampleSize);
            if (network->cancelFrom != nullptr) {
                network->cancelFrom->cancelInstall();
                progress(100, sampleSize);
                result.cancelled = cancel.load();
                return result;
            }
            if (CopyFileW(network->source.c_str(), partPath.c_str(), FALSE) == 0) {
                result.error = "copy failed";
                return result;
            }
            progress(6000, sampleSize);
            progress(static_cast<std::uint64_t>(sampleSize), sampleSize);
            result.httpStatus = 200;
            result.bytes = static_cast<std::uint64_t>(sampleSize);
            return result;
        },
        [&now] { return now; }, [] { return std::int64_t{1773777870}; }};
    worker.loadRecordAndApplyPending();
    std::uint64_t seenVersion = 0;
    CHECK(worker.takeRecordIfChanged(seenVersion).has_value());
    CHECK(!worker.takeRecordIfChanged(seenVersion).has_value());

    mb::InstallJob job;
    job.modId = 287;
    job.fileId = 1;
    job.version = "1.0";
    job.sizeBytes = sampleSize;
    worker.queueInstall(job);
    CHECK(worker.runNextJob());
    CHECK(!worker.runNextJob());
    std::vector<mb::InstallProgress> events = worker.takeProgress();
    std::vector<std::string> stages;
    for (const mb::InstallProgress& event : events)
        stages.push_back(event.stage);
    // Download events closer than kProgressIntervalMs are dropped, except the last one.
    CHECK((stages == std::vector<std::string>{"download", "download", "extract", "install", "done"}));
    CHECK(!events.empty() && events.back().archives.size() == 3 && events.back().modId == 287);
    CHECK(network->linkRequests == 1 && network->downloads == 1);
    CHECK(mb::fileSize(paths.vaultDirectory + L"\\287-1-Sample Mod-287-1.zip") == sampleSize);
    CHECK(!mb::fileExists(paths.vaultDirectory + L"\\287-1-Sample Mod-287-1.zip.part"));
    std::optional<mb::InstallRecord> record = worker.takeRecordIfChanged(seenVersion);
    CHECK(record.has_value() && record->installed.size() == 1);
    if (record && !record->installed.empty()) {
        CHECK(record->installed[0].fileName == "287-1-Sample Mod-287-1.zip");
        CHECK(record->installed[0].installedAt == "2026-03-17T20:04:30Z");
        CHECK(record->installed[0].version == "1.0");
    }
    const std::vector<std::string> lines = worker.takeLogLines();
    CHECK(!lines.empty() && lines.front().starts_with("[install] "));
    for (const std::string& line : lines)
        CHECK(line.find("md5=") == std::string::npos);

    // The same file again: found in ModsVault by the name hint, no request.
    job.fileNameHint = "Sample Mod-287-1.zip";
    worker.queueInstall(job);
    CHECK(worker.runNextJob());
    events = worker.takeProgress();
    CHECK(!events.empty() && events.back().stage == "done");
    CHECK(network->linkRequests == 1 && network->downloads == 1);

    // A free account: Nexus answers 403.
    network->linkStatus = 403;
    job.modId = 546;
    job.fileNameHint.clear();
    worker.queueInstall(job);
    CHECK(worker.runNextJob());
    events = worker.takeProgress();
    CHECK(events.size() == 1 && events[0].stage == "error" && events[0].error == "Nexus Premium is needed to download in game");
    network->linkStatus = 200;

    // Cancel drops the queued installs; each gets a cancelled event.
    worker.queueInstall(job);
    worker.cancelInstall();
    CHECK(!worker.runNextJob());
    events = worker.takeProgress();
    CHECK(events.size() == 1 && events[0].stage == "cancelled" && events[0].modId == 546);

    // A cancel during the download installs nothing.
    // Without a size the copy in ModsVault is not used, so the download runs.
    network->cancelFrom = &worker;
    job.sizeBytes = 0;
    worker.queueInstall(job);
    CHECK(worker.runNextJob());
    events = worker.takeProgress();
    CHECK(!events.empty() && events.back().stage == "cancelled" && events.back().modId == 546);
    network->cancelFrom = nullptr;
    job.sizeBytes = sampleSize;
    CHECK(!mb::fileExists(paths.vaultDirectory + L"\\287-1-Sample Mod-287-1.zip.part"));
    // The cancel does not carry over to the next install.
    job.fileNameHint = "Sample Mod-287-1.zip";
    worker.queueInstall(job);
    CHECK(worker.runNextJob());
    events = worker.takeProgress();
    CHECK(!events.empty() && events.back().stage == "error");
    CHECK(!events.empty() && events.back().error.find("belongs to mod 287") != std::string::npos);
    job.fileNameHint.clear();

    worker.rejectInstall(7, 8, "Installing mods in game needs Nexus Premium.");
    events = worker.takeProgress();
    CHECK(events.size() == 1 && events[0].stage == "error" && events[0].modId == 7 && events[0].fileId == 8);

    // Uninstall.
    worker.queueUninstall(287);
    CHECK(worker.runNextJob());
    std::vector<mb::UninstallResult> results = worker.takeUninstallResults();
    CHECK(results.size() == 1 && results[0].modId == 287 && results[0].error.empty());
    record = worker.takeRecordIfChanged(seenVersion);
    CHECK(record.has_value() && record->installed.empty());
    CHECK(!mb::fileExists(paths.dataDirectory + L"\\TestMod - Main.ba2"));
    worker.queueUninstall(287);
    CHECK(worker.runNextJob());
    results = worker.takeUninstallResults();
    CHECK(results.size() == 1 && !results[0].error.empty());

    // The thread version runs the same jobs.
    {
        mb::InstallWorker threaded{paths, [](const mb::RestRequest&) { return mb::RestResponse{}; },
            [](std::string_view, const std::wstring&, std::int64_t, const std::atomic<bool>&,
                const mb::DownloadProgress&) { return mb::FileDownloadResult{}; },
            [] { return std::uint64_t{0}; }, [] { return std::int64_t{0}; }};
        threaded.loadRecordAndApplyPending();
        threaded.start();
        threaded.queueInstall(job);
        std::vector<mb::InstallProgress> threadEvents;
        for (int i = 0; i < 200 && threadEvents.empty(); ++i) {
            Sleep(10);
            threadEvents = threaded.takeProgress();
        }
        CHECK(threadEvents.size() == 1 && threadEvents[0].stage == "error");
    }
    removeInstallRoot(root);
}

int main()
{
    xscal::json::bind(sf::jsonapi::Interface());
    testRestRequests();
    testFormUrlEncode();
    testRestHeadersAndLogText();
    testReadValidateResponse();
    testParseEndorsementsAndTracked();
    testViewerAccountActionJson();
    testMapRestError();
    testPadYButton();
    testAccountWorkerWithoutKey();
    testAccountWorkerSignIn();
    testAccountWorkerRateLimitLogging();
    testAccountWorkerKeyRejected();
    testAccountWorkerValidationRetry();
    testAccountWorkerViewerRefresh();
    testAccountWorkerActions();
    testPageFileSizeAndCreatedAt();
    testParseDetailsResponse();
    testDetailsJson();
    testDescriptionOfMod287();
    testDescriptionBlocks();
    testDescriptionWorstCases();
    testDetailsForOtherMod();
    testDetailImageSizeAndUrls();
    testDetailImageLoader();
    testParseRealResponse();
    testMissingOptionalFields();
    testNullOptionalFields();
    testEmptyPage();
    testMissingRequiredFields();
    testWrongTypes();
    testGraphqlErrors();
    testReadResponse();
    testSortKeys();
    testAppendJsonString();
    testRequestBody();
    testRequestBodyEscaping();
    testPageJsonRoundTrip();
    testPageJsonExactText();
    testPageJsonWithError();
    testCacheKey();
    testIsFresh();
    testCacheFiles();
    testSettingsDefaults();
    testSettingsShippedFile();
    testSettingsValues();
    testSettingsBadValues();
    testCategories();
    testPressedSince();
    testPadReader();
    testUiLanguage();
    testUiTexts();
    testClientWithoutNetwork();
    testBase64();
    testChecksums();
    testBase64Payloads();
    testPackArgb();
    testCoverCrop();
    testThumbnailUrl();
    testImageFormatAndFileNames();
    testChooseFilesToDelete();
    testGenerationQueue();
    testRecentPayloads();
    testThumbnailStore();
    testThumbnailLoader();
    testDecodeThumbnails();
    testBitWriter();
    testImageSwf();
    testArchiveFormats();
    testListZipAnd7z();
    testListRar();
    testPlanBa2Install();
    testExtractZipAnd7z();
    testExtractRar();
    testExtractFailures();
    testArchivePasswords();
    testDownloadLinks();
    testModFiles();
    testIniEdit();
    testInstallRecord();
    testInstallArchive();
    testInstallWorker();

    runNetworkTests();
    runImageTests();
    runInstallTests();
    runOAuthTests();

    if (failures != 0) {
        std::fprintf(stderr, "%d checks failed\n", failures);
        return 1;
    }
    std::printf("all %d checks passed\n", checkCount);
    return 0;
}
