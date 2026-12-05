// Nexus Mods browser for the Fallout 76 main menu.
//
// The plugin loads ModBrowser.swf into seventysixmenu.swf. The SWF adds the
// MODS entry and draws the window; the plugin runs the Nexus Mods requests,
// hands the pages to the SWF and forwards pad buttons that the game does not
// deliver to the SWF.

#include "xscal/json.hpp"
#include "xscal/movie.hpp"

#include <Windows.h>
#include <shellapi.h>

#include "account_worker.hpp"
#include "browser_settings.hpp"
#include "description_blocks.hpp"
#include "detail_image_loader.hpp"
#include "file_download.hpp"
#include "gamepad_buttons.hpp"
#include "install_worker.hpp"
#include "menu_diagnostics.hpp"
#include "mod_cache.hpp"
#include "mod_files.hpp"
#include "mod_page.hpp"
#include "nexus_client.hpp"
#include "nexus_credentials.hpp"
#include "nexus_login.hpp"
#include "oauth.hpp"
#include "oauth_callback.hpp"
#include "rest_connection.hpp"
#include "swf_link.hpp"
#include "thumbnail_loader.hpp"
#include "ui_language.hpp"
#include "version.hpp"

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace {

using namespace fallout76::modBrowser;

constexpr std::uint64_t kMaxSettingsFileSize = 1 << 20;
constexpr std::uint32_t kDiagnosticsFrames = 300;
// setThumbnail strings are hundreds of kilobytes, so only a few go into one frame.
constexpr std::size_t kThumbnailsPerFrame = 2;
constexpr std::uint32_t kMenuItemsPollFrames = 10;
constexpr std::uint64_t kCategoriesRetryMs = 60'000;
// Frames after the window closed during which content.takeTrace() is still read.
constexpr std::uint32_t kTraceFramesAfterClose = 180;
constexpr char kCategoriesCacheKey[] = "categories";
constexpr char kDefaultMenuEntry[] = "Browse mods";

const XScalHost* host = nullptr;
BrowserSettings settings;
// The main menu entry in the game's language, upper case like the game's entries. Set in load().
std::string menuEntryText;
// {"key":"text",...} of every other text of ModBrowser_lang.json, for content.setTexts(). Empty
// without the file. Set in load().
std::string windowTextsJson;
// Created in load() and never deleted. xScal has no plugin unload call, and a
// destructor that joins a worker would run during process exit, after
// Windows has already stopped every other thread.
NexusClient* pageClient = nullptr;
NexusClient* categoryClient = nullptr;
// Its own client, so that a details request does not replace a page request.
NexusClient* detailsClient = nullptr;
ModCache* cache = nullptr;
SwfLink* swfLink = nullptr;
InvokeLog* invokeLog = nullptr;
// Null when the thumbnails setting is false.
ThumbnailLoader* thumbnailLoader = nullptr;
// Null when the thumbnails setting is false; the details view then has no images.
DetailImageLoader* detailImageLoader = nullptr;
// Runs the Nexus Mods v1 requests of the logged-in user. Never null after load() succeeded.
AccountWorker* accountWorker = nullptr;
// The OAuth login or the apiKey that every v1 request sends. Never null after load() succeeded.
NexusCredentials* credentials = nullptr;
// The browser login. Never null after load() succeeded.
NexusLogin* nexusLogin = nullptr;
// Movie thread only: the login state last read from nexusLogin, the credential change count the
// account worker was last reset for, and a number that grows whenever either changed, so every
// movie resends the account with the new login part.
LoginState loginState;
std::uint64_t loginStateVersion = 0;
std::uint64_t seenCredentialChange = 0;
std::uint64_t loginViewVersion = 0;
// Reads the first connected pad through the game's XInput DLL. Never null after load() succeeded.
PadReader* padReader = nullptr;
// Downloads, installs and uninstalls mods. Never null after load() succeeded.
InstallWorker* installWorker = nullptr;
// The file list of the install overlay.
NexusClient* filesClient = nullptr;
// The files of every installed mod, for the update check.
NexusClient* updateClient = nullptr;

// A page that came from a fresh cache file. It is stored here because no
// worker result will arrive for it. Guarded by cachedPageMutex.
struct LoadedPage final {
    ModQuery query;
    ModPage page;
    // -1 for a page from the network just now.
    std::int64_t cachedAgeSeconds{-1};
};
std::mutex cachedPageMutex;
std::optional<LoadedPage> cachedPage;

// True from the first requestPage() call of the window until closeBrowser().
std::atomic<bool> windowOpen{};
// True when the newest page request came from the window. The F7 debug
// request clears it, so its page is only logged.
std::atomic<bool> windowRequestIsNewest{};
// requestPage() sets it; onFrame() then calls content.setLoading(true).
std::atomic<bool> loadingPending{};
// Set by F7; the next page is logged with its first mod names.
std::atomic<bool> debugPageRequested{};
// The mod of the newest requestDetails() call whose result has not been
// delivered yet; 0 when there is none.
std::atomic<std::int64_t> pendingDetailsModId{};
// Kinds of details request failures that were logged. Used on the movie thread only.
std::set<std::string> loggedDetailsFailures;

// The category names as a JSON array, empty until the first successful
// request or cache read. Kept for the whole session. Guarded by categoriesMutex.
std::mutex categoriesMutex;
std::string categoriesJson;
bool categoriesInFlight = false;
// GetTickCount64() value before which no new category request starts.
std::uint64_t categoriesRetryAfterMs = 0;
// Set when setCategories() was called for the current movie.
std::atomic<bool> categoriesSent{};

// The mod of the newest requestModFiles() call whose result has not been delivered yet; 0 when there is none.
std::atomic<std::int64_t> pendingFilesModId{};
// Set when the update check runs or has run in this game session. A failed check clears it, and
// updateCheckRetryAfterMs keeps the next try at least a minute away.
std::atomic<bool> updateCheckStarted{};
std::atomic<std::uint64_t> updateCheckRetryAfterMs{};

// The account as last sent to the window. installFile() checks Premium with it.
std::mutex knownAccountMutex;
AccountInfo knownAccount;

// All files of a mod from the newest file list or update check, for installFile() and for the
// update flags. Guarded by knownFilesMutex.
std::mutex knownFilesMutex;
std::map<std::int64_t, std::vector<ModFile>> knownFiles;
// Set when knownFiles changed, so the install state is sent again.
std::atomic<bool> installStateStale{};

std::wstring findPluginDirectory()
{
    HMODULE module = nullptr;
    if (GetModuleHandleExW(
            GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCWSTR>(&findPluginDirectory), &module) == 0)
        return {};
    wchar_t path[MAX_PATH];
    const DWORD length = GetModuleFileNameW(module, path, MAX_PATH);
    if (length == 0 || length >= MAX_PATH)
        return {};
    std::wstring directory{path, length};
    directory.resize(directory.find_last_of(L'\\') + 1);
    return directory;
}

bool readFileText(const std::wstring& path, std::string& text)
{
    const HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return false;
    LARGE_INTEGER size{};
    bool read = false;
    if (GetFileSizeEx(file, &size) != 0 && size.QuadPart > 0 &&
        static_cast<std::uint64_t>(size.QuadPart) <= kMaxSettingsFileSize) {
        text.resize(static_cast<std::size_t>(size.QuadPart));
        DWORD count = 0;
        read = ReadFile(file, text.data(), static_cast<DWORD>(text.size()), &count, nullptr) != 0 &&
            count == text.size();
    }
    CloseHandle(file);
    return read;
}

// Picks the texts from ModBrowser_lang.json, as BrowserHistory does with its file: the menu entry,
// the texts of the window (content.setTexts) and the plugin's own messages (uiText). Runs before any
// worker thread starts, because the workers read the uiText table.
void loadTexts(const std::wstring& pluginDirectory)
{
    std::string json;
    const std::string gameLanguage = readGameLanguage();
    LanguageTexts picked;
    if (readFileText(pluginDirectory + L"ModBrowser_lang.json", json)) {
        picked = pickLanguageTexts(json, gameLanguage);
        if (!picked.error.empty())
            xscal::log(host, "ModBrowser_lang.json is %s; using built-in English", picked.error.c_str());
    } else {
        xscal::log(host, "No readable ModBrowser_lang.json; using built-in English");
    }
    const auto entry = picked.texts.find("menu_entry");
    menuEntryText = toUpperText(entry != picked.texts.end() ? entry->second : kDefaultMenuEntry);
    if (entry != picked.texts.end())
        picked.texts.erase(entry);
    if (!picked.texts.empty())
        windowTextsJson = writeTextsJson(picked.texts);
    xscal::log(host, "[menu] entry text '%s', %zu texts (sLanguage '%s', language %s)", menuEntryText.c_str(),
        picked.texts.size(), gameLanguage.c_str(), picked.code.empty() ? "built-in" : picked.code.c_str());
    setUiTexts(std::move(picked.texts));
}

void loadSettings(const std::wstring& pluginDirectory)
{
    std::string json;
    if (!readFileText(pluginDirectory + L"ModBrowser.json", json)) {
        xscal::log(host, "No readable ModBrowser.json; using the default settings");
        return;
    }
    const SettingsParseResult parsed = parseSettings(json, settings);
    if (!parsed.ok) {
        xscal::log(host, "ModBrowser.json is %s; using the default settings", parsed.error.c_str());
        return;
    }
    for (const std::string& warning : parsed.warnings)
        xscal::log(host, "ModBrowser.json: %s", warning.c_str());
}

bool isGameWindowForeground() noexcept
{
    DWORD processId = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &processId);
    return processId == GetCurrentProcessId();
}

