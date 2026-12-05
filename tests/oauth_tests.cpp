#include "test_support.hpp"

#include "account_worker.hpp"
#include "file_io.hpp"
#include "nexus_credentials.hpp"
#include "nexus_login.hpp"
#include "oauth.hpp"
#include "oauth_callback.hpp"

#include <WinSock2.h>
#include <WS2tcpip.h>

#include <Windows.h>

#include <atomic>
#include <string>
#include <thread>
#include <vector>

namespace {

namespace mb = fallout76::modBrowser;

// The 32 octets of the code verifier in RFC 7636, appendix B.
const std::string kRfcVerifierOctets{"\x74\x18\xdf\xb4\x97\x99\xe0\x25\x4f\xfa\x60\x7d\xd8\xad\xbb\xba"
                                     "\x16\xd4\x25\x4d\x69\xd6\xbf\xf0\x5b\x58\x05\x58\x53\x84\x8d\x79",
    32};

mb::RestResponse makeResponse(int status, std::string body)
{
    mb::RestResponse response;
    response.httpStatus = status;
    response.body = std::move(body);
    return response;
}

std::wstring makeLoginPath(const wchar_t* suffix)
{
    const std::wstring directory = testSupport::makeTempDirectory() + L"_oauth_" + suffix;
    CHECK(mb::createDirectories(directory));
    const std::wstring path = directory + L"\\ModBrowserLogin.dat";
    DeleteFileW(path.c_str());
    return path;
}

void testBase64UrlAndSha256()
{
    CHECK(mb::encodeBase64Url("") == "");
    CHECK(mb::encodeBase64Url("f") == "Zg");
    CHECK(mb::encodeBase64Url("fo") == "Zm8");
    CHECK(mb::encodeBase64Url("foo") == "Zm9v");
    CHECK(mb::encodeBase64Url("\xfb\xff") == "-_8");
    CHECK(mb::encodeBase64Url(mb::sha256("abc")) == "ungWv48Bz-pBQUDeXa4iI7ADYaOWF3qctBD_YfIAFa0");
    CHECK(mb::randomBytes(32).size() == 32);
}

void testPkceValues()
{
    const mb::PkceValues pkce = mb::makePkceValues(kRfcVerifierOctets, "\x01\x02\x03");
    CHECK(pkce.verifier == "dBjftJeZ4CVP-mB92K27uhbUJU1p1r_wW1gFWFOEjXk");
    CHECK(pkce.challenge == "E9Melhoa2OwvFrEMTJguCHaoeK1t8URWbuGJSstw-cM");
    CHECK(pkce.state == "AQID");

    const std::string url = mb::buildAuthorizeUrl("test client", pkce);
    CHECK(url.rfind("https://users.nexusmods.com/oauth/authorize?response_type=code&", 0) == 0);
    CHECK(url.find("&client_id=test%20client&") != std::string::npos);
    CHECK(url.find("&redirect_uri=http%3A%2F%2F127.0.0.1%3A41876%2Fcallback&") != std::string::npos);
    CHECK(url.find("&scope=openid%20profile%20email&") != std::string::npos);
    CHECK(url.find("&code_challenge=E9Melhoa2OwvFrEMTJguCHaoeK1t8URWbuGJSstw-cM&code_challenge_method=S256&") !=
        std::string::npos);
    CHECK(url.find("&state=AQID") != std::string::npos);
    // The verifier itself never goes to the browser.
    CHECK(url.find(pkce.verifier) == std::string::npos);
}

void testTokenRequests()
{
    const mb::RestRequest exchange = mb::buildCodeExchangeRequest("app", "a b", "verifier");
    CHECK(exchange.method == mb::RestMethod::Post && exchange.target == "/oauth/token");
    CHECK(exchange.body ==
        "grant_type=authorization_code&client_id=app&redirect_uri=http%3A%2F%2F127.0.0.1%3A41876%2Fcallback"
        "&code=a%20b&code_verifier=verifier");
    const mb::RestRequest refresh = mb::buildTokenRefreshRequest("app", "r/1");
    CHECK(refresh.method == mb::RestMethod::Post && refresh.target == "/oauth/token");
    CHECK(refresh.body == "grant_type=refresh_token&client_id=app&refresh_token=r%2F1");
    CHECK(mb::describeRequest(refresh).find("r%2F1") == std::string::npos);
}

void testReadTokenResponse()
{
    mb::TokenResponse read = mb::readTokenResponse(makeResponse(200,
        "{\"access_token\":\"AT\",\"token_type\":\"Bearer\",\"expires_in\":21600,\"refresh_token\":\"RT\","
        "\"scope\":\"openid\",\"created_at\":1700000000}"), 5);
    CHECK(read.error.empty() && !read.rejected);
    CHECK(read.tokens.accessToken == "AT" && read.tokens.refreshToken == "RT");
    CHECK(read.tokens.expiresAt == 1700000000 + 21600);

    // Without created_at the expiry counts from now.
    read = mb::readTokenResponse(makeResponse(200, "{\"access_token\":\"AT\",\"expires_in\":\"60\"}"), 1000);
    CHECK(read.error.empty() && read.tokens.expiresAt == 1060 && read.tokens.refreshToken.empty());

    read = mb::readTokenResponse(makeResponse(200, "{\"access_token\":\"\",\"expires_in\":60}"), 0);
    CHECK(read.error == "The Nexus login response could not be read" && !read.rejected);
    read = mb::readTokenResponse(makeResponse(200, "not json"), 0);
    CHECK(!read.error.empty() && !read.rejected);

    read = mb::readTokenResponse(
        makeResponse(400, "{\"error\":\"invalid_grant\",\"error_description\":\"The refresh token is invalid.\"}"), 0);
    CHECK(read.rejected && read.error == "Nexus refused the login: The refresh token is invalid.");
    read = mb::readTokenResponse(makeResponse(401, "{\"error\":\"invalid_client\"}"), 0);
    CHECK(read.rejected && read.error == "Nexus refused the login: invalid_client");
    read = mb::readTokenResponse(makeResponse(502, "<html>"), 0);
    CHECK(!read.rejected && read.error == "Nexus returned HTTP 502");

    mb::RestResponse failed;
    failed.networkError = "WinHttpSendRequest failed with error 12002";
    read = mb::readTokenResponse(failed, 0);
    CHECK(!read.rejected && read.error == "Nexus request failed: WinHttpSendRequest failed with error 12002");
}

void testReadCallbackRequest()
{
    mb::CallbackRequest request = mb::readCallbackRequest("GET /callback?code=a%2Bb+c&state=xyz HTTP/1.1");
    CHECK(request.isCallback && request.code == "a+b c" && request.state == "xyz" && request.error.empty());
    request = mb::readCallbackRequest("GET /callback?error=access_denied&state=xyz HTTP/1.1");
    CHECK(request.isCallback && request.error == "access_denied" && request.code.empty());
    request = mb::readCallbackRequest("GET /callback HTTP/1.1");
    CHECK(request.isCallback && request.code.empty() && request.state.empty());
    CHECK(!mb::readCallbackRequest("GET /favicon.ico HTTP/1.1").isCallback);
    CHECK(!mb::readCallbackRequest("GET /callbackx?code=1 HTTP/1.1").isCallback);
    CHECK(!mb::readCallbackRequest("POST /callback?code=1 HTTP/1.1").isCallback);
    CHECK(!mb::readCallbackRequest("").isCallback);

    const std::string page = mb::buildCallbackHttpResponse(true);
    const std::size_t bodyStart = page.find("\r\n\r\n");
    CHECK(page.rfind("HTTP/1.1 200 OK\r\n", 0) == 0 && bodyStart != std::string::npos);
    if (bodyStart != std::string::npos)
        CHECK(page.find("Content-Length: " + std::to_string(page.size() - bodyStart - 4) + "\r\n") != std::string::npos);
    CHECK(mb::buildCallbackHttpResponse(false).rfind("HTTP/1.1 404 Not Found\r\n", 0) == 0);
}

void testTokensJsonAndDpapi()
{
    const mb::OAuthTokens tokens{"A\"T", "RT", 1234};
    mb::OAuthTokens read;
    CHECK(mb::readTokensJson(mb::writeTokensJson(tokens), read) && read == tokens);
    CHECK(!mb::readTokensJson("{\"accessToken\":\"A\",\"refreshToken\":\"\",\"expiresAt\":1}", read));
    CHECK(!mb::readTokensJson("[]", read));

    std::string encrypted;
    std::string plain;
    CHECK(mb::protectForUser("secret text", encrypted) && encrypted.find("secret") == std::string::npos);
    CHECK(mb::unprotectForUser(encrypted, plain) && plain == "secret text");
    CHECK(!mb::unprotectForUser("not a DPAPI blob", plain));
}

// Records the token requests and answers them from `answer`.
struct FakeTokenServer final {
    std::vector<mb::RestRequest> requests;
    mb::RestResponse answer;

