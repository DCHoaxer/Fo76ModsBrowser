#pragma once

#include "xscal/movie.hpp"

#include <atomic>
#include <cstdint>
#include <string>
#include <string_view>

namespace fallout76::modBrowser {

// Log lines for the in-game test of the main-menu entry.

// Short text for a value: the string, the number, true/false, null, undefined
// or the kind of object.
[[nodiscard]] std::string describeValue(const xscal::Value& value);

// Logs index, text, action, dataKeyword, entryStyle and disabled of every item
// of root1.MainList.MenuList_mc.List_mc.MenuListData. Returns the number of
// items, or 0 when the array is missing or empty (nothing is logged then).
std::uint32_t logMainListItems(const XScalHost* host, xscal::Movie& movie, const char* reason);

// Logs whether root1.__SFCodeObj exists and is an object.
void logCodeObject(const XScalHost* host, xscal::Movie& movie);

// Logs calls the game makes into the movie (MovieRoot::Invoke): the first
// kFirstCalls of each movie load, then only calls whose name contains
// "UserEvent", with the first string argument. At most kMaxLines lines in
// total. Counters are atomic because invoke filters run on any game thread.
class InvokeLog final {
public:
    static constexpr std::uint32_t kFirstCalls = 40;
    static constexpr std::uint32_t kMaxLines = 200;

    explicit InvokeLog(const XScalHost* host) : host_(host) {}

    // Call when a movie loads: the first-calls budget starts again.
    void startMovieLoad() noexcept { callsThisLoad_.store(0); }
    void log(std::string_view path, const xscal::Args& args);

private:
    const XScalHost* host_;
    std::atomic<std::uint32_t> callsThisLoad_{};
    std::atomic<std::uint32_t> lines_{};
};

}