ModQuery makeFirstPageQuery()
{
    ModQuery query;
    query.sort = settings.defaultSort;
    query.count = settings.pageSize;
    query.includeAdult = settings.showAdult;
    return query;
}

// Answers from the cache file when it is younger than cacheMinutes. Otherwise
// queues a network request; takeLoadedPage() returns its page later. Never
// waits for the network.
void requestPage(const ModQuery& query)
{
    CacheEntry entry;
    if (cache->read(makeCacheKey(query), entry) &&
        isFresh(entry.savedAt, unixTimeNow(), settings.cacheMinutes)) {
        ModPage page = parseModPage(entry.body);
        if (page.error.empty()) {
            pageClient->cancelRequests();
            const std::lock_guard lock{cachedPageMutex};
            cachedPage = LoadedPage{query, std::move(page), unixTimeNow() - entry.savedAt};
            return;
        }
    }
    {
        // A cache answer of an earlier call in the same frame is older than this request.
        const std::lock_guard lock{cachedPageMutex};
        cachedPage.reset();
    }
    pageClient->request(query);
}

// Returns the newest page that requestPage() started, once it is ready. When the
// request failed and an older cache file exists, returns that page with its age.
// Otherwise the page carries the error text.
bool takeLoadedPage(LoadedPage& loaded)
{
    {
        const std::lock_guard lock{cachedPageMutex};
        if (cachedPage) {
            loaded = std::move(*cachedPage);
            cachedPage.reset();
            return true;
        }
    }

    NexusResult result;
    if (!pageClient->takeResult(result))
        return false;

    loaded.query = result.query;
    loaded.page = readResponse(result.httpStatus, result.body, result.networkError);
    loaded.cachedAgeSeconds = -1;
    if (result.query.installedOnly) {
        if (!loaded.page.error.empty())
            xscal::log(host, "[install] installed page request failed: %s", loaded.page.error.c_str());
        return true;
    }
    const std::string key = makeCacheKey(result.query);
    if (loaded.page.error.empty()) {
        if (!cache->write(key, result.body, unixTimeNow()))
            xscal::log(host, "Could not write the page cache file %s", key.c_str());
        return true;
    }

    xscal::log(host, "Request failed: %s", loaded.page.error.c_str());
    CacheEntry entry;
    if (cache->read(key, entry)) {
        ModPage older = parseModPage(entry.body);
        if (older.error.empty()) {
            loaded.page = std::move(older);
            loaded.cachedAgeSeconds = unixTimeNow() - entry.savedAt;
        }
    }
    return true;
}

// Starts the category request unless the names are known, a request is
// running, or the last one failed less than a minute ago.
void requestCategories()
{
    const std::lock_guard lock{categoriesMutex};
    if (!categoriesJson.empty() || categoriesInFlight || GetTickCount64() < categoriesRetryAfterMs)
        return;

    CacheEntry entry;
    if (cache->read(kCategoriesCacheKey, entry) &&
        isFresh(entry.savedAt, unixTimeNow(), settings.cacheMinutes)) {
        const CategoryList list = parseCategories(entry.body);
        if (list.error.empty()) {
            categoriesJson = writeCategoriesJson(list.names);
            return;
        }
    }
    categoriesInFlight = true;
    categoryClient->send(buildCategoriesRequestBody());
}

// Moves a finished category request into categoriesJson. When the request
// failed, an older cache file is used if there is one.
void takeCategories()
{
    NexusResult result;
    if (!categoryClient->takeResult(result))
        return;

    CategoryList list = readCategoriesResponse(result.httpStatus, result.body, result.networkError);
    const std::lock_guard lock{categoriesMutex};
    categoriesInFlight = false;
    if (list.error.empty()) {
        if (!cache->write(kCategoriesCacheKey, result.body, unixTimeNow()))
            xscal::log(host, "Could not write the category cache file");
    } else {
        xscal::log(host, "Category request failed: %s", list.error.c_str());
        CacheEntry entry;
        if (cache->read(kCategoriesCacheKey, entry))
            list = parseCategories(entry.body);
    }
    if (list.error.empty()) {
        categoriesJson = writeCategoriesJson(list.names);
        xscal::log(host, "[link] %zu categories", list.names.size());
    } else {
        categoriesRetryAfterMs = GetTickCount64() + kCategoriesRetryMs;
    }
}

// Asks Nexus Mods once per game session for the files of the installed mods, so the window can
// mark the mods that have a newer file.
void startUpdateCheck()
{
    std::vector<std::int64_t> modIds;
    for (const InstalledMod& mod : installWorker->recordSnapshot().installed)
        modIds.push_back(mod.modId);
    if (modIds.empty() || GetTickCount64() < updateCheckRetryAfterMs.load() || updateCheckStarted.exchange(true))
        return;
    xscal::log(host, "[install] update check for %zu mods", modIds.size());
    updateClient->send(buildUpdateCheckRequestBody(modIds));
}

