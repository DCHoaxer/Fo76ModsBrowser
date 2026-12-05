#pragma once

#include "install_paths.hpp"
#include "install_record.hpp"

#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace fallout76::modBrowser {

// Receives one log line without a tag, for example "mod 287 file 1: copied SFE - Main.ba2 to Data".
using InstallLog = std::function<void(const std::string&)>;
// Called with "extract" and "install" when the install enters that step.
using InstallStageCallback = std::function<void(std::string_view stage)>;

struct InstallRequest final {
    std::int64_t modId{};
    std::int64_t fileId{};
    // Group ID of the Nexus file; 0 when unknown. Files of one upload chain share it.
    std::int64_t groupId{};
    std::string version;
    // The downloaded archive and its file name in ModsVault.
    std::wstring archivePath;
    std::string archiveFileName;
    // ISO 8601 UTC time for the record.
    std::string installedAt;
};

struct InstallOutcome final {
    // Empty on success and after a cancel.
    std::string error;
    bool cancelled{};
    // The BA2 files of the installed file (also those that wait for a restart to be swapped in).
    std::vector<std::string> archives;
    // Paths in the archive that are not .ba2 files: the .txt files of an installed archive, or every
    // other file of a refused one.
    std::vector<std::string> skipped;
    // Archives whose new version is staged in ModsVault\_pending because the game has the old one open.
    std::vector<std::string> stagedReplaces;
};

// Installs the .ba2 files of a downloaded archive for a mod:
//   1. lists the archive and plans the .ba2 files (planBa2Install); an archive with no .ba2 file or with
//      any file other than .ba2 and .txt files is refused (.txt files are not installed);
//   2. refuses to touch a Data\<name> file that exists and is not recorded for this mod, unless it
//      has the size of the archive entry and, after extraction, the same bytes (left by an install
//      that the game closed before the record was written);
//   3. checks the free space of the extract folder and of the Data volume, then extracts the files to
//      ModsVault\_extract\<modId>-<fileId>; a file that is empty or does not start with "BTDX" is refused;
//   4. puts them in Data (moved through a temporary name for a new file; for a file of this mod the old
//      file is renamed to "<name>.modbrowser-old" first; when the game has that file open, the new
//      file waits in ModsVault\_pending and applyPendingFileWork() swaps it in at the next start);
//   5. adds the names to sResourceArchive2List in Fallout76Custom.ini;
//   6. writes the record, then deletes the ".modbrowser-old" files and the obsolete archives.
// A file with the same fileId, or the same known groupId, as the mod's recorded file replaces it: the
// archives of the recorded file that the new one lacks are obsolete (removed from the INI, deleted from
// Data after the record is saved, or queued as pending removals when the game has them open). Any other
// file of the mod is added: the mod keeps the union of the archives and the new file becomes the entry.
// `record` is updated and saved on success; on an error the files this call created are deleted and
// replaced files are put back. The extract folder is emptied in every case. `cancel` is read while the
// files are extracted and before they are put in Data.
[[nodiscard]] InstallOutcome installArchive(const InstallPaths& paths, InstallRecord& record,
    const InstallRequest& request, const std::atomic<bool>& cancel, const InstallStageCallback& onStage,
    const InstallLog& log);

struct UninstallOutcome final {
    // Empty on success.
    std::string error;
    std::vector<std::string> removedFromIni;
    std::vector<std::string> deleted;
    // Files the game has open; they stay in the record as pending removals.
    std::vector<std::string> pendingRemoval;
    // True when `record` was replaced, even when the final save failed (the result then also has an error).
    bool recordChanged{};
};

// Removes the archives of the mod from the INI at once and tries to delete them from Data. A file
// that cannot be deleted goes to the record's pendingRemoval. The mod leaves the installed list. Only
// archives recorded for the mod are touched.
[[nodiscard]] UninstallOutcome uninstallMod(
    const InstallPaths& paths, InstallRecord& record, std::int64_t modId, const InstallLog& log);

struct PendingWorkOutcome final {
    int removalsDone{};
    int removalsKept{};
    int replacesDone{};
    int replacesKept{};
    bool recordChanged{};
};

// Run at plugin start, before the game reads Data: deletes the files in pendingRemoval, moves the
// staged files of pendingReplace over their Data files, and clears pendingRestart of every installed
// mod that has no pending replace left. Entries that still fail stay in the record for the next start.
// Also deletes "<name>.modbrowser-tmp" and "<name>.modbrowser-old" files next to the Data files of
// recorded archives; an ".modbrowser-old" file whose Data file is missing is moved back. Saves the
// record when it changed.
PendingWorkOutcome applyPendingFileWork(const InstallPaths& paths, InstallRecord& record, const InstallLog& log);

// Returns an error text when the folder (on the ModsVault volume) or, if that is another volume, the Data
// folder has less free space than neededBytes plus a margin of 64 MB. Empty when there is enough space or
// the free space cannot be read.
[[nodiscard]] std::string checkFreeSpace(
    const InstallPaths& paths, const std::wstring& extractDirectory, std::uint64_t neededBytes);

// A name that can be written into sResourceArchive2List: recordable, no comma, no space or tab at
// either end.
[[nodiscard]] bool isIniSafeArchiveName(std::string_view name) noexcept;

}
