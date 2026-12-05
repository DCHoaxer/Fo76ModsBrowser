#pragma once

#include "mod_page.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>

namespace fallout76::modBrowser {

// Response files kept in the cache folder; write() deletes the oldest beyond this.
inline constexpr std::size_t kMaxCachedResponses = 300;

struct CacheEntry final {
    // Unix time in seconds, UTC, when the body was received.
    std::int64_t savedAt{};
    // The GraphQL response body exactly as Nexus Mods sent it.
    std::string body;
};

[[nodiscard]] std::int64_t unixTimeNow() noexcept;

// FNV-1a, 64 bit. Used for cache file names.
[[nodiscard]] std::uint64_t hashText(std::string_view text) noexcept;

// File name (without extension) for the cached response of a query. It holds
// the sort, adult flag, offset, count and a hash of the category name.
[[nodiscard]] std::string makeCacheKey(const ModQuery& query);

// Returns true when an entry saved at savedAt is younger than cacheMinutes.
[[nodiscard]] bool isFresh(std::int64_t savedAt, std::int64_t now, int cacheMinutes) noexcept;

// One file per query key in a directory, holding the save time on the first
// line and the response body after it.
class ModCache final {
public:
    explicit ModCache(std::wstring directory, std::size_t maxFiles = kMaxCachedResponses)
        : directory_(std::move(directory)), maxFiles_(maxFiles)
    {
    }

    // Returns false when there is no file for the key or it is malformed.
    [[nodiscard]] bool read(std::string_view key, CacheEntry& entry) const;
    // Creates the directory if needed and replaces the file for the key, then
    // deletes the oldest .json files beyond maxFiles.
    [[nodiscard]] bool write(std::string_view key, std::string_view body, std::int64_t now) const;

private:
    [[nodiscard]] std::wstring pathFor(std::string_view key) const;

    std::wstring directory_;
    std::size_t maxFiles_;
};

}