void takeUpdateCheck()
{
    NexusResult result;
    if (!updateClient->takeResult(result))
        return;
    UpdateCheckResult check = readUpdateCheckResponse(result.httpStatus, result.body, result.networkError);
    if (!check.error.empty()) {
        xscal::log(host, "[install] update check failed: %s", check.error.c_str());
        updateCheckRetryAfterMs = GetTickCount64() + kCategoriesRetryMs;
        updateCheckStarted = false;
        return;
    }
    const InstallRecord record = installWorker->recordSnapshot();
    int updates = 0;
    for (const InstalledMod& mod : record.installed) {
        const auto files = check.filesByMod.find(mod.modId);
        if (files != check.filesByMod.end() && isUpdateAvailable(mod, files->second))
            ++updates;
    }
    xscal::log(host, "[install] update check: %d of %zu installed mods have a newer file", updates,
        record.installed.size());
    {
        const std::lock_guard lock{knownFilesMutex};
        for (auto& [modId, files] : check.filesByMod) {
            // A file list from the install overlay has more fields; it is kept.
            if (knownFiles.find(modId) == knownFiles.end())
                knownFiles[modId] = std::move(files);
        }
    }
    installStateStale = true;
}

// The installed mods that have a newer file in their chain, by the known file lists.
std::set<std::int64_t> findUpdates(const InstallRecord& record)
{
    std::set<std::int64_t> updates;
    const std::lock_guard lock{knownFilesMutex};
    for (const InstalledMod& mod : record.installed) {
        const auto files = knownFiles.find(mod.modId);
        if (files != knownFiles.end() && isUpdateAvailable(mod, files->second))
            updates.insert(mod.modId);
    }
    return updates;
}

// The first request of a window refreshes the endorsed and tracked mods and starts the update check.
void noteWindowRequest()
{
    if (!windowOpen.exchange(true)) {
        accountWorker->queueViewerRefreshIfStale();
        startUpdateCheck();
    }
}

// ActionScript: content.requestInstalledPage(offset:int). The page of the installed mods (and of
// the mods waiting for removal) arrives through setPage() like a Nexus Mods page.
void requestInstalledPageCall(xscal::Movie&, xscal::Call& call)
{
    ModQuery query = makeFirstPageQuery();
    query.offset = std::max(0, call.arg(0).as<std::int32_t>(0));
    const std::vector<std::int64_t> modIds = listRecordedModIds(installWorker->recordSnapshot());
    xscal::log(host, "[install] requestInstalledPage offset %d, %zu mods recorded", query.offset, modIds.size());
    noteWindowRequest();
    windowRequestIsNewest = true;
    loadingPending = true;
    if (modIds.empty()) {
        pageClient->cancelRequests();
        const std::lock_guard lock{cachedPageMutex};
        cachedPage = LoadedPage{query, ModPage{}, -1};
        return;
    }
    {
        const std::lock_guard lock{cachedPageMutex};
        cachedPage.reset();
    }
    query.installedOnly = true;
    pageClient->send(buildInstalledModsRequestBody(modIds, query), query);
}

// ActionScript: content.requestModFiles(modId:int). The answer arrives through setModFiles().
void requestModFilesCall(xscal::Movie&, xscal::Call& call)
{
    const std::int32_t modId = call.arg(0).as<std::int32_t>(0);
    if (modId <= 0) {
        xscal::log(host, "[install] requestModFiles: invalid mod ID %d", modId);
        return;
    }
    windowOpen = true;
    pendingFilesModId = modId;
    filesClient->send(buildModFilesRequestBody(modId));
}

// ActionScript: content.installFile(modId:int, fileId:int). Progress arrives through
// setInstallProgress(). Only a logged-in Premium account may download.
void installFileCall(xscal::Movie&, xscal::Call& call)
{
    const std::int32_t modId = call.arg(0).as<std::int32_t>(0);
    const std::int32_t fileId = call.arg(1).as<std::int32_t>(0);
    if (modId <= 0 || fileId <= 0) {
        xscal::log(host, "[install] installFile: invalid mod %d or file %d", modId, fileId);
        installWorker->rejectInstall(modId, fileId, uiText("msg_invalid_ids", "Invalid mod or file ID"));
        return;
    }
    AccountInfo account;
    {
        const std::lock_guard lock{knownAccountMutex};
        account = knownAccount;
    }
    if (!account.loggedIn) {
        installWorker->rejectInstall(modId, fileId,
            uiText("msg_login_to_install", "Log in with your Nexus API key (ModBrowser.json) to install mods."));
        return;
    }
    if (!account.premium) {
        installWorker->rejectInstall(
            modId, fileId, uiText("msg_install_needs_premium", "Installing mods in game needs Nexus Premium."));
        return;
    }

    InstallJob job;
    job.modId = modId;
    job.fileId = fileId;
    {
        const std::lock_guard lock{knownFilesMutex};
        if (const auto files = knownFiles.find(modId); files != knownFiles.end()) {
            for (const ModFile& file : files->second) {
                if (file.fileId != fileId)
                    continue;
                job.version = file.version;
                job.sizeBytes = file.sizeBytes;
                job.groupId = file.groupId;
                job.fileNameHint = fileNameFromUri(file.uri);
            }
        }
    }
    installWorker->queueInstall(std::move(job));
}

// ActionScript: content.uninstallMod(modId:int). The answer arrives through setInstallState() and,
// for an error, setActionResult() with action "uninstall".
void uninstallModCall(xscal::Movie&, xscal::Call& call)
{
    const std::int32_t modId = call.arg(0).as<std::int32_t>(0);
    if (modId <= 0) {
        xscal::log(host, "[install] uninstallMod: invalid mod ID %d", modId);
        return;
    }
    installWorker->queueUninstall(modId);
}

// ActionScript: content.cancelInstall()
void cancelInstallCall(xscal::Movie&, xscal::Call&)
{
    installWorker->cancelInstall();
}

// ActionScript: content.requestPage(sort:String, category:String, offset:int)
void requestPageCall(xscal::Movie&, xscal::Call& call)
{
    const xscal::Value sortArgument = call.arg(0);
    const xscal::Value categoryArgument = call.arg(1);
    ModQuery query = makeFirstPageQuery();
    const std::string_view sortText = sortArgument.as<std::string_view>();
    if (!parseSortKey(sortText, query.sort))
        xscal::log(host, "[link] requestPage: unknown sort '%.*s'; using %.*s",
            static_cast<int>(sortText.size()), sortText.data(),
            static_cast<int>(sortKey(query.sort).size()), sortKey(query.sort).data());
    query.category = std::string{categoryArgument.as<std::string_view>()};
    query.offset = std::max(0, call.arg(2).as<std::int32_t>(0));

    xscal::log(host, "[link] requestPage sort %s, category '%s', offset %d, count %d",
        std::string{sortKey(query.sort)}.c_str(), query.category.c_str(), query.offset, query.count);
    noteWindowRequest();
    windowRequestIsNewest = true;
    loadingPending = true;
    requestPage(query);
    requestCategories();
}

