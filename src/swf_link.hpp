#pragma once

#include "xscal/movie.hpp"

#include <cstdint>
#include <string>

namespace fallout76::modBrowser {

// Loads ModBrowser.swf into seventysixmenu.swf and attaches the native
// functions to its document object.
//
// SeventySixMenu (root1) is a sealed class, so nothing is set on it. The
// Loader and the loaded document object are kept as retained references and
// read back with Movie::load() on every use.
//
// All members except the log pointer are used only by the movie callbacks of
// seventysixmenu.swf (onLoad, onFrame, onUnload), which do not overlap.
class SwfLink final {
public:
    // Function IDs from xscal::defineFunction().
    struct Functions final {
        std::uint32_t requestPage{xscal::invalidFunctionId};
        std::uint32_t closeBrowser{xscal::invalidFunctionId};
        std::uint32_t thumbnailFailed{xscal::invalidFunctionId};
        std::uint32_t requestDetails{xscal::invalidFunctionId};
        std::uint32_t setEndorsement{xscal::invalidFunctionId};
        std::uint32_t setTracked{xscal::invalidFunctionId};
        std::uint32_t requestModFiles{xscal::invalidFunctionId};
        std::uint32_t installFile{xscal::invalidFunctionId};
        std::uint32_t uninstallMod{xscal::invalidFunctionId};
        std::uint32_t cancelInstall{xscal::invalidFunctionId};
        std::uint32_t requestInstalledPage{xscal::invalidFunctionId};
        std::uint32_t toggleLogin{xscal::invalidFunctionId};
    };

    SwfLink(const XScalHost* host, std::string swfPath, Functions functions)
        : host_(host), swfPath_(std::move(swfPath)), functions_(functions)
    {
    }

    // Forgets the loader of a movie that is gone or about to be. Call from
    // onUnload (with the movie, so the references are dropped) and from onLoad.
    void reset(xscal::Movie& movie);
    // Starts the load and, until the content exists, checks for it. A failed
    // start is tried again after 30 frames. Does nothing once loaded.
    void advance(xscal::Movie& movie);

    [[nodiscard]] bool isLoaded() const noexcept { return loaded_; }
    // A borrowed view of the document object of ModBrowser.swf, or an invalid
    // value before the SWF has loaded.
    [[nodiscard]] xscal::Value content(xscal::Movie& movie) const noexcept;
    // Logs content.diagnostics() when it returns text that differs from the
    // last text logged. Does nothing before the SWF has loaded.
    void logContentDiagnostics(xscal::Movie& movie);

private:
    bool startLoad(xscal::Movie& movie);
    void checkContent(xscal::Movie& movie);
    void attachNativeFunctions(xscal::Movie& movie, const xscal::Value& content);
    void logLoadTimeout(xscal::Movie& movie);

    const XScalHost* host_;
    std::string swfPath_;
    Functions functions_;

    xscal::Ref loaderRef_;
    xscal::Ref contentRef_;
    bool loadStarted_{};
    bool loaded_{};
    bool loggedStartFailure_{};
    bool loggedTimeout_{};
    std::uint32_t framesSinceStart_{};
    std::uint32_t framesUntilRetry_{};
    std::uint32_t startAttempts_{};
    std::string lastDiagnostics_;
};

}