    mb::RestExecutor executor()
    {
        return [this](const mb::RestRequest& request) {
            requests.push_back(request);
            return answer;
        };
    }
};

void testCredentialsApiKeyAndLogin()
{
    const std::wstring path = makeLoginPath(L"login");
    FakeTokenServer server;
    std::int64_t now = 1000;
    mb::NexusCredentials credentials{"KEY", path, "app", server.executor(), [&] { return now; }};
    credentials.loadSavedLogin();
    CHECK(credentials.changeCount() == 0);
    CHECK(credentials.hasCredential() && !credentials.hasLogin());
    CHECK(credentials.authorizationHeader() == "apikey: KEY\r\n");

    credentials.setLogin(mb::OAuthTokens{"AT1", "RT1", now + 3600});
    CHECK(credentials.changeCount() == 1 && credentials.hasLogin());
    CHECK(credentials.authorizationHeader() == "Authorization: Bearer AT1\r\n");
    CHECK(server.requests.empty());
    CHECK(mb::fileExists(path));
    // The file holds no token in plain text.
    CHECK(testSupport::readWholeFile(path).find("AT1") == std::string::npos);

    // A second plugin start reads the saved login.
    mb::NexusCredentials restarted{"", path, "app", server.executor(), [&] { return now; }};
    restarted.loadSavedLogin();
    CHECK(restarted.hasLogin() && restarted.changeCount() == 1);
    CHECK(restarted.authorizationHeader() == "Authorization: Bearer AT1\r\n");

    restarted.clearLogin();
    CHECK(!restarted.hasLogin() && !restarted.hasCredential() && restarted.changeCount() == 2);
    CHECK(!mb::fileExists(path));
    CHECK(restarted.authorizationHeader().empty());
    restarted.clearLogin();
    CHECK(restarted.changeCount() == 2);

    // A file that cannot be decrypted is deleted.
    CHECK(testSupport::writeWholeFile(path, "garbage"));
    mb::NexusCredentials broken{"", path, "app", server.executor(), [&] { return now; }};
    broken.loadSavedLogin();
    CHECK(!broken.hasLogin() && !mb::fileExists(path));
    CHECK(broken.takeLogLines().size() == 1);
}

void testCredentialsRefresh()
{
    const std::wstring path = makeLoginPath(L"refresh");
    FakeTokenServer server;
    std::int64_t now = 10'000;
    mb::NexusCredentials credentials{"KEY", path, "app", server.executor(), [&] { return now; }};
    credentials.setLogin(mb::OAuthTokens{"AT1", "RT1", now + mb::kTokenRefreshMarginSeconds + 10});
    CHECK(credentials.authorizationHeader() == "Authorization: Bearer AT1\r\n");
    CHECK(server.requests.empty());

    // Within the margin the token is refreshed first; a missing refresh_token keeps the old one.
    now += 20;
    server.answer = makeResponse(200, "{\"access_token\":\"AT2\",\"expires_in\":3600}");
    CHECK(credentials.authorizationHeader() == "Authorization: Bearer AT2\r\n");
    CHECK(server.requests.size() == 1);
    if (server.requests.size() == 1)
        CHECK(server.requests[0].body == "grant_type=refresh_token&client_id=app&refresh_token=RT1");
    CHECK(credentials.changeCount() == 1);
    mb::NexusCredentials reread{"", path, "app", server.executor(), [&] { return now; }};
    reread.loadSavedLogin();
    CHECK(reread.authorizationHeader() == "Authorization: Bearer AT2\r\n");

    // A server error keeps the old token and waits kRefreshRetrySeconds before the next try.
    now += 3600;
    server.answer = makeResponse(503, "");
    CHECK(credentials.authorizationHeader() == "Authorization: Bearer AT2\r\n");
    CHECK(credentials.authorizationHeader() == "Authorization: Bearer AT2\r\n");
    CHECK(server.requests.size() == 2);
    now += mb::kRefreshRetrySeconds;
    CHECK(credentials.authorizationHeader() == "Authorization: Bearer AT2\r\n");
    CHECK(server.requests.size() == 3);
    if (server.requests.size() == 3)
        CHECK(server.requests[2].body.find("refresh_token=RT1") != std::string::npos);

    // A rejected refresh token logs out; the apiKey is used again.
    now += mb::kRefreshRetrySeconds;
    server.answer = makeResponse(400, "{\"error\":\"invalid_grant\"}");
    CHECK(credentials.authorizationHeader() == "apikey: KEY\r\n");
    CHECK(!credentials.hasLogin() && credentials.changeCount() == 2);
    CHECK(!mb::fileExists(path));
    bool loggedRejection = false;
    for (const std::string& line : credentials.takeLogLines())
        loggedRejection = loggedRejection || line.find("rejected the refresh token") != std::string::npos;
    CHECK(loggedRejection);
}

// A login environment whose browser and listener are fakes. The browser "opens" the URL by
// remembering the state parameter; the listener returns callbackLine with that state filled in.
struct FakeLoginWorld final {
    FakeTokenServer server;
    std::string listenerError;
    bool browserOpens{true};
    // "{state}" is replaced with the state of the URL the browser got.
    std::string callbackLine{"GET /callback?code=CODE&state={state} HTTP/1.1"};
    bool callbackArrives{true};
    std::string waitError;
    bool cancelDuringWait{};
    std::string openedUrl;
    int listenerOpens{};
    int listenerCloses{};
    mb::NexusLogin* login{};