// ActionScript: content.closeBrowser()
void closeBrowserCall(xscal::Movie&, xscal::Call&)
{
    xscal::log(host, "[link] closeBrowser");
    windowOpen = false;
    windowRequestIsNewest = false;
    pendingDetailsModId = 0;
    detailsClient->cancelRequests();
    pendingFilesModId = 0;
    filesClient->cancelRequests();
    if (detailImageLoader != nullptr)
        detailImageLoader->cancel();
    // A closed window does not keep downloading thumbnails or get the old page's ones on the next open.
    if (thumbnailLoader != nullptr)
        thumbnailLoader->cancel();
}

// ActionScript: content.requestDetails(modId:int). Starts the request for one mod and drops
// the details work of the mod before. The result arrives later through setDetails() and
// setDetailImage().
void requestDetailsCall(xscal::Movie&, xscal::Call& call)
{
    const std::int32_t modId = call.arg(0).as<std::int32_t>(0);
    if (modId <= 0) {
        xscal::log(host, "[details] requestDetails: invalid mod ID %d", modId);
        return;
    }
    xscal::log(host, "[details] request sent for mod %d", modId);
    windowOpen = true;
    if (detailImageLoader != nullptr)
        detailImageLoader->cancel();
    pendingDetailsModId = modId;
    detailsClient->send(buildDetailsRequestBody(modId));
}

// ActionScript: content.setEndorsement(modId:int, endorse:Boolean, version:String). Queues the
// request; the answer arrives through setActionResult() and setViewerState().
void setEndorsementCall(xscal::Movie&, xscal::Call& call)
{
    const std::int32_t modId = call.arg(0).as<std::int32_t>(0);
    if (modId <= 0) {
        xscal::log(host, "[viewer] setEndorsement: invalid mod ID %d", modId);
        return;
    }
    const bool endorse = call.arg(1).as<bool>(false);
    accountWorker->queueEndorsement(modId, endorse, std::string{call.arg(2).as<std::string_view>()});
}

// ActionScript: content.setTracked(modId:int, track:Boolean). Queues the request; the answer
// arrives through setActionResult() and setViewerState().
void setTrackedCall(xscal::Movie&, xscal::Call& call)
{
    const std::int32_t modId = call.arg(0).as<std::int32_t>(0);
    if (modId <= 0) {
        xscal::log(host, "[viewer] setTracked: invalid mod ID %d", modId);
        return;
    }
    accountWorker->queueTracking(modId, call.arg(1).as<bool>(false));
}

// ActionScript: content.toggleLogin(). Cancels a running browser login, logs out an OAuth login,
// or starts the browser login. The window learns the result through setAccount().
void toggleLoginCall(xscal::Movie&, xscal::Call&)
{
    if (!nexusLogin->isAvailable()) {
        xscal::log(host, "[login] this build has no Nexus Mods client ID; login is not available");
        return;
    }
    if (nexusLogin->isPending()) {
        xscal::log(host, "[login] cancel requested");
        nexusLogin->cancelLogin();
    } else if (credentials->hasLogin()) {
        nexusLogin->logout();
    } else {
        xscal::log(host, "[login] starting the browser login");
        nexusLogin->beginLogin();
    }
}

// ActionScript: content.thumbnailFailed(modId:int, reason:String). The SWF could not show the
// thumbnail of this mod; the reason starts with "encoded:" or "bgra:". An older SWF that sends
// only the modId gives an empty reason. Only queues the pixel decode for the worker thread.
// A reason that starts with "detail:" comes from an image of the details view.
void thumbnailFailedCall(xscal::Movie&, xscal::Call& call)
{
    const std::string_view reason = call.arg(1).as<std::string_view>();
    if (reason.starts_with(kDetailReasonPrefix)) {
        if (detailImageLoader != nullptr)
            detailImageLoader->reportFailure(call.arg(0).as<std::int32_t>(0), reason);
        // The thumbnails of the session switch too, so the SWF is not asked for encoded SWF images again.
        if (thumbnailLoader != nullptr && reason.starts_with(kDetailEncodedReasonPrefix))
            thumbnailLoader->switchToBgra();
        return;
    }
    if (thumbnailLoader != nullptr)
        thumbnailLoader->reportDecodeFailure(
            call.arg(0).as<std::int32_t>(0), call.arg(1).as<std::string_view>());
}

void logPageSummary(const LoadedPage& loaded)
{
    if (!loaded.page.error.empty()) {
        xscal::log(host, "[link] page error: %s", loaded.page.error.c_str());
        return;
    }
    xscal::log(host, "[link] page: totalCount %lld, %zu mods, cached age %lld s",
        static_cast<long long>(loaded.page.totalCount), loaded.page.mods.size(),
        static_cast<long long>(loaded.cachedAgeSeconds));
}

void logFirstMods(const LoadedPage& loaded)
{
    for (std::size_t i = 0; i < loaded.page.mods.size() && i < 3; ++i)
        xscal::log(host, "Mod %lld: %s", static_cast<long long>(loaded.page.mods[i].modId),
            loaded.page.mods[i].name.c_str());
}

class MainMenuPatch final : public xscal::MoviePatch {
public:
    MainMenuPatch() : MoviePatch("seventysixmenu.swf", wantFrames) {}

    void onLoad(xscal::Movie& movie) override
    {
        frame_ = 0;
        menuItemsLogged_ = false;
        padConnectedSent_.reset();
        menuEntrySent_ = false;
        categoriesSent = false;
        windowOpen = false;
        padSeeded_ = false;
        sentAccountVersion_ = 0;
        sentViewerVersion_ = 0;
        sentLoginViewVersion_ = 0;
        sentInstallVersion_ = 0;
        pendingFilesModId = 0;
        if (swfLink != nullptr)
            swfLink->reset(movie);
        if (thumbnailLoader != nullptr)
            thumbnailLoader->startSession();
        startDetailsSession();

        xscal::log(host, "[menu] seventysixmenu.swf loaded");
        logCodeObject(host, movie);
        if (logMainListItems(host, movie, "movie load") > 0)
            menuItemsLogged_ = true;
        else
            xscal::log(host, "[menu-items] movie load: MenuListData is missing or empty");
        if (swfLink != nullptr)
            swfLink->advance(movie);
    }

    void onUnload(xscal::Movie& movie) override
    {
        xscal::log(host, "[menu] seventysixmenu.swf unloaded at frame %u", frame_.load());
        if (swfLink != nullptr)
            swfLink->reset(movie);
        if (thumbnailLoader != nullptr)
            thumbnailLoader->startSession();
        startDetailsSession();
        windowOpen = false;
        categoriesSent = false;
        sentAccountVersion_ = 0;
        sentViewerVersion_ = 0;
        sentLoginViewVersion_ = 0;
        sentInstallVersion_ = 0;
        pendingFilesModId = 0;
    }

