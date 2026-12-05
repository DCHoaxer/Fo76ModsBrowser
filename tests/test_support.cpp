#include "test_support.hpp"

#include <Windows.h>

#include <cstdio>

namespace testSupport {

int failures = 0;
int checkCount = 0;

void reportFailure(const char* file, int line, const char* expression)
{
    std::fprintf(stderr, "%s:%d: check failed: %s\n", file, line, expression);
    ++failures;
}

std::wstring executableDirectory()
{
    wchar_t path[MAX_PATH];
    const DWORD length = GetModuleFileNameW(nullptr, path, MAX_PATH);
    std::wstring directory{path, length};
    directory.resize(directory.find_last_of(L'\\') + 1);
    return directory;
}

std::string readTestFile(const std::wstring& relativePath)
{
    const std::wstring path = executableDirectory() + relativePath;
    const HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    std::string text;
    if (file == INVALID_HANDLE_VALUE)
        return text;
    LARGE_INTEGER size{};
    GetFileSizeEx(file, &size);
    text.resize(static_cast<std::size_t>(size.QuadPart));
    DWORD count = 0;
    ReadFile(file, text.data(), static_cast<DWORD>(text.size()), &count, nullptr);
    CloseHandle(file);
    return text;
}

std::wstring makeTempDirectory()
{
    wchar_t temp[MAX_PATH];
    GetTempPathW(MAX_PATH, temp);
    std::wstring path = temp;
    path += L"mod_browser_test_" + std::to_wstring(GetCurrentProcessId());
    return path;
}

std::wstring archivePath(const wchar_t* name)
{
    return executableDirectory() + L"data\\archives\\" + name;
}

std::string readWholeFile(const std::wstring& path)
{
    const HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    std::string bytes;
    if (file == INVALID_HANDLE_VALUE)
        return "<missing>";
    LARGE_INTEGER size{};
    GetFileSizeEx(file, &size);
    bytes.resize(static_cast<std::size_t>(size.QuadPart));
    DWORD count = 0;
    if (!bytes.empty())
        ReadFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &count, nullptr);
    CloseHandle(file);
    return bytes;
}

bool writeWholeFile(const std::wstring& path, const std::string& bytes)
{
    const HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
        FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return false;
    DWORD count = 0;
    const bool ok = bytes.empty()
        || (WriteFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &count, nullptr)
            && count == bytes.size());
    CloseHandle(file);
    return ok;
}

}
