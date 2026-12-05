#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace fallout76::modBrowser {

enum class ArchiveFormat { Unknown, Zip, SevenZip, Rar };

struct ArchiveEntry {
    std::string path;  // UTF-8, as stored in the archive
    std::uint64_t size = 0;
    bool isDirectory = false;
};

struct ArchiveListing {
    ArchiveFormat format = ArchiveFormat::Unknown;
    std::vector<ArchiveEntry> entries;
    std::string error;  // empty when the archive was read
};

// Looks at the first bytes of the file, not at its extension. Unknown also
// covers a file that cannot be opened.
[[nodiscard]] ArchiveFormat detectArchiveFormat(const std::wstring& file);

// Reads the entry table. Encrypted entries are listed; the password error comes
// from extractArchiveFiles. A 7z or RAR archive with encrypted headers cannot be
// listed and returns "Archive is password protected". RAR symbolic links and
// hard links are left out of the listing.
[[nodiscard]] ArchiveListing listArchive(const std::wstring& file);

// The error text extractArchiveFiles() returns when the cancel flag stopped it.
inline constexpr char kExtractCancelled[] = "Extraction cancelled";

// Extracts the entries with these indexes (into listing.entries) to outDir, each
// under its base file name only; outDir is created if it is missing. Every file
// is written to "<name>.partial" first and renamed after all requested files
// were extracted. On any failure the partial and renamed files of this call are
// deleted. Extracted files get normal file attributes (UnRAR would otherwise
// copy a read-only attribute from the archive). Returns empty on success, else
// the error text; `written` gets the full paths written.
//
// `cancel` (may be null) is read while ZIP and RAR data is written and between
// the entries of a 7z archive. When it is set the call stops, deletes its files
// and returns kExtractCancelled.
//
// Memory: ZIP and RAR are streamed to disk. The 7z decoder (LZMA SDK) unpacks a
// whole solid block into one buffer, so a 7z archive needs as much memory as the
// largest solid block that holds a requested file (the sum of the unpacked sizes
// of all files in that block, not only the requested ones). A block larger than
// sevenZipUnpackLimit() is refused before anything is unpacked.
[[nodiscard]] std::string extractArchiveFiles(const std::wstring& file,
    const std::vector<std::size_t>& indexes, const std::wstring& outDir,
    std::vector<std::wstring>& written, const std::atomic<bool>* cancel = nullptr);

// The largest solid block extractArchiveFiles() unpacks into memory: 1 GiB or half of the
// available physical memory, whichever is smaller.
[[nodiscard]] std::uint64_t sevenZipUnpackLimit(std::uint64_t availablePhysicalBytes) noexcept;

struct Ba2Plan {
    std::vector<std::size_t> ba2Indexes;  // into listing.entries
    std::vector<std::string> ba2Names;    // base names, same order as ba2Indexes
    std::vector<std::string> skipped;     // paths of the other non-directory entries
    std::string error;
};

// Picks every *.ba2 entry (case-insensitive) at any depth. macOS AppleDouble junk (paths with a
// "__MACOSX" folder, base names starting with "._") is ignored: it is neither planned nor listed in
// `skipped`. The whole plan fails
// with an error, and ba2Indexes/ba2Names are empty, when a .ba2 entry has an
// unusable name (empty after taking the base name, path separators, a ".." path
// component, ':', characters Windows file names cannot hold, control characters),
// starts with "SeventySix" (the game's own archives) or has the same base name
// as another .ba2 entry (compared case-insensitively). An archive without .ba2
// entries gives an empty plan and no error.
[[nodiscard]] Ba2Plan planBa2Install(const ArchiveListing& listing);

}  // namespace fallout76::modBrowser