    void onFrame(xscal::Movie& movie) override
    {
        const std::uint32_t frame = frame_++;

        const bool down = (GetAsyncKeyState(VK_F7) & 0x8000) != 0 && isGameWindowForeground();
        const bool wasDown = wasDown_.exchange(down);
        // While the window is open a debug request would replace the window's own page request.
        if (down && !wasDown && !windowOpen) {
            xscal::log(host, "F7: requesting the first page");
            windowRequestIsNewest = false;
            debugPageRequested = true;
            requestPage(makeFirstPageQuery());
        }

        if (!menuItemsLogged_ && frame % kMenuItemsPollFrames == 0 &&
            logMainListItems(host, movie, "first non-empty") > 0) {
            menuItemsLogged_ = true;
            logCodeObject(host, movie);
        }

        if (swfLink != nullptr)
            swfLink->advance(movie);
        takeCategories();
        takeUpdateCheck();
        deliverPage(movie);
        deliverDetails(movie);
        logThumbnailLines();
        logDetailLines();
        updateLoginState();
        logAccountLines();
        logInstallLines();
        if (swfLink == nullptr || !swfLink->isLoaded())
            return;
        if (!menuEntrySent_) {
            menuEntrySent_ = true;
            const xscal::Value content = swfLink->content(movie);
            if (!windowTextsJson.empty() && !content.call("setTexts", windowTextsJson.c_str()).valid())
                xscal::log(host, "[menu] content.setTexts failed");
            if (!content.call("setMenuEntryText", menuEntryText.c_str()).valid())
                xscal::log(host, "[menu] content.setMenuEntryText failed");
        }
        sendAccountState(movie);
        deliverModFiles(movie);
        sendInstallState(movie);
        logEscape(movie, frame);
        sendThumbnails(movie, frame);
        sendDetailImage(movie);

        if (!categoriesSent)
            sendCategories(movie);
        forwardGamepad(movie);
        if (frame % kDiagnosticsFrames == 0)
            swfLink->logContentDiagnostics(movie);
    }

private:
    void deliverPage(xscal::Movie& movie)
    {
        const bool linked = swfLink != nullptr && swfLink->isLoaded();
        if (linked && loadingPending.exchange(false)) {
            const xscal::Value content = swfLink->content(movie);
            if (!content.call("setLoading", true).valid())
                xscal::log(host, "[link] content.setLoading(true) failed");
        }

        LoadedPage loaded;
        if (!takeLoadedPage(loaded))
            return;
        logPageSummary(loaded);
        if (debugPageRequested.exchange(false))
            logFirstMods(loaded);
        if (!linked || !windowOpen || !windowRequestIsNewest)
            return;

        const xscal::Value content = swfLink->content(movie);
        const std::string json = writePageJson(loaded.query, loaded.page, loaded.cachedAgeSeconds);
        const bool loadingCleared = content.call("setLoading", false).valid();
        const bool pageSet = content.call("setPage", json.c_str()).valid();
        if (!loadingCleared || !pageSet)
            xscal::log(host, "[link] content call failed: setLoading %s, setPage %s",
                loadingCleared ? "ok" : "failed", pageSet ? "ok" : "failed");
        if (pageSet && thumbnailLoader != nullptr) {
            std::vector<ThumbnailRequest> requests;
            requests.reserve(loaded.page.mods.size());
            for (const ModSummary& mod : loaded.page.mods)
                requests.push_back(ThumbnailRequest{mod.modId, mod.thumbnailUrl});
            thumbnailLoader->showPage(requests);
        }
    }

    static void startDetailsSession()
    {
        pendingDetailsModId = 0;
        detailsClient->cancelRequests();
        if (detailImageLoader != nullptr)
            detailImageLoader->startSession();
    }

    // Takes the finished details request and calls content.setDetails(json). The blocks are
    // made here; the description is at most a few thousand characters. The images are queued
    // after setDetails() succeeded, so the SWF knows imageCount before the first image arrives.
    void deliverDetails(xscal::Movie& movie)
    {
        NexusResult result;
        if (!detailsClient->takeResult(result))
            return;
        const std::int64_t modId = pendingDetailsModId.exchange(0);
        if (modId == 0 || !windowOpen || swfLink == nullptr || !swfLink->isLoaded())
            return;

        const ModDetails details =
            readDetailsResponse(modId, result.httpStatus, result.body, result.networkError);
        std::vector<DescriptionBlock> blocks;
        std::vector<std::string> imageUrls;
        if (details.error.empty()) {
            blocks = convertDescription(details.description);
            if (detailImageLoader != nullptr)
                imageUrls = collectDetailImageUrls(details);
            xscal::log(host, "[details] mod %lld: HTTP status %d, %zu blocks, %zu tags, imageCount %zu, "
                             "description length %zu",
                static_cast<long long>(modId), result.httpStatus, blocks.size(), details.tags.size(),
                imageUrls.size(), details.description.size());
        } else {
            const std::string kind = !result.networkError.empty() ? "network"
                : result.httpStatus != 200 ? "http " + std::to_string(result.httpStatus)
                                           : "response";
            if (loggedDetailsFailures.insert(kind).second)
                xscal::log(host, "[details] mod %lld failed (HTTP status %d): %s",
                    static_cast<long long>(modId), result.httpStatus, details.error.c_str());
        }

        const std::string json = writeDetailsJson(details, blocks, static_cast<int>(imageUrls.size()));
        const xscal::Value content = swfLink->content(movie);
        if (!content.call("setDetails", json.c_str()).valid()) {
            xscal::log(host, "[details] content.setDetails failed for mod %lld", static_cast<long long>(modId));
            return;
        }
        if (!imageUrls.empty())
            detailImageLoader->show(modId, imageUrls,
                thumbnailLoader != nullptr && thumbnailLoader->isBgraOnly());
    }

    // content.setDetailImage(modId:int, index:int, mode:String, data:String). One call per frame,
    // because a payload is 1 to 2 MB.
    void sendDetailImage(xscal::Movie& movie)
    {
        if (detailImageLoader == nullptr || !windowOpen)
            return;
        ReadyDetailImage image;
        if (!detailImageLoader->takeReady(image))
            return;
        const xscal::Value content = swfLink->content(movie);
        const bool sent = content.call("setDetailImage", static_cast<std::int32_t>(image.modId),
            static_cast<std::int32_t>(image.index), image.bgra ? "bgra" : "encoded",
            image.payload.c_str()).valid();
        if (sent)
            detailImageLoader->noteSent(image.bgra);
        else
            detailImageLoader->noteSendFailure(image.modId, image.index);
    }

    // Takes the finished file list and calls content.setModFiles(json). canDownload is true for a
    // logged-in Premium account.
    void deliverModFiles(xscal::Movie& movie)
    {
        NexusResult result;
        if (!filesClient->takeResult(result))
            return;
        const std::int64_t modId = pendingFilesModId.exchange(0);
        if (modId == 0)
            return;
        ModFileList list = readModFilesResponse(result.httpStatus, result.body, result.networkError);
        const std::vector<ModFile> offered = selectInstallableFiles(list.files);
        if (list.error.empty()) {
            xscal::log(host, "[install] mod %lld: %zu files, %zu offered", static_cast<long long>(modId),
                list.files.size(), offered.size());
            {
                const std::lock_guard lock{knownFilesMutex};
                knownFiles[modId] = std::move(list.files);
            }
            installStateStale = true;
        } else {
            xscal::log(host, "[install] mod %lld: file list failed: %s", static_cast<long long>(modId),
                list.error.c_str());
        }
        bool canDownload = false;
        {
            const std::lock_guard lock{knownAccountMutex};
            canDownload = knownAccount.loggedIn && knownAccount.premium;
        }
        const std::string json = writeModFilesJson(modId, canDownload, offered, list.error);
        if (!swfLink->content(movie).call("setModFiles", json.c_str()).valid())
            xscal::log(host, "[install] content.setModFiles failed for mod %lld", static_cast<long long>(modId));
    }

