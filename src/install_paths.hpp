#pragma once

#include <string>

namespace fallout76::modBrowser {

// The folders and files that installing a mod touches. Paths have no trailing backslash.
struct InstallPaths final {
    std::wstring gameDirectory;
    // <game>\Data
    std::wstring dataDirectory;
    // <game>\ModsVault: downloaded archives, kept after the install.
    std::wstring vaultDirectory;
    // <game>\ModsVault\_extract: files taken out of an archive, emptied after each install.
    std::wstring extractDirectory;
    // <game>\ModsVault\_pending: new versions of BA2 files the game had open, swapped in at the next start.
    std::wstring pendingDirectory;
    // <Documents>\My Games\Fallout 76\Fallout76Custom.ini; empty when Documents was not found.
    std::wstring customIniPath;
    // The same name with ".modbrowser-backup" added.
    std::wstring customIniBackupPath;
    // <game>\Data\modsdata: the folder of xScal mod storage.
    std::wstring recordDirectory;
    // <game>\Data\modsdata\modbrowser.installed.json: xScal mod storage document "modbrowser.installed".
    std::wstring recordPath;

    [[nodiscard]] bool hasGameDirectory() const noexcept { return !gameDirectory.empty(); }
};

// Builds the paths from the game folder and the Documents folder. Either may be empty; the
// paths that depend on it stay empty.
[[nodiscard]] InstallPaths makeInstallPaths(
    const std::wstring& gameDirectory, const std::wstring& documentsDirectory);

// Reads the game folder from the path of the running executable and the Documents folder from
// the shell. Fills error and returns paths without a game folder when the executable path is unreadable.
[[nodiscard]] InstallPaths findInstallPaths(std::string& error);

}
