#pragma once

#include <cstdint>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace fallout76::modBrowser {

// What the mod browser installed, kept in xScal mod storage as
// <game>\Data\modsdata\modbrowser.installed.json (format version 1):
//
// {"version":1,
//  "installed":[{"modId":287,"fileId":1,"version":"0.0.116","fileName":"SFE.zip",
//                "archives":["SFE - Main.ba2"],"installedAt":"2026-10-17T12:00:00Z","pendingRestart":true,
//                "groupId":1309447}],
//  "pendingRemoval":[{"modId":4389,"archives":["X.ba2"]}],
//  "pendingReplace":[{"from":"ModsVault\\_pending\\X.ba2","to":"Data\\X.ba2"}]}

struct InstalledMod final {
    std::int64_t modId{};
    std::int64_t fileId{};
    std::string version;
    // The archive file in ModsVault that the mod was installed from.
    std::string fileName;
    // Base names of the BA2 files in Data, as listed in sResourceArchive2List.
    std::vector<std::string> archives;
    // ISO 8601 UTC, for example "2026-10-17T12:00:00Z".
    std::string installedAt;
    // True for an install made in this game session; cleared at the next plugin start.
    bool pendingRestart{};
    // Group ID of the Nexus file this entry was installed from; 0 when unknown (records written before
    // the field existed have no "groupId" key). Files of one upload chain share a group ID.
    std::int64_t groupId{};
};

// BA2 files of an uninstalled mod that the game had open; deleted at the next plugin start.
struct PendingRemoval final {
    std::int64_t modId{};
    std::vector<std::string> archives;
};

// A new version of a BA2 file that the game had open. `from` is in ModsVault\_pending and `to` in
// Data, both relative to the game folder; they are swapped at the next plugin start.
struct PendingReplace final {
    std::string from;
    std::string to;
};

struct InstallRecord final {
    std::vector<InstalledMod> installed;
    std::vector<PendingRemoval> pendingRemoval;
    std::vector<PendingReplace> pendingReplace;
};

inline constexpr std::uint64_t kMaxRecordBytes = 5 * 1024 * 1024;

// A file name that may be installed, recorded or deleted by the browser: no path separators, no
// characters Windows rejects, no control characters, not "." or "..", ending in ".ba2" (any case),
// not starting with "SeventySix" (the game's own archives, any case).
[[nodiscard]] bool isRecordableArchiveName(std::string_view name) noexcept;

// The relative paths of a pending replace for an archive name.
[[nodiscard]] PendingReplace makePendingReplace(std::string_view archiveName);
// The archive name of a pending replace whose paths have exactly the form makePendingReplace()
// writes; an empty string for any other value.
[[nodiscard]] std::string pendingReplaceName(const PendingReplace& replace);

struct InstallRecordParse final {
    InstallRecord record;
    // Not empty when the text is not a JSON object of format version 1.
    std::string error;
    // How many entries were left out because they were malformed or not safe to act on.
    int skippedEntries{};
    // True when loadInstallRecord() could not read an existing file. The file was not renamed, so the
    // caller must not write a new record over it.
    bool unreadable{};
};

[[nodiscard]] InstallRecordParse parseInstallRecord(std::string_view json);
[[nodiscard]] std::string writeInstallRecord(const InstallRecord& record);

// The mod's entry, or null.
[[nodiscard]] InstalledMod* findInstalled(InstallRecord& record, std::int64_t modId) noexcept;
[[nodiscard]] const InstalledMod* findInstalled(const InstallRecord& record, std::int64_t modId) noexcept;
// Compares without case (ASCII).
[[nodiscard]] bool equalsArchiveName(std::string_view a, std::string_view b) noexcept;
[[nodiscard]] bool containsArchive(const std::vector<std::string>& archives, std::string_view name) noexcept;

// The ID of the other installed mod or pending removal that holds the archive name, or 0.
[[nodiscard]] std::int64_t findArchiveOwner(
    const InstallRecord& record, std::string_view name, std::int64_t exceptModId) noexcept;

// The JSON for ModBrowser.swf setInstallState():
// {"installed":[{"modId":287,"fileId":1,"version":"0.0.116","archives":["SFE - Main.ba2"],
// "pendingRestart":true,"updateAvailable":false}],"pendingRemoval":[4389]}
// pendingRemoval lists the mods with pending removals that are not installed again.
[[nodiscard]] std::string writeInstallStateJson(
    const InstallRecord& record, const std::set<std::int64_t>& updateAvailable);

// The mod IDs of the installed mods followed by the mods that wait for removal, each once, in
// record order.
[[nodiscard]] std::vector<std::int64_t> listRecordedModIds(const InstallRecord& record);

// Reads the record file. A missing file gives an empty record without an error. A file that cannot
// be parsed (or is larger than kMaxRecordBytes) is renamed to "<path>.bad" and an empty record is returned
// with `error` set. A read that keeps failing after a few tries (for example a sharing violation) also
// gives an empty record with `error` set, but the file is left where it is. Entries that are not safe to
// act on are left out and counted in `skippedEntries`.
[[nodiscard]] InstallRecordParse loadInstallRecord(const std::wstring& path);

// Creates the folder if needed and writes the record through a temporary file. Fails when the text is
// larger than kMaxRecordBytes.
[[nodiscard]] bool saveInstallRecord(
    const std::wstring& directory, const std::wstring& path, const InstallRecord& record);

}