    // Calls content.setInstallState(json) when the record or the update flags changed since the
    // last call for this movie, content.setInstallProgress(json) for each install event, and
    // content.setActionResult(json) for each finished uninstall.
    void sendInstallState(xscal::Movie& movie)
    {
        const xscal::Value content = swfLink->content(movie);
        for (InstallProgress& progress : installWorker->takeProgress())
            unsentProgress_.push_back(std::move(progress));
        // An event that could not be sent stays for the next frame, so a final "done" or "error" is not lost.
        while (!unsentProgress_.empty()) {
            const std::string json = writeInstallProgressJson(unsentProgress_.front());
            if (!content.call("setInstallProgress", json.c_str()).valid()) {
                if (!progressFailureLogged_)
                    xscal::log(host, "[install] content.setInstallProgress failed for mod %lld",
                        static_cast<long long>(unsentProgress_.front().modId));
                progressFailureLogged_ = true;
                break;
            }
            progressFailureLogged_ = false;
            unsentProgress_.pop_front();
        }
        std::optional<InstallRecord> record = installWorker->takeRecordIfChanged(sentInstallVersion_);
        if (!record && installStateStale.exchange(false))
            record = installWorker->recordSnapshot();
        if (record) {
            const std::string json = writeInstallStateJson(*record, findUpdates(*record));
            if (!content.call("setInstallState", json.c_str()).valid())
                xscal::log(host, "[install] content.setInstallState failed");
        }
        for (const UninstallResult& result : installWorker->takeUninstallResults()) {
            std::string json = "{\"modId\":" + std::to_string(result.modId) + ",\"action\":\"uninstall\",\"ok\":" +
                (result.error.empty() ? "true" : "false") + ",\"error\":";
            appendJsonString(json, result.error);
            json += '}';
            if (!content.call("setActionResult", json.c_str()).valid())
                xscal::log(host, "[install] content.setActionResult failed for mod %lld",
                    static_cast<long long>(result.modId));
        }
    }

    // Logs the Esc key as Windows sees it while the window is open, and the window's own Esc trace
    // (content.takeTrace()), so the log shows which of the game's Back paths an Esc press took.
    void logEscape(xscal::Movie& movie, std::uint32_t frame)
    {
        const bool down = (GetAsyncKeyState(VK_ESCAPE) & 0x8000) != 0 && isGameWindowForeground();
        if (down != escapeDown_) {
            escapeDown_ = down;
            if (windowOpen)
                xscal::log(host, "[esc] key %s at plugin frame %u", down ? "down" : "up", frame);
        }
        // The trace only grows while the window is open; a few seconds after closing cover its last lines.
        if (windowOpen)
            traceFramesLeft_ = kTraceFramesAfterClose;
        else if (traceFramesLeft_ == 0)
            return;
        else
            --traceFramesLeft_;
        const xscal::Value trace = swfLink->content(movie).call("takeTrace");
        const std::string_view text = trace.as<std::string_view>();
        if (!text.empty())
            xscal::log(host, "[esc] %.*s", static_cast<int>(text.size()), text.data());
    }

    void logInstallLines()
    {
        for (const std::string& line : installWorker->takeLogLines())
            xscal::log(host, "%s", line.c_str());
    }

    void logAccountLines()
    {
        for (const std::string& line : accountWorker->takeLogLines())
            xscal::log(host, "%s", line.c_str());
        for (const std::string& line : credentials->takeLogLines())
            xscal::log(host, "%s", line.c_str());
        for (const std::string& line : nexusLogin->takeLogLines())
            xscal::log(host, "%s", line.c_str());
    }

    // Reads the login state, and resets the account worker when the credential changed (login,
    // logout, rejected refresh), so it validates the new login or reports the logout.
    void updateLoginState()
    {
        if (const auto state = nexusLogin->takeStateIfChanged(loginStateVersion)) {
            loginState = *state;
            ++loginViewVersion;
        }
        const std::uint64_t change = credentials->changeCount();
        if (change != seenCredentialChange) {
            seenCredentialChange = change;
            accountWorker->resetAccount();
            ++loginViewVersion;
        }
    }

    // Calls content.setAccount(json) and content.setViewerState(json) when the worker has a
    // newer value than the one sent to this movie, and content.setActionResult(json) for each
    // finished action. The versions restart at 0 for every movie load, so a new window gets
    // the current account and viewer state again. An action result comes before the viewer
    // state that it changed.
    void sendAccountState(xscal::Movie& movie)
    {
        const xscal::Value content = swfLink->content(movie);
        const auto account = accountWorker->takeAccountIfChanged(sentAccountVersion_);
        if (account) {
            const std::lock_guard lock{knownAccountMutex};
            knownAccount = account->account;
        }
        // The login part changes on its own (browser login started, failed, logged out), so the
        // last account is sent again with it. Nothing is sent before the worker knows the account.
        const bool loginViewChanged = sentLoginViewVersion_ != loginViewVersion;
        if (sentAccountVersion_ != 0 && (account || loginViewChanged)) {
            sentLoginViewVersion_ = loginViewVersion;
            AccountInfo shown;
            {
                const std::lock_guard lock{knownAccountMutex};
                shown = knownAccount;
            }
            LoginView login;
            login.available = nexusLogin->isAvailable();
            login.pending = loginState.pending;
            login.canLogOut = credentials->hasLogin();
            login.error = loginState.error;
            const std::string json = writeAccountJson(shown, login);
            if (!content.call("setAccount", json.c_str()).valid())
                xscal::log(host, "[account] content.setAccount failed");
        }
        for (const ActionResult& result : accountWorker->takeActionResults()) {
            const std::string json =
                writeActionResultJson(result.modId, result.action, result.ok, result.error);
            if (!content.call("setActionResult", json.c_str()).valid())
                xscal::log(host, "[viewer] content.setActionResult failed for mod %lld",
                    static_cast<long long>(result.modId));
        }
        if (const auto viewer = accountWorker->takeViewerStateIfChanged(sentViewerVersion_)) {
            const std::string json = writeViewerStateJson(viewer->state);
            if (!content.call("setViewerState", json.c_str()).valid())
                xscal::log(host, "[viewer] content.setViewerState failed");
        }
    }

    void logDetailLines()
    {
        if (detailImageLoader == nullptr)
            return;
        for (const std::string& line : detailImageLoader->takeLogLines())
            xscal::log(host, "[details] %s", line.c_str());
    }

    // Writes the worker's log lines. The worker does not call the host log itself.
    void logThumbnailLines()
    {
        if (thumbnailLoader == nullptr)
            return;
        for (const std::string& line : thumbnailLoader->takeLogLines())
            xscal::log(host, "[thumb] %s", line.c_str());
    }