    mb::LoginEnvironment environment()
    {
        mb::LoginEnvironment environment;
        environment.openListener = [this] {
            ++listenerOpens;
            return listenerError;
        };
        environment.waitForCallback = [this](const std::atomic<bool>& cancel, std::string& error) -> std::optional<std::string> {
            if (cancelDuringWait) {
                login->cancelLogin();
                CHECK(cancel.load());
                return std::nullopt;
            }
            error = waitError;
            if (!callbackArrives)
                return std::nullopt;
            std::string line = callbackLine;
            const std::size_t at = line.find("{state}");
            if (at != std::string::npos) {
                const std::size_t stateStart = openedUrl.find("&state=");
                line.replace(at, 7, stateStart == std::string::npos ? std::string{} : openedUrl.substr(stateStart + 7));
            }
            return line;
        };
        environment.closeListener = [this] { ++listenerCloses; };
        environment.openBrowser = [this](const std::string& url) {
            openedUrl = url;
            return browserOpens;
        };
        environment.sendTokenRequest = server.executor();
        environment.randomBytes = [](std::size_t count) { return std::string(count, '\x07'); };
        environment.clock = [] { return std::int64_t{5000}; };
        return environment;
    }
};

struct LoginRun final {
    mb::LoginState state;
    bool hasLogin{};
};

LoginRun runFakeLogin(FakeLoginWorld& world, const wchar_t* suffix)
{
    mb::NexusCredentials credentials{"", makeLoginPath(suffix), "app", {}, [] { return std::int64_t{5000}; }};
    mb::NexusLogin login{credentials, "app", world.environment()};
    world.login = &login;
    login.runLogin();
    std::uint64_t seen = 0;
    LoginRun run;
    if (const auto state = login.takeStateIfChanged(seen))
        run.state = *state;
    run.hasLogin = credentials.hasLogin();
    world.login = nullptr;
    credentials.clearLogin();
    return run;
}

void testLoginFlow()
{
    FakeLoginWorld world;
    world.server.answer = makeResponse(200,
        "{\"access_token\":\"AT\",\"refresh_token\":\"RT\",\"expires_in\":3600,\"created_at\":5000}");
    LoginRun run = runFakeLogin(world, L"flow_ok");
    CHECK(run.hasLogin && !run.state.pending && run.state.error.empty());
    CHECK(world.listenerOpens == 1 && world.listenerCloses == 1);
    // The verifier of seven-filled bytes goes to the token endpoint, its challenge to the browser.
    const mb::PkceValues expected = mb::makePkceValues(std::string(32, '\x07'), std::string(16, '\x07'));
    CHECK(world.openedUrl == mb::buildAuthorizeUrl("app", expected));
    CHECK(world.server.requests.size() == 1);
    if (world.server.requests.size() == 1)
        CHECK(world.server.requests[0].body == mb::buildCodeExchangeRequest("app", "CODE", expected.verifier).body);

    world = {};
    world.callbackLine = "GET /callback?code=CODE&state=other HTTP/1.1";
    run = runFakeLogin(world, L"flow_state");
    CHECK(!run.hasLogin && run.state.error == "The login answer did not belong to this login; try again");
    CHECK(world.server.requests.empty());

    world = {};
    world.callbackLine = "GET /callback?error=access_denied&state={state} HTTP/1.1";
    run = runFakeLogin(world, L"flow_denied");
    CHECK(!run.hasLogin && run.state.error == "The Nexus login was declined");

    world = {};
    world.listenerError = "Port 41876 is in use by another program";
    run = runFakeLogin(world, L"flow_port");
    CHECK(run.state.error == "Could not receive the login on port 41876: Port 41876 is in use by another program");
    CHECK(world.openedUrl.empty());

    world = {};
    world.browserOpens = false;
    run = runFakeLogin(world, L"flow_browser");
    CHECK(run.state.error == "Could not open the browser for the Nexus login" && world.listenerCloses == 1);

    world = {};
    world.callbackArrives = false;
    run = runFakeLogin(world, L"flow_timeout");
    CHECK(run.state.error == "The Nexus login timed out" && !run.state.pending);

    world = {};
    world.cancelDuringWait = true;
    run = runFakeLogin(world, L"flow_cancel");
    CHECK(!run.hasLogin && !run.state.pending && run.state.error.empty());

    world = {};
    world.server.answer = makeResponse(400, "{\"error\":\"invalid_grant\"}");
    run = runFakeLogin(world, L"flow_exchange");
    CHECK(!run.hasLogin && run.state.error == "Nexus refused the login: invalid_grant");
}

void testLoginWithoutClientId()
{
    FakeLoginWorld world;
    mb::NexusCredentials credentials{"", makeLoginPath(L"noclient"), "", {}, [] { return std::int64_t{0}; }};
    mb::NexusLogin login{credentials, "", world.environment()};
    CHECK(!login.isAvailable());
    login.beginLogin();
    CHECK(!login.isPending() && world.listenerOpens == 0);
}

void testAccountWorkerReset()
{
    bool hasCredential = false;
    int validations = 0;
    mb::AccountWorker worker{[&] { return hasCredential; },
        [&](const mb::RestRequest& request) {
            mb::RestResponse response;
            if (request.target == "/v1/users/validate.json") {
                ++validations;
                response.httpStatus = 200;
                response.body = testSupport::readTestFile(L"data\\account_validate.json");
            } else {
                response.httpStatus = 200;
                response.body = "[]";
            }
            return response;
        },
        [] { return std::uint64_t{1000}; }};
    std::uint64_t seen = 0;
    auto account = worker.takeAccountIfChanged(seen);
    CHECK(account && !account->account.loggedIn);

    // Logging in queues the validation.
    hasCredential = true;
    worker.resetAccount();
    while (worker.runNextJob()) {
    }
    CHECK(validations == 1);
    account = worker.takeAccountIfChanged(seen);
    CHECK(account && account->account.loggedIn);

    // Logging out reports the logged-out account at once.
    hasCredential = false;
    worker.resetAccount();
    CHECK(!worker.runNextJob());
    account = worker.takeAccountIfChanged(seen);
    CHECK(account && !account->account.loggedIn && account->account.error.empty());
}

// Connects to the listener, sends one request line and returns the response.
std::string sendToListener(std::uint16_t port, const std::string& requestLine)
{
    const SOCKET client = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(port);
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    std::string response;
    if (connect(client, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) == 0) {
        const std::string request = requestLine + "\r\nHost: 127.0.0.1\r\n\r\n";
        send(client, request.data(), static_cast<int>(request.size()), 0);
        char buffer[4096];
        for (int received = 0; (received = recv(client, buffer, sizeof(buffer), 0)) > 0;)
            response.append(buffer, static_cast<std::size_t>(received));
    }
    closesocket(client);
    return response;
}

void testCallbackListener()
{
    WSADATA data{};
    WSAStartup(MAKEWORD(2, 2), &data);
    // Another port than the real one, so a running game does not get in the way.
    constexpr std::uint16_t kTestPort = 41899;
    mb::CallbackListener listener;
    CHECK(listener.open(kTestPort).empty());
    mb::CallbackListener second;
    CHECK(second.open(kTestPort).find("in use") != std::string::npos);

    std::string faviconResponse;
    std::string callbackResponse;
    std::thread browser{[&] {
        faviconResponse = sendToListener(kTestPort, "GET /favicon.ico HTTP/1.1");
        callbackResponse = sendToListener(kTestPort, "GET /callback?code=C&state=S HTTP/1.1");
    }};
    std::atomic<bool> cancel{};
    std::string error;
    const std::optional<std::string> line = listener.waitForCallback(10'000, cancel, error);
    browser.join();
    CHECK(line && *line == "GET /callback?code=C&state=S HTTP/1.1" && error.empty());
    CHECK(faviconResponse.rfind("HTTP/1.1 404", 0) == 0);
    CHECK(callbackResponse.rfind("HTTP/1.1 200 OK", 0) == 0);

    cancel = true;
    CHECK(!listener.waitForCallback(10'000, cancel, error) && error.empty());
    cancel = false;
    CHECK(!listener.waitForCallback(300, cancel, error) && error.empty());
    listener.close();
    CHECK(second.open(kTestPort).empty());
    second.close();
    WSACleanup();
}

}

void runOAuthTests()
{
    testBase64UrlAndSha256();
    testPkceValues();
    testTokenRequests();
    testReadTokenResponse();
    testReadCallbackRequest();
    testTokensJsonAndDpapi();
    testCredentialsApiKeyAndLogin();
    testCredentialsRefresh();
    testLoginFlow();
    testLoginWithoutClientId();
    testAccountWorkerReset();
    testCallbackListener();
}
