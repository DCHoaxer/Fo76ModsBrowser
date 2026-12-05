#pragma once

#include "account_client.hpp"

#include <string>

namespace fallout76::modBrowser {

// Whether send() repeats a request that produced `response` on a new connection.
[[nodiscard]] bool canRetryRequest(RestMethod method, bool connectionWasReused, const RestResponse& response) noexcept;

inline constexpr wchar_t kApiHost[] = L"api.nexusmods.com";

// Sends REST requests to one Nexus Mods host over HTTPS with WinHTTP: the v1 requests of
// AccountWorker and InstallWorker to kApiHost, the OAuth token requests to kOAuthHost. The
// session and the connection stay open between requests. Redirects are not followed, so the
// credential header never goes to another host.
//
// authorizationHeader is called once per request, on the calling thread; an empty function sends
// no credential (the token endpoint).
//
// A GET that failed before any HTTP status was read on a connection that was already open is
// repeated once on a new connection. POST and DELETE are never repeated.
//
// One instance belongs to one thread.
class RestConnection final {
public:
    RestConnection(std::wstring host, AuthHeaderSource authorizationHeader, std::string applicationVersion);
    ~RestConnection();
    RestConnection(const RestConnection&) = delete;
    RestConnection& operator=(const RestConnection&) = delete;

    [[nodiscard]] RestResponse send(const RestRequest& request);

private:
    RestResponse sendOnce(const RestRequest& request);
    void closeHandles() noexcept;

    const std::wstring host_;
    const AuthHeaderSource authorizationHeader_;
    const std::string applicationVersion_;
    void* session_{};
    void* connection_{};
};

}
