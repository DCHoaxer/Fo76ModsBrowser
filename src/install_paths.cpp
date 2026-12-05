#include "install_paths.hpp"

#include <Windows.h>
#include <KnownFolders.h>
#include <ShlObj.h>

#include <string_view>

namespace fallout76::modBrowser {
namespace {

std::wstring removeTrailingBackslashes(std::wstring path)
{
    while (!path.empty() && path.back() == L'\\')
        path.pop_back();
    return path;
}

}

InstallPaths makeInstallPaths(const std::wstring& gameDirectory, const std::wstring& documentsDirectory)
{
    InstallPaths paths;
    paths.gameDirectory = removeTrailingBackslashes(gameDirectory);
    if (!paths.gameDirectory.empty()) {
        paths.dataDirectory = paths.gameDirectory + L"\\Data";
        paths.vaultDirectory = paths.gameDirectory + L"\\ModsVault";
        paths.extractDirectory = paths.vaultDirectory + L"\\_extract";
        paths.pendingDirectory = paths.vaultDirectory + L"\\_pending";
        paths.recordDirectory = paths.dataDirectory + L"\\modsdata";
        paths.recordPath = paths.recordDirectory + L"\\modbrowser.installed.json";
    }
    const std::wstring documents = removeTrailingBackslashes(documentsDirectory);
    if (!documents.empty()) {
        paths.customIniPath = documents + L"\\My Games\\Fallout 76\\Fallout76Custom.ini";
        paths.customIniBackupPath = paths.customIniPath + L".modbrowser-backup";
    }
    return paths;
}

InstallPaths findInstallPaths(std::string& error)
{
    wchar_t module[MAX_PATH];
    const DWORD length = GetModuleFileNameW(nullptr, module, MAX_PATH);
    if (length == 0 || length >= MAX_PATH) {
        error = "Could not read the path of the game executable";
        return {};
    }
    std::wstring gameDirectory{module, length};
    const std::size_t separator = gameDirectory.find_last_of(L'\\');
    if (separator == std::wstring::npos) {
        error = "The game executable path has no folder";
        return {};
    }
    gameDirectory.resize(separator);

    std::wstring documents;
    PWSTR documentsPath = nullptr;
    if (SHGetKnownFolderPath(FOLDERID_Documents, KF_FLAG_DEFAULT, nullptr, &documentsPath) == S_OK)
        documents = documentsPath;
    CoTaskMemFree(documentsPath);
    if (documents.empty())
        error = "Could not find the Documents folder";
    return makeInstallPaths(gameDirectory, documents);
}

}