    // content.setThumbnail(modId:int, mode:String, data:String). At most
    // kThumbnailsPerFrame calls per frame, while the window is open.
    void sendThumbnails(xscal::Movie& movie, std::uint32_t frame)
    {
        if (thumbnailLoader == nullptr || !windowOpen)
            return;
        std::vector<ReadyThumbnail> ready;
        thumbnailLoader->takeReady(kThumbnailsPerFrame, ready);
        if (!ready.empty()) {
            const xscal::Value content = swfLink->content(movie);
            for (const ReadyThumbnail& thumbnail : ready) {
                const bool sent = content.call("setThumbnail", static_cast<std::int32_t>(thumbnail.modId),
                    thumbnail.bgra ? "bgra" : "encoded", thumbnail.payload.c_str()).valid();
                if (sent)
                    thumbnailLoader->noteSent(thumbnail.bgra);
                else
                    thumbnailLoader->noteSendFailure(thumbnail.modId);
            }
        }
        if (frame % kDiagnosticsFrames == 0) {
            if (const std::optional<std::string> summary = thumbnailLoader->takeChangedSummary())
                xscal::log(host, "[thumb] %s", summary->c_str());
        }
        logThumbnailLines();
    }

    void sendCategories(xscal::Movie& movie)
    {
        requestCategories();
        std::string json;
        {
            const std::lock_guard lock{categoriesMutex};
            json = categoriesJson;
        }
        if (json.empty())
            return;
        const xscal::Value content = swfLink->content(movie);
        if (content.call("setCategories", json.c_str()).valid())
            categoriesSent = true;
        else if (!categoriesFailureLogged_)
            xscal::log(host, "[link] content.setCategories failed");
        categoriesFailureLogged_ = !categoriesSent;
    }

    // The game does not pass LB, RB, LT, RT, X and Y to the loaded SWF, so the
    // plugin reads the first connected pad and sends the presses while the window
    // is open. content.setPadConnected(bool) follows the pad's connection, so the
    // hints show controller glyphs while a pad is connected.
    void forwardGamepad(xscal::Movie& movie)
    {
        if (!windowOpen) {
            padSeeded_ = false;
            return;
        }
        PadButtons current;
        const bool read = padReader->read(current);
        const bool connected = padReader->isConnected();
        if (const std::uint32_t slots = padReader->connectedSlots(); slots != loggedPadSlots_) {
            loggedPadSlots_ = slots;
            std::string list;
            for (std::uint32_t index = 0; index < XUSER_MAX_COUNT; ++index) {
                if ((slots & (1u << index)) != 0)
                    list += (list.empty() ? "" : ", ") + std::to_string(index);
            }
            xscal::log(host, "[pad] XInput slots with a pad: %s", list.empty() ? "none" : list.c_str());
        }
        if (padConnectedSent_ != connected) {
            padConnectedSent_ = connected;
            if (swfLink->content(movie).call("setPadConnected", connected).valid())
                xscal::log(host, "[pad] %s", connected ? "pad connected" : "no pad connected");
            else
                xscal::log(host, "[pad] content.setPadConnected failed");
        }
        if (!read) {
            // Buttons held when a pad connects again are not presses either.
            padSeeded_ = false;
            return;
        }
        // Buttons held when the window opens are not presses.
        if (!padSeeded_) {
            previousPad_ = current;
            padSeeded_ = true;
            return;
        }
        const PadButtons pressed = pressedSince(previousPad_, current);
        previousPad_ = current;
        if (!isGameWindowForeground())
            return;

        const xscal::Value content = swfLink->content(movie);
        const auto send = [&](bool isPressed, const char* name) {
            if (isPressed && !content.call("onGamepadButton", name).valid())
                xscal::log(host, "[pad] content.onGamepadButton('%s') failed", name);
        };
        send(pressed.leftShoulder, kLeftShoulderName);
        send(pressed.rightShoulder, kRightShoulderName);
        send(pressed.leftTrigger, kLeftTriggerName);
        send(pressed.rightTrigger, kRightTriggerName);
        send(pressed.x, kXButtonName);
        send(pressed.y, kYButtonName);
    }

    std::atomic<bool> wasDown_{};
    std::atomic<std::uint32_t> frame_{};
    bool menuItemsLogged_{};
    bool padSeeded_{};
    bool escapeDown_{};
    std::uint32_t traceFramesLeft_{};
    bool categoriesFailureLogged_{};
    // Install events taken from the worker that the movie did not accept yet.
    std::deque<InstallProgress> unsentProgress_;
    bool progressFailureLogged_{};
    // The slot mask last written to the log.
    std::uint32_t loggedPadSlots_{};
    // Set when content.setTexts() and content.setMenuEntryText() were called for this movie.
    bool menuEntrySent_{};
    // The pad state last given to content.setPadConnected() for this movie.
    std::optional<bool> padConnectedSent_;
    PadButtons previousPad_;
    // Versions of the account and viewer state last sent to the current movie; used on the movie thread only.
    std::uint64_t sentAccountVersion_{};
    std::uint64_t sentViewerVersion_{};
    // loginViewVersion when the account was last sent to the current movie.
    std::uint64_t sentLoginViewVersion_{};
    // Version of the install record last sent to the current movie.
    std::uint64_t sentInstallVersion_{};
};

// Logs the game's calls into the movie. A separate patch, so a host that
// refuses the invoke filter does not take the frame handler down with it.
class InvokeWatch final : public xscal::MoviePatch {
public:
    InvokeWatch() : MoviePatch("seventysixmenu.swf", wantInvokes) {}

    void onLoad(xscal::Movie&) override
    {
        if (invokeLog != nullptr)
            invokeLog->startMovieLoad();
    }

    bool onGameInvoke(xscal::Movie&, std::string_view path, xscal::Args& args) override
    {
        if (invokeLog != nullptr)
            invokeLog->log(path, args);
        return true;
    }
};

MainMenuPatch mainMenuPatch;
InvokeWatch invokeWatch;

