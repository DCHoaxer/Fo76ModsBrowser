#include "thumbnail_store.hpp"

#include <Windows.h>

namespace fallout76::modBrowser {
namespace {

constexpr ImageFormat kFormats[]{
    ImageFormat::Png, ImageFormat::Jpeg, ImageFormat::Gif, ImageFormat::WebP, ImageFormat::Unknown};
constexpr std::uint64_t kMaxThumbnailFileSize = 4 * 1024 * 1024;

std::wstring widenAscii(std::string_view text)
{
    return std::wstring{text.begin(), text.end()};
}

std::string narrowAscii(const wchar_t* text)
{
    std::string narrow;
    for (; *text != L'\0'; ++text)
        narrow += *text < 0x80 ? static_cast<char>(*text) : '?';
    return narrow;
}

}

std::vector<ThumbnailFile> listDirectoryFiles(const std::wstring& directory, const std::wstring& pattern)
{
    std::vector<ThumbnailFile> files;
    WIN32_FIND_DATAW data{};
    const HANDLE find = FindFirstFileW((directory + L"\\" + pattern).c_str(), &data);
    if (find == INVALID_HANDLE_VALUE)
        return files;
    do {
        if ((data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0)
            continue;
        const std::uint64_t time = (std::uint64_t{data.ftLastWriteTime.dwHighDateTime} << 32) |
            data.ftLastWriteTime.dwLowDateTime;
        files.push_back(ThumbnailFile{narrowAscii(data.cFileName), time});
    } while (FindNextFileW(find, &data) != 0);
    FindClose(find);
    return files;
}

std::wstring ThumbnailStore::pathFor(const std::string& fileName) const
{
    std::wstring path = directory_;
    if (!path.empty() && path.back() != L'\\')
        path += L'\\';
    return path + widenAscii(fileName);
}

void ThumbnailStore::createDirectory() const
{
    // The cache folder is the parent of the thumbnail folder. Both calls fail
    // with ERROR_ALREADY_EXISTS when the folder exists, which is fine.
    std::wstring parent = directory_;
    while (!parent.empty() && parent.back() == L'\\')
        parent.pop_back();
    const std::size_t slash = parent.find_last_of(L'\\');
    if (slash != std::wstring::npos)
        CreateDirectoryW(parent.substr(0, slash).c_str(), nullptr);
    CreateDirectoryW(directory_.c_str(), nullptr);
}

bool ThumbnailStore::find(std::int64_t modId, std::string_view url, std::string& bytes,
    ImageFormat& format) const
{
    const std::string stem = thumbnailFileStem(modId, url);
    for (const ImageFormat candidate : kFormats) {
        const std::wstring path = pathFor(stem + "." + std::string{imageExtension(candidate)});
        // FILE_WRITE_ATTRIBUTES is for SetFileTime() below.
        const HANDLE file = CreateFileW(path.c_str(), GENERIC_READ | FILE_WRITE_ATTRIBUTES,
            FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE)
            continue;
        LARGE_INTEGER size{};
        bool read = GetFileSizeEx(file, &size) != 0 && size.QuadPart > 0 &&
            static_cast<std::uint64_t>(size.QuadPart) <= kMaxThumbnailFileSize;
        if (read) {
            bytes.resize(static_cast<std::size_t>(size.QuadPart));
            DWORD count = 0;
            read = ReadFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &count, nullptr) != 0 &&
                count == bytes.size();
        }
        if (read) {
            // trim() deletes the oldest write times first; a file that is used again counts as new.
            FILETIME now{};
            GetSystemTimeAsFileTime(&now);
            SetFileTime(file, nullptr, nullptr, &now);
        }
        CloseHandle(file);
        if (!read)
            continue;
        format = sniffImageFormat(bytes);
        return true;
    }
    return false;
}

bool ThumbnailStore::save(std::int64_t modId, std::string_view url, ImageFormat format,
    std::string_view bytes) const
{
    createDirectory();

    const std::string stem = thumbnailFileStem(modId, url);
    const std::string fileName = stem + "." + std::string{imageExtension(format)};
    const std::wstring path = pathFor(fileName);
    // The thread id keeps two workers that save the same file from sharing a temporary file.
    const std::wstring temporaryPath = path + L"." + std::to_wstring(GetCurrentThreadId()) + L".tmp";

    const HANDLE file = CreateFileW(temporaryPath.c_str(), GENERIC_WRITE, 0, nullptr,
        CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return false;
    DWORD count = 0;
    const bool written =
        WriteFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &count, nullptr) != 0 &&
        count == bytes.size();
    CloseHandle(file);
    if (!written || MoveFileExW(temporaryPath.c_str(), path.c_str(),
                        MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) == 0) {
        DeleteFileW(temporaryPath.c_str());
        return false;
    }

    // Files of this mod with another URL hash or format are older thumbnails.
    if (!keepOtherUrls_)
        for (const ThumbnailFile& other :
            listDirectoryFiles(directory_, widenAscii(thumbnailModPrefix(modId)) + L"*"))
            if (other.name != fileName)
                DeleteFileW(pathFor(other.name).c_str());
    trim();
    return true;
}

void ThumbnailStore::remove(std::int64_t modId, std::string_view url) const
{
    const std::string stem = thumbnailFileStem(modId, url);
    for (const ImageFormat candidate : kFormats)
        DeleteFileW(pathFor(stem + "." + std::string{imageExtension(candidate)}).c_str());
}

void ThumbnailStore::trim() const
{
    for (const std::string& name : chooseFilesToDelete(listDirectoryFiles(directory_, L"*"), maxFiles_))
        DeleteFileW(pathFor(name).c_str());
}

}
