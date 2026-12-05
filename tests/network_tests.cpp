#include "test_support.hpp"

#include "account_worker.hpp"
#include "browser_settings.hpp"
#include "download_link.hpp"
#include "nexus_client.hpp"
#include "rest_connection.hpp"

#include <algorithm>
#include <string>
#include <vector>

namespace {

namespace mb = fallout76::modBrowser;

using testSupport::readTestFile;

void testSettingsReadBom()
{
    mb::BrowserSettings settings;
    const mb::SettingsParseResult parsed = mb::parseSettings("\xEF\xBB\xBF{\"pageSize\":10}", settings);
    CHECK(parsed.ok);
    CHECK(parsed.warnings.empty());
    CHECK(settings.pageSize == 10);
}

void testSettingsPageSizeLimit()
{
    CHECK(mb::kMaxPageSize == 15);
    mb::BrowserSettings settings;
    mb::SettingsParseResult parsed = mb::parseSettings(R"({"pageSize":16})", settings);
    CHECK(parsed.ok && parsed.warnings.size() == 1);
    CHECK(settings.pageSize == 15);

    settings = {};
    parsed = mb::parseSettings(R"({"pageSize":15})", settings);
    CHECK(parsed.ok && parsed.warnings.empty());
    CHECK(settings.pageSize == 15);
}

void testSettingsApiKeyTrim()
{
    mb::BrowserSettings settings;
    mb::SettingsParseResult parsed = mb::parseSettings("{\"apiKey\":\" \\tabc123==\\r\\n \"}", settings);
    CHECK(parsed.ok && parsed.warnings.empty());
    CHECK(settings.apiKey == "abc123==");

    // A key of only whitespace is the same as no key.
    settings = {};
    parsed = mb::parseSettings(R"({"apiKey":"  \n"})", settings);
    CHECK(parsed.ok && parsed.warnings.empty());
    CHECK(settings.apiKey.empty());
}

void testSettingsApiKeyRejectsBadBytes()
{
    // A control character inside the key.
    mb::BrowserSettings settings;
    mb::SettingsParseResult parsed = mb::parseSettings(R"({"apiKey":"abc\u0001def"})", settings);
    CHECK(parsed.ok && parsed.warnings.size() == 1);
    CHECK(settings.apiKey.empty());

    // A newline inside the key would end the header line.
    settings = {};
    parsed = mb::parseSettings(R"({"apiKey":"abc\ndef"})", settings);
    CHECK(parsed.ok && parsed.warnings.size() == 1);
    CHECK(settings.apiKey.empty());

    // A byte above 0x7E, written as UTF-8 for U+00E9.
    settings = {};
    parsed = mb::parseSettings("{\"apiKey\":\"abc\xC3\xA9\"}", settings);
    CHECK(parsed.ok && parsed.warnings.size() == 1);
    CHECK(settings.apiKey.empty());

    // 0x7F is a control character.
    settings = {};
    parsed = mb::parseSettings(R"({"apiKey":"abc\u007Fdef"})", settings);
    CHECK(parsed.ok && parsed.warnings.size() == 1);
    CHECK(settings.apiKey.empty());

    // The warning does not repeat the key.
    settings = {};
    parsed = mb::parseSettings(R"({"apiKey":"SECRET\u0001KEY"})", settings);
    CHECK(parsed.warnings.size() == 1 && parsed.warnings[0].find("SECRET") == std::string::npos);
}

void testResolveRedirectLocation()
{
    CHECK(mb::resolveRedirectLocation("/files/a.zip?token=1", "cf-files.nexusmods.com") ==
        "https://cf-files.nexusmods.com/files/a.zip?token=1");
    CHECK(mb::resolveRedirectLocation("/", "a.nexus-cdn.com") == "https://a.nexus-cdn.com/");
    // Absolute URLs are not changed.
    CHECK(mb::resolveRedirectLocation("https://b.nexus-cdn.com/x", "a.nexus-cdn.com") ==
        "https://b.nexus-cdn.com/x");
    // A protocol-relative location is passed on unchanged and refused by parseDownloadUrl().
    CHECK(mb::resolveRedirectLocation("//evil.example.com/x", "a.nexus-cdn.com") ==
        "//evil.example.com/x");
    CHECK(mb::resolveRedirectLocation("", "a.nexus-cdn.com").empty());
    CHECK(mb::resolveRedirectLocation("relative/path", "a.nexus-cdn.com") == "relative/path");

    std::string host;
    std::string target;
    CHECK(mb::parseDownloadUrl(
        mb::resolveRedirectLocation("/files/a b.zip?token=1", "cf-files.nexusmods.com"), host, target));
    CHECK(host == "cf-files.nexusmods.com");
    CHECK(target == "/files/a%20b.zip?token=1");
    CHECK(!mb::parseDownloadUrl(mb::resolveRedirectLocation("//evil.example.com/x", "a.nexus-cdn.com"),
        host, target));
}

void testCanRetryRequest()
{
    mb::RestResponse failed;
    failed.networkError = "WinHttpReceiveResponse failed with error 12030";
    CHECK(mb::canRetryRequest(mb::RestMethod::Get, true, failed));
    // A new connection has nothing stale to replace.
    CHECK(!mb::canRetryRequest(mb::RestMethod::Get, false, failed));
    // Endorse and track must not be sent twice.
    CHECK(!mb::canRetryRequest(mb::RestMethod::Post, true, failed));
    CHECK(!mb::canRetryRequest(mb::RestMethod::Delete, true, failed));

    // A failure after the status line (a body read) is not repeated.
    mb::RestResponse bodyFailed = failed;
    bodyFailed.httpStatus = 200;
    CHECK(!mb::canRetryRequest(mb::RestMethod::Get, true, bodyFailed));

    CHECK(!mb::canRetryRequest(mb::RestMethod::Get, true, mb::RestResponse{}));
    mb::RestResponse rateLimited;
    rateLimited.httpStatus = 429;
    CHECK(!mb::canRetryRequest(mb::RestMethod::Get, true, rateLimited));
}

bool anyLineContains(const std::vector<std::string>& lines, std::string_view text)
{
    return std::any_of(lines.begin(), lines.end(),
        [&](const std::string& line) { return line.find(text) != std::string::npos; });
}

void testViewerStateSkipsTrackedAfterRateLimit()
{
    std::vector<std::string> targets;
    int endorsementsStatus = 429;
    mb::AccountWorker worker{[] { return true; },
        [&](const mb::RestRequest& request) {
            targets.push_back(request.target);
            mb::RestResponse response;
            if (request.target == "/v1/users/validate.json") {
                response.httpStatus = 200;
                response.body = readTestFile(L"data\\account_validate.json");
            } else if (request.target == "/v1/user/endorsements.json") {
                response.httpStatus = endorsementsStatus;
                if (endorsementsStatus == 200)
                    response.body = readTestFile(L"data\\account_endorsements.json");
            } else if (request.target == "/v1/user/tracked_mods.json") {
                response.httpStatus = 200;
                response.body = readTestFile(L"data\\account_tracked_mods.json");
            } else {
                response.httpStatus = 404;
            }
            return response;
        },
        [] { return std::uint64_t{1000}; }};

    worker.queueValidation();
    while (worker.runNextJob()) {
    }
    CHECK(targets.size() == 2);
    if (targets.size() == 2) {
        CHECK(targets[0] == "/v1/users/validate.json");
        CHECK(targets[1] == "/v1/user/endorsements.json");
    }
    CHECK(anyLineContains(worker.takeLogLines(), "tracked mods request skipped"));
    std::uint64_t seen = 0;
    CHECK(!worker.takeViewerStateIfChanged(seen).has_value());

    // Any other failure of the endorsements request still lets the tracked mods request run.
    targets.clear();
    endorsementsStatus = 500;
    worker.queueValidation();
    while (worker.runNextJob()) {
    }
    CHECK(targets.size() == 3);
    seen = 0;
    CHECK(worker.takeViewerStateIfChanged(seen).has_value());
}

// The requests go to api.nexusmods.com, so these tests only look at what must hold whether or not
// the network answers: a replaced or cancelled request leaves no result, and shutdown() returns.
void testNexusClientReplacedRequests()
{
    mb::NexusClient client{"test"};
    mb::ModQuery query;
    const std::uint64_t first = client.request(query);
    const std::uint64_t second = client.request(query);
    const std::uint64_t third = client.send("{}", query);
    CHECK(first != 0 && second > first && third > second);
    client.cancelRequests();
    mb::NexusResult result;
    CHECK(!client.takeResult(result));
    client.shutdown();
    CHECK(!client.takeResult(result));
}

}

void runNetworkTests()
{
    testSettingsReadBom();
    testSettingsPageSizeLimit();
    testSettingsApiKeyTrim();
    testSettingsApiKeyRejectsBadBytes();
    testResolveRedirectLocation();
    testCanRetryRequest();
    testViewerStateSkipsTrackedAfterRateLimit();
    testNexusClientReplacedRequests();
}
