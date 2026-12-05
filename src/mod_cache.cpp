#include "mod_cache.hpp"

#include "thumbnail_store.hpp"

#include <Windows.h>

#include <charconv>
#include <cstdio>
#include <ctime>

namespace fallout76::modBrowser {
namespace {

constexpr std::uint64_t kMaxCacheFileSize = 4 * 1024 * 1024;

}

std::uint64_t hashText(std::string_view text) noexcept
{
    // FNV-1a, 64 bit.
    std::uint64_t hash = 14695981039346656037ull;
    for (const char c : text) {
        hash ^= static_cast<unsigned char>(c);
        hash *= 1099511628211ull;
    }
    return hash;
}

std::int64_t unixTimeNow() noexcept
{
    return static_cast<std::int64_t>(std::time(nullptr));
}

std::string makeCacheKey(const ModQuery& query)
{
    std::string key{sortKey(query.sort)};
    key += query.includeAdult ? "-adult" : "-safe";
    key += "-o" + std::to_string(query.offset);
    key += "-n" + std::to_string(query.count);
    if (query.category.empty()) {
        key += "-all";
    } else {
        char hash[17];
        std::snprintf(hash, sizeof(hash), "%016llx",
            static_cast<unsigned long long>(hashText(query.category)));
        key += "-c";
        key += hash;
    }
    return key;
}

bool isFresh(std::int64_t savedAt, std::int64_t now, int cacheMinutes) noexcept
{
    const std::int64_t age = now - savedAt;
    // A save time in the future means the clock was set back; do not trust it.
    return age >= 0 && age < static_cast<std::int64_t>(cacheMinutes) * 60;
}

std::wstring ModCache::pathFor(std::string_view key) const
{
    std::wstring path = directory_;
    if (!path.empty() && path.back() != L'\\')
        path += L'\\';
    path.append(key.begin(), key.end());
    path += L".json";
    return path;
}

bool ModCache::read(std::string_view key, CacheEntry& entry) const
{
    const std::wstring path = pathFor(key);
    const HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return false;
    std::string text;
    LARGE_INTEGER size{};
    bool read = GetFileSizeEx(file, &size) != 0 && size.QuadPart > 0 &&
        static_cast<std::uint64_t>(size.QuadPart) <= kMaxCacheFileSize;
    if (read) {
        text.resize(static_cast<std::size_t>(size.QuadPart));
        DWORD count = 0;
        read = ReadFile(file, text.data(), static_cast<DWORD>(text.size()), &count, nullptr) != 0 &&
            count == text.size();
    }
    CloseHandle(file);
    if (!read)
        return false;

    const std::size_t lineEnd = text.find('\n');
    if (lineEnd == std::string::npos)
        return false;
    std::int64_t savedAt = 0;
    const auto parsed = std::from_chars(text.data(), text.data() + lineEnd, savedAt);
    if (parsed.ec != std::errc{} || parsed.ptr != text.data() + lineEnd)
        return false;
    entry.savedAt = savedAt;
    entry.body.assign(text, lineEnd + 1, std::string::npos);
    return true;
}

bool ModCache::write(std::string_view key, std::string_view body, std::int64_t now) const
{
    // Fails with ERROR_ALREADY_EXISTS when the directory exists, which is fine.
    CreateDirectoryW(directory_.c_str(), nullptr);

    const std::wstring path = pathFor(key);
    const std::wstring temporaryPath = path + L".tmp";
    std::string text = std::to_string(now);
    text += '\n';
    text += body;

    const HANDLE file = CreateFileW(temporaryPath.c_str(), GENERIC_WRITE, 0, nullptr,
        CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return false;
    DWORD count = 0;
    const bool written =
        WriteFile(file, text.data(), static_cast<DWORD>(text.size()), &count, nullptr) != 0 &&
        count == text.size();
    CloseHandle(file);
    // The move replaces the old entry, so a failed write leaves it in place.
    if (!written ||
        MoveFileExW(temporaryPath.c_str(), path.c_str(),
            MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) == 0) {
        DeleteFileW(temporaryPath.c_str());
        return false;
    }

    for (const std::string& name : chooseFilesToDelete(listDirectoryFiles(directory_, L"*.json"), maxFiles_)) {
        std::wstring oldPath = directory_;
        if (!oldPath.empty() && oldPath.back() != L'\\')
            oldPath += L'\\';
        oldPath.append(name.begin(), name.end());
        DeleteFileW(oldPath.c_str());
    }
    return true;
}

}
