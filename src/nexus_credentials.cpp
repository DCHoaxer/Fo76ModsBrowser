#include "nexus_credentials.hpp"

#include "file_io.hpp"

#include <Windows.h>
#include <dpapi.h>

#include <utility>

namespace fallout76::modBrowser {
namespace {

constexpr std::uint64_t kMaxLoginFileBytes = 64 * 1024;

bool runDpapi(bool protect, std::string_view input, std::string& output)
{
    DATA_BLOB in{static_cast<DWORD>(input.size()), reinterpret_cast<BYTE*>(const_cast<char*>(input.data()))};
    DATA_BLOB out{};
    const BOOL ok = protect
        ? CryptProtectData(&in, L"xScal ModBrowser login", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)
        : CryptUnprotectData(&in, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out);
    if (!ok)
        return false;
    output.assign(reinterpret_cast<const char*>(out.pbData), out.cbData);
    SecureZeroMemory(out.pbData, out.cbData);
    LocalFree(out.pbData);
    return true;
}

}

bool protectForUser(std::string_view plain, std::string& encrypted)
{
    return runDpapi(true, plain, encrypted);
}

bool unprotectForUser(std::string_view encrypted, std::string& plain)
{
    return runDpapi(false, encrypted, plain);
}

NexusCredentials::NexusCredentials(std::string apiKey, std::wstring tokenPath, std::string clientId,
    RestExecutor tokenExecutor, UnixClock clock)
    : apiKey_(std::move(apiKey)),
      tokenPath_(std::move(tokenPath)),
      clientId_(std::move(clientId)),
      tokenExecutor_(std::move(tokenExecutor)),
      clock_(std::move(clock))
{
}

void NexusCredentials::loadSavedLogin()
{
    const std::lock_guard lock{mutex_};
    if (!fileExists(tokenPath_))
        return;
    std::string encrypted;
    std::string json;
    OAuthTokens tokens;
    if (!readFileBytes(tokenPath_, kMaxLoginFileBytes, encrypted)) {
        logLine("[login] could not read the saved login");
        return;
    }
    // A file from another Windows user or another computer cannot be decrypted.
    if (!unprotectForUser(encrypted, json) || !readTokensJson(json, tokens)) {
        logLine("[login] the saved login is unreadable; deleting it");
        deleteLoginFile();
        return;
    }
    login_ = std::move(tokens);
    hasLogin_ = true;
    ++changeCount_;
    logLine("[login] saved Nexus login loaded");
}

std::string NexusCredentials::authorizationHeader()
{
    const std::lock_guard lock{mutex_};
    if (!login_)
        return apiKeyHeader(apiKey_);
    const std::int64_t now = clock_();
    const bool expiresSoon = now >= login_->expiresAt - kTokenRefreshMarginSeconds;
    const bool mayRetry = refreshFailedAt_ == 0 || now - refreshFailedAt_ >= kRefreshRetrySeconds;
    if (expiresSoon && mayRetry)
        refreshLogin();
    if (!login_)
        return apiKeyHeader(apiKey_);
    return bearerHeader(login_->accessToken);
}

void NexusCredentials::refreshLogin()
{
    const TokenResponse response =
        readTokenResponse(tokenExecutor_(buildTokenRefreshRequest(clientId_, login_->refreshToken)), clock_());
    if (response.error.empty()) {
        OAuthTokens tokens = response.tokens;
        // Nexus Mods may keep the refresh token and leave it out of the answer.
        if (tokens.refreshToken.empty())
            tokens.refreshToken = login_->refreshToken;
        login_ = std::move(tokens);
        refreshFailedAt_ = 0;
        saveLogin();
        logLine("[login] access token refreshed");
        return;
    }
    if (response.rejected) {
        logLine("[login] Nexus rejected the refresh token; logged out: " + response.error);
        forgetLogin();
        return;
    }
    refreshFailedAt_ = clock_();
    logLine("[login] token refresh failed; trying again in " + std::to_string(kRefreshRetrySeconds) +
        " s: " + response.error);
}

bool NexusCredentials::hasCredential()
{
    return hasLogin_ || !apiKey_.empty();
}

bool NexusCredentials::hasLogin()
{
    return hasLogin_;
}

void NexusCredentials::setLogin(const OAuthTokens& tokens)
{
    const std::lock_guard lock{mutex_};
    login_ = tokens;
    refreshFailedAt_ = 0;
    saveLogin();
    hasLogin_ = true;
    ++changeCount_;
}

void NexusCredentials::clearLogin()
{
    const std::lock_guard lock{mutex_};
    if (!login_ && !fileExists(tokenPath_))
        return;
    forgetLogin();
}

void NexusCredentials::forgetLogin()
{
    login_.reset();
    refreshFailedAt_ = 0;
    deleteLoginFile();
    hasLogin_ = false;
    ++changeCount_;
}

void NexusCredentials::saveLogin()
{
    std::string encrypted;
    if (!protectForUser(writeTokensJson(*login_), encrypted)) {
        logLine("[login] could not encrypt the login; it is kept until the game closes");
        return;
    }
    if (!writeFileViaTemp(tokenPath_, encrypted))
        logLine("[login] could not save the login; it is kept until the game closes");
}

void NexusCredentials::deleteLoginFile()
{
    if (fileExists(tokenPath_) && !DeleteFileW(tokenPath_.c_str()))
        logLine("[login] could not delete the saved login (error " + std::to_string(GetLastError()) + ")");
}

std::uint64_t NexusCredentials::changeCount()
{
    return changeCount_;
}

void NexusCredentials::logLine(std::string line)
{
    const std::lock_guard lock{logMutex_};
    logLines_.push_back(std::move(line));
}

std::vector<std::string> NexusCredentials::takeLogLines()
{
    const std::lock_guard lock{logMutex_};
    return std::exchange(logLines_, {});
}

}
