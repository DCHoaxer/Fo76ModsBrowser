#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace fallout76::modBrowser {

// Text conversion for file names. toWide() returns an empty string when the text is not valid UTF-8.
[[nodiscard]] std::wstring toWide(std::string_view utf8);
[[nodiscard]] std::string toUtf8(std::wstring_view wide);

// Reads the whole file. Returns false when it cannot be opened, is larger than maxBytes or the
// read comes up short. A missing file is not distinguished; use fileExists() first.
[[nodiscard]] bool readFileBytes(const std::wstring& path, std::uint64_t maxBytes, std::string& bytes);

// Writes the bytes to "<path>.tmp" and renames it over the target, so a failed write leaves the old
// file in place. The folder must exist. Returns false on any failure.
[[nodiscard]] bool writeFileViaTemp(const std::wstring& path, std::string_view bytes);

[[nodiscard]] bool fileExists(const std::wstring& path);
// -1 when the file does not exist.
[[nodiscard]] std::int64_t fileSize(const std::wstring& path);

// True when both files exist, have the same size and the same bytes.
[[nodiscard]] bool fileContentsEqual(const std::wstring& firstPath, const std::wstring& secondPath);

// Free bytes available to the user on the volume that holds the folder (the folder must exist).
// Returns false when the query fails.
[[nodiscard]] bool freeDiskSpace(const std::wstring& directory, std::uint64_t& freeBytes);

// True when both paths are on the same volume. False when either volume cannot be determined.
[[nodiscard]] bool isSameVolume(const std::wstring& firstPath, const std::wstring& secondPath);

// Creates the folder and its missing parents. Returns true when the folder exists afterwards.
[[nodiscard]] bool createDirectories(const std::wstring& path);

// Deletes the files and folders inside the folder and keeps the folder. Returns false when
// something could not be deleted.
bool emptyDirectory(const std::wstring& path);

}
