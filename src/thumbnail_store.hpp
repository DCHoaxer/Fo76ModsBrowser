#pragma once

#include "thumbnail_data.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace fallout76::modBrowser {

// Files directly in `directory` that match the pattern (for example L"*.json"),
// with their last write times. Directories are skipped. Names are narrowed to
// ASCII.
[[nodiscard]] std::vector<ThumbnailFile> listDirectoryFiles(
    const std::wstring& directory, const std::wstring& pattern);

// Downloaded thumbnail files in one folder, named by thumbnailFileStem() plus
// the extension of the detected format. The folder is created by save().
class ThumbnailStore final {
public:
    // keepOtherUrls: save() keeps the files of the same mod that have another
    // URL. The details view stores several images per mod.
    explicit ThumbnailStore(std::wstring directory, std::size_t maxFiles = kMaxThumbnailFiles,
        bool keepOtherUrls = false)
        : directory_(std::move(directory)), maxFiles_(maxFiles), keepOtherUrls_(keepOtherUrls)
    {
    }

    // Reads the file saved for this mod and URL and sets its last write time to
    // now, so trim() keeps files that are used. Returns false when there is none.
    [[nodiscard]] bool find(std::int64_t modId, std::string_view url, std::string& bytes,
        ImageFormat& format) const;
    // Writes the file, deletes files of the same mod with another URL (unless
    // keepOtherUrls), then deletes the oldest files beyond the cap.
    [[nodiscard]] bool save(std::int64_t modId, std::string_view url, ImageFormat format,
        std::string_view bytes) const;
    // Deletes the file saved for this mod and URL, whatever its extension. Used
    // when a stored file cannot be decoded.
    void remove(std::int64_t modId, std::string_view url) const;
    // Deletes the oldest files so that at most maxFiles remain.
    void trim() const;

private:
    [[nodiscard]] std::wstring pathFor(const std::string& fileName) const;
    void createDirectory() const;

    std::wstring directory_;
    std::size_t maxFiles_;
    bool keepOtherUrls_;
};

}
