#include "file_io.hpp"

#include <Windows.h>

namespace fallout76::modBrowser {

std::wstring toWide(std::string_view utf8)
{
    if (utf8.empty())
        return {};
    const int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8.data(),
        static_cast<int>(utf8.size()), nullptr, 0);
    if (length <= 0)
        return {};
    std::wstring wide(static_cast<std::size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8.data(), static_cast<int>(utf8.size()),
        wide.data(), length);
    return wide;
}

std::string toUtf8(std::wstring_view wide)
{
    if (wide.empty())
        return {};
    const int size = WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()),
        nullptr, 0, nullptr, nullptr);
    if (size <= 0)
        return {};
    std::string utf8(static_cast<std::size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), utf8.data(), size,
        nullptr, nullptr);
    return utf8;
}

bool readFileBytes(const std::wstring& path, std::uint64_t maxBytes, std::string& bytes)
{
    const HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
        nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return false;
    LARGE_INTEGER size{};
    bool read = GetFileSizeEx(file, &size) != 0 && size.QuadPart >= 0 &&
        static_cast<std::uint64_t>(size.QuadPart) <= maxBytes;
    if (read) {
        bytes.resize(static_cast<std::size_t>(size.QuadPart));
        DWORD count = 0;
        read = bytes.empty() ||
            (ReadFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &count, nullptr) != 0 &&
                count == bytes.size());
    }
    CloseHandle(file);
    return read;
}

bool writeFileViaTemp(const std::wstring& path, std::string_view bytes)
{
    const std::wstring temporaryPath = path + L".tmp";
    const HANDLE file = CreateFileW(temporaryPath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
        FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return false;
    DWORD count = 0;
    const bool written = bytes.empty() ||
        (WriteFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &count, nullptr) != 0 &&
            count == bytes.size());
    const bool flushed = written && FlushFileBuffers(file) != 0;
    CloseHandle(file);
    if (!flushed || MoveFileExW(temporaryPath.c_str(), path.c_str(),
                        MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) == 0) {
        DeleteFileW(temporaryPath.c_str());
        return false;
    }
    return true;
}

bool fileExists(const std::wstring& path)
{
    return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
}

std::int64_t fileSize(const std::wstring& path)
{
    WIN32_FILE_ATTRIBUTE_DATA data{};
    if (GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &data) == 0)
        return -1;
    return static_cast<std::int64_t>((static_cast<std::uint64_t>(data.nFileSizeHigh) << 32) |
        data.nFileSizeLow);
}

bool fileContentsEqual(const std::wstring& firstPath, const std::wstring& secondPath)
{
    if (fileSize(firstPath) < 0 || fileSize(firstPath) != fileSize(secondPath))
        return false;
    const auto open = [](const std::wstring& path) {
        return CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
            FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    };
    const HANDLE first = open(firstPath);
    const HANDLE second = open(secondPath);
    bool equal = first != INVALID_HANDLE_VALUE && second != INVALID_HANDLE_VALUE;
    constexpr std::size_t kChunk = 1u << 20;
    std::string firstBytes(equal ? kChunk : 0, '\0');
    std::string secondBytes(equal ? kChunk : 0, '\0');
    while (equal) {
        DWORD firstCount = 0;
        DWORD secondCount = 0;
        equal = ReadFile(first, firstBytes.data(), static_cast<DWORD>(kChunk), &firstCount, nullptr) != 0 &&
            ReadFile(second, secondBytes.data(), static_cast<DWORD>(kChunk), &secondCount, nullptr) != 0 &&
            firstCount == secondCount &&
            std::char_traits<char>::compare(firstBytes.data(), secondBytes.data(), firstCount) == 0;
        if (equal && firstCount == 0)
            break;
    }
    if (first != INVALID_HANDLE_VALUE)
        CloseHandle(first);
    if (second != INVALID_HANDLE_VALUE)
        CloseHandle(second);
    return equal;
}

bool freeDiskSpace(const std::wstring& directory, std::uint64_t& freeBytes)
{
    ULARGE_INTEGER available{};
    if (GetDiskFreeSpaceExW(directory.c_str(), &available, nullptr, nullptr) == 0)
        return false;
    freeBytes = available.QuadPart;
    return true;
}

bool isSameVolume(const std::wstring& firstPath, const std::wstring& secondPath)
{
    wchar_t first[MAX_PATH + 1];
    wchar_t second[MAX_PATH + 1];
    if (GetVolumePathNameW(firstPath.c_str(), first, MAX_PATH) == 0 ||
        GetVolumePathNameW(secondPath.c_str(), second, MAX_PATH) == 0)
        return false;
    return CompareStringOrdinal(first, -1, second, -1, TRUE) == CSTR_EQUAL;
}

bool createDirectories(const std::wstring& path)
{
    if (path.empty())
        return false;
    const DWORD attributes = GetFileAttributesW(path.c_str());
    if (attributes != INVALID_FILE_ATTRIBUTES)
        return (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
    const std::size_t separator = path.find_last_of(L'\\');
    if (separator != std::wstring::npos && separator > 0 && path[separator - 1] != L':' &&
        !createDirectories(path.substr(0, separator)))
        return false;
    return CreateDirectoryW(path.c_str(), nullptr) != 0 || GetLastError() == ERROR_ALREADY_EXISTS;
}

bool emptyDirectory(const std::wstring& path)
{
    WIN32_FIND_DATAW found{};
    const HANDLE search = FindFirstFileW((path + L"\\*").c_str(), &found);
    if (search == INVALID_HANDLE_VALUE)
        return GetLastError() == ERROR_FILE_NOT_FOUND || GetLastError() == ERROR_PATH_NOT_FOUND;
    bool allDeleted = true;
    do {
        const std::wstring name = found.cFileName;
        if (name == L"." || name == L"..")
            continue;
        const std::wstring child = path + L"\\" + name;
        if ((found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0 &&
            (found.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) == 0) {
            if (!emptyDirectory(child) || RemoveDirectoryW(child.c_str()) == 0)
                allDeleted = false;
        } else if ((found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
            // A link: remove the link itself, never what it points to.
            if (RemoveDirectoryW(child.c_str()) == 0)
                allDeleted = false;
        } else {
            SetFileAttributesW(child.c_str(), FILE_ATTRIBUTE_NORMAL);
            if (DeleteFileW(child.c_str()) == 0)
                allDeleted = false;
        }
    } while (FindNextFileW(search, &found) != 0);
    FindClose(search);
    return allDeleted;
}

}
