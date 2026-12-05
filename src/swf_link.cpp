#include "swf_link.hpp"

#include <iterator>
#include <utility>

namespace fallout76::modBrowser {
namespace {

constexpr std::uint32_t kRetryFrames = 30;
constexpr std::uint32_t kTimeoutFrames = 600;
// Loader starts per movie load. A start that fails after Loader.load may leave a Loader behind, so
// the attempts stop here.
constexpr std::uint32_t kMaxStartAttempts = 5;

}

void SwfLink::reset(xscal::Movie& movie)
{
    movie.drop(loaderRef_);
    movie.drop(contentRef_);
    loaderRef_ = {};
    contentRef_ = {};
    loadStarted_ = false;
    loaded_ = false;
    loggedStartFailure_ = false;
    loggedTimeout_ = false;
    framesSinceStart_ = 0;
    framesUntilRetry_ = 0;
    startAttempts_ = 0;
    lastDiagnostics_.clear();
}

xscal::Value SwfLink::content(xscal::Movie& movie) const noexcept
{
    return movie.load(contentRef_);
}

void SwfLink::advance(xscal::Movie& movie)
{
    if (loaded_)
        return;
    if (!loadStarted_) {
        if (framesUntilRetry_ > 0) {
            --framesUntilRetry_;
            return;
        }
        if (startAttempts_ >= kMaxStartAttempts)
            return;
        if (++startAttempts_ == kMaxStartAttempts)
            xscal::log(host_, "[swf] last attempt to start the load of '%s'", swfPath_.c_str());
        if (!startLoad(movie))
            framesUntilRetry_ = kRetryFrames;
        return;
    }
    ++framesSinceStart_;
    // After the timeout the content is looked for only every kRetryFrames frames.
    if (framesSinceStart_ < kTimeoutFrames || framesSinceStart_ % kRetryFrames == 0)
        checkContent(movie);
    if (!loaded_ && framesSinceStart_ >= kTimeoutFrames && !loggedTimeout_) {
        loggedTimeout_ = true;
        logLoadTimeout(movie);
    }
}

// Same as the game's own loads (SeventySixMenuPlay.loadWorldTexture): the path
// is relative to the interface folder and the SWF shares the game's
// ApplicationDomain, so it can use the game's classes such as MenuComponent.
bool SwfLink::startLoad(xscal::Movie& movie)
{
    xscal::Value root = movie.get("root1");
    xscal::Value loader = movie.create("flash.display.Loader");
    xscal::Value request = movie.create("flash.net.URLRequest");
    if (!root.isObject() || !loader.isObject() || !request.isObject()) {
        if (!loggedStartFailure_)
            xscal::log(host_, "[swf] cannot start: root1 %s, Loader %s, URLRequest %s",
                root.isObject() ? "ok" : "missing", loader.isObject() ? "ok" : "missing",
                request.isObject() ? "ok" : "missing");
        loggedStartFailure_ = true;
        return false;
    }
    if (!request.set("url", swfPath_.c_str())) {
        if (!loggedStartFailure_)
            xscal::log(host_, "[swf] cannot set URLRequest.url to '%s'", swfPath_.c_str());
        loggedStartFailure_ = true;
        return false;
    }

    bool loadCalled = false;
    const char* contextUsed = "none";
    xscal::Value context = movie.create("flash.system.LoaderContext");
    xscal::Value domain = movie.get("root1.loaderInfo.applicationDomain");
    if (context.isObject() && domain.isObject() && context.set("applicationDomain", domain)) {
        loadCalled = loader.call("load", request, context).valid();
        contextUsed = "root1.loaderInfo.applicationDomain";
    }
    if (!loadCalled) {
        loadCalled = loader.call("load", request).valid();
        contextUsed = "default";
    }
    if (!loadCalled) {
        if (!loggedStartFailure_)
            xscal::log(host_, "[swf] Loader.load('%s') call failed", swfPath_.c_str());
        loggedStartFailure_ = true;
        return false;
    }
    if (!root.call("addChild", loader).valid()) {
        if (!loggedStartFailure_)
            xscal::log(host_, "[swf] root1.addChild(loader) failed");
        loggedStartFailure_ = true;
        return false;
    }

    loaderRef_ = movie.retain(std::move(loader));
    if (!loaderRef_) {
        xscal::log(host_, "[swf] could not retain the Loader");
        return false;
    }
    loadStarted_ = true;
    framesSinceStart_ = 0;
    xscal::log(host_, "[swf] Loader.load('%s') called, application domain: %s", swfPath_.c_str(),
        contextUsed);
    return true;
}

void SwfLink::checkContent(xscal::Movie& movie)
{
    xscal::Value loader = movie.load(loaderRef_);
    xscal::Value content = loader.get("content");
    if (!content.isObject())
        return;
    xscal::Value setPage = content.get("setPage");
    if (!setPage.valid() || setPage.isUndefined())
        return;

    attachNativeFunctions(movie, content);
    contentRef_ = movie.retain(std::move(content));
    if (!contentRef_) {
        xscal::log(host_, "[swf] could not retain the content object");
        return;
    }
    loaded_ = true;
    xscal::log(host_, "[swf] content available %u frames after Loader.load, setPage present",
        framesSinceStart_);
}

void SwfLink::attachNativeFunctions(xscal::Movie& movie, const xscal::Value& content)
{
    struct Member final {
        const char* name;
        std::uint32_t functionId;
    };
    const Member members[]{
        {"requestPage", functions_.requestPage},
        {"closeBrowser", functions_.closeBrowser},
        {"thumbnailFailed", functions_.thumbnailFailed},
        {"requestDetails", functions_.requestDetails},
        {"setEndorsement", functions_.setEndorsement},
        {"setTracked", functions_.setTracked},
        {"requestModFiles", functions_.requestModFiles},
        {"installFile", functions_.installFile},
        {"uninstallMod", functions_.uninstallMod},
        {"cancelInstall", functions_.cancelInstall},
        {"requestInstalledPage", functions_.requestInstalledPage},
        {"toggleLogin", functions_.toggleLogin},
    };
    int attached = 0;
    for (const Member& member : members) {
        xscal::Value function = movie.function(member.functionId);
        if (function.valid() && content.set(member.name, function))
            ++attached;
        else
            xscal::log(host_, "[swf] could not set content.%s", member.name);
    }
    xscal::log(host_, "[swf] native functions attached: %d of %d", attached,
        static_cast<int>(std::size(members)));
}

void SwfLink::logLoadTimeout(xscal::Movie& movie)
{
    xscal::Value loader = movie.load(loaderRef_);
    xscal::Value info = loader.get("contentLoaderInfo");
    const xscal::Value loaded = info.get("bytesLoaded");
    const xscal::Value total = info.get("bytesTotal");
    xscal::log(host_,
        "[swf] ModBrowser.swf did not load within %u frames (path '%s'), bytesLoaded %.0f, "
        "bytesTotal %.0f, contentLoaderInfo %s",
        kTimeoutFrames, swfPath_.c_str(), loaded.as<double>(-1.0), total.as<double>(-1.0),
        info.isObject() ? "readable" : "not readable");
}

void SwfLink::logContentDiagnostics(xscal::Movie& movie)
{
    if (!loaded_)
        return;
    const xscal::Value content = movie.load(contentRef_);
    const xscal::Value result = content.call("diagnostics");
    std::string_view text;
    if (!result.read(text) || text == lastDiagnostics_)
        return;
    lastDiagnostics_.assign(text);
    // xscal::log cuts a message at 511 bytes, so each line of the text is logged on its own.
    std::string_view rest = lastDiagnostics_;
    while (!rest.empty()) {
        const std::size_t end = rest.find('\n');
        const std::string_view line = rest.substr(0, end);
        if (!line.empty())
            xscal::log(host_, "[swf] diagnostics: %.*s", static_cast<int>(line.size()), line.data());
        if (end == std::string_view::npos)
            break;
        rest.remove_prefix(end + 1);
    }
}

}