std::int32_t __cdecl load(const XScalHost* loadingHost) noexcept
{
    if (!xscal::isHostUsable(loadingHost))
        return 0;
    host = loadingHost;
    // The settings and language files are parsed with the host's JSON interface, so this comes first.
    if (!xscal::json::bind(host)) {
        xscal::log(host, "needs xScal 0.5.37 or newer (no JSON interface); doing nothing");
        return 1;
    }

    const std::wstring pluginDirectory = findPluginDirectory();
    if (pluginDirectory.empty()) {
        xscal::log(host, "Could not find the plugin directory; doing nothing");
        return 1;
    }
    loadSettings(pluginDirectory);
    loadTexts(pluginDirectory);
    if (!settings.enabled) {
        xscal::log(host, "ModBrowser.json has enabled set to false; doing nothing");
        return 1;
    }

    const xscal::MovieApi* api = xscal::queryMovieApi(host);
    if (api == nullptr) {
        xscal::log(host, "This xScal has no movie API version 2; doing nothing");
        return 1;
    }
    pageClient = new NexusClient(kPluginVersion);
    categoryClient = new NexusClient(kPluginVersion);
    detailsClient = new NexusClient(kPluginVersion);
    cache = new ModCache(pluginDirectory + L"ModBrowserCache");
    if (settings.thumbnails) {
        thumbnailLoader = new ThumbnailLoader(
            pluginDirectory + L"ModBrowserCache\\thumbs", kPluginVersion);
        detailImageLoader = new DetailImageLoader(
            pluginDirectory + L"ModBrowserCache\\details", kPluginVersion);
    }
    invokeLog = new InvokeLog(host);
    const XInputGetStateFn getPadState = findXInputGetState();
    if (getPadState == nullptr)
        xscal::log(host, "[pad] XInputGetState not found; the window ignores the pad buttons it reads itself");
    padReader = new PadReader(getPadState);

    // Like the clients, never deleted. A refresh runs on whichever worker thread asks for the
    // header, so the token connection is shared and guarded by the credentials' own lock.
    RestConnection* tokenConnection = new RestConnection(kOAuthHost, {}, kPluginVersion);
    credentials = new NexusCredentials(settings.apiKey, pluginDirectory + L"ModBrowserLogin.dat", kOAuthClientId,
        [tokenConnection](const RestRequest& request) { return tokenConnection->send(request); },
        [] { return unixTimeNow(); });
    credentials->loadSavedLogin();
    seenCredentialChange = credentials->changeCount();
    for (const std::string& line : credentials->takeLogLines())
        xscal::log(host, "%s", line.c_str());

    // The login thread owns the listener and its own token connection.
    CallbackListener* callbackListener = new CallbackListener;
    RestConnection* loginConnection = new RestConnection(kOAuthHost, {}, kPluginVersion);
    LoginEnvironment environment;
    environment.openListener = [callbackListener] { return callbackListener->open(kOAuthCallbackPort); };
    environment.waitForCallback = [callbackListener](const std::atomic<bool>& cancel, std::string& error) {
        return callbackListener->waitForCallback(kLoginTimeoutMs, cancel, error);
    };
    environment.closeListener = [callbackListener] { callbackListener->close(); };
    environment.openBrowser = [](const std::string& url) {
        const std::wstring wideUrl{url.begin(), url.end()};
        const auto result = reinterpret_cast<INT_PTR>(
            ShellExecuteW(nullptr, L"open", wideUrl.c_str(), nullptr, nullptr, SW_SHOWNORMAL));
        // ShellExecute reports success with a value above 32.
        return result > 32;
    };
    environment.sendTokenRequest = [loginConnection](const RestRequest& request) {
        return loginConnection->send(request);
    };
    environment.randomBytes = [](std::size_t count) { return randomBytes(count); };
    environment.clock = [] { return unixTimeNow(); };
    nexusLogin = new NexusLogin(*credentials, kOAuthClientId, std::move(environment));
    if (!nexusLogin->isAvailable())
        xscal::log(host, "[login] this build has no Nexus Mods client ID; the browser login is off");

    RestConnection* restConnection =
        new RestConnection(kApiHost, [] { return credentials->authorizationHeader(); }, kPluginVersion);
    accountWorker = new AccountWorker(
        [] { return credentials->hasCredential(); },
        [restConnection](const RestRequest& request) { return restConnection->send(request); },
        [] { return static_cast<std::uint64_t>(GetTickCount64()); });
    accountWorker->start();
    if (!credentials->hasCredential())
        xscal::log(host, "[account] no Nexus login and no apiKey in ModBrowser.json; not logged in");
    else
        accountWorker->queueValidation();

    // The pending removals and replaces run here, before the game opens the archives in Data.
    std::string pathError;
    InstallPaths installPaths = findInstallPaths(pathError);
    if (!pathError.empty())
        xscal::log(host, "[install] %s", pathError.c_str());
    RestConnection* installConnection =
        new RestConnection(kApiHost, [] { return credentials->authorizationHeader(); }, kPluginVersion);
    installWorker = new InstallWorker(
        std::move(installPaths),
        [installConnection](const RestRequest& request) { return installConnection->send(request); },
        [](std::string_view url, const std::wstring& partPath, std::int64_t expectedSize,
            const std::atomic<bool>& cancel, const DownloadProgress& progress) {
            return downloadFile(url, partPath, expectedSize, cancel, progress, kPluginVersion);
        },
        [] { return static_cast<std::uint64_t>(GetTickCount64()); },
        [] { return unixTimeNow(); });
    installWorker->loadRecordAndApplyPending();
    for (const std::string& line : installWorker->takeLogLines())
        xscal::log(host, "%s", line.c_str());
    installWorker->start();
    filesClient = new NexusClient(kPluginVersion);
    updateClient = new NexusClient(kPluginVersion);

    SwfLink::Functions functions;
    functions.requestPage = xscal::defineFunction(api, &requestPageCall);
    functions.closeBrowser = xscal::defineFunction(api, &closeBrowserCall);
    functions.thumbnailFailed = xscal::defineFunction(api, &thumbnailFailedCall);
    functions.requestDetails = xscal::defineFunction(api, &requestDetailsCall);
    functions.setEndorsement = xscal::defineFunction(api, &setEndorsementCall);
    functions.setTracked = xscal::defineFunction(api, &setTrackedCall);
    functions.requestModFiles = xscal::defineFunction(api, &requestModFilesCall);
    functions.installFile = xscal::defineFunction(api, &installFileCall);
    functions.uninstallMod = xscal::defineFunction(api, &uninstallModCall);
    functions.cancelInstall = xscal::defineFunction(api, &cancelInstallCall);
    functions.requestInstalledPage = xscal::defineFunction(api, &requestInstalledPageCall);
    functions.toggleLogin = xscal::defineFunction(api, &toggleLoginCall);
    if (functions.requestPage == xscal::invalidFunctionId ||
        functions.closeBrowser == xscal::invalidFunctionId ||
        functions.thumbnailFailed == xscal::invalidFunctionId ||
        functions.requestDetails == xscal::invalidFunctionId ||
        functions.setEndorsement == xscal::invalidFunctionId ||
        functions.setTracked == xscal::invalidFunctionId ||
        functions.requestModFiles == xscal::invalidFunctionId ||
        functions.installFile == xscal::invalidFunctionId ||
        functions.uninstallMod == xscal::invalidFunctionId ||
        functions.cancelInstall == xscal::invalidFunctionId ||
        functions.requestInstalledPage == xscal::invalidFunctionId ||
        functions.toggleLogin == xscal::invalidFunctionId)
        xscal::log(host, "The host refused a native function; the window gets none of them");
    swfLink = new SwfLink(host, settings.swfPath, functions);

    if (!mainMenuPatch.install(api))
        xscal::log(host, "Could not install the seventysixmenu.swf patch");
    if (!invokeWatch.install(api))
        xscal::log(host, "Could not install the seventysixmenu.swf invoke filter");
    xscal::log(host, "Loaded %s, swfPath '%s'", kPluginVersion, settings.swfPath.c_str());
    return 1;
}

}

extern "C" XSCAL_PLUGIN_EXPORT std::int32_t __cdecl XScalPlugin_Query(
    std::uint32_t hostAbiVersion, std::uint32_t descriptorSize, XScalPlugin* descriptor)
{
    return xscal::describePlugin(hostAbiVersion, descriptorSize, descriptor,
        {
            .id = "fallout76_mod_browser",
            .name = "ModBrowser",
            .load = &load,
            .scaleformCallbacks = {},
        });
}
