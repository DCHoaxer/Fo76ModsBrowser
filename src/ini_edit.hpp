#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace fallout76::modBrowser {

// Editing of the sResourceArchive2List line in the [Archive] section of Fallout76Custom.ini.
//
// The text functions work on bytes and change only that one line. Every other line, comments,
// blank lines and the line endings stay as they are. Section and key names are compared without
// case; archive names are compared without case (ASCII letters only) after trimming spaces and tabs.
// If the section or the key appears twice, the first one is used.

inline constexpr char kArchiveSection[] = "Archive";
inline constexpr char kArchiveListKey[] = "sResourceArchive2List";

struct IniTextEdit final {
    std::string text;
    // The names that were added or removed, in the order given.
    std::vector<std::string> changed;
};

// The comma-separated entries of the list, trimmed and without empty entries. Empty when the
// section or the key is missing.
[[nodiscard]] std::vector<std::string> readArchiveList(std::string_view text);

// Appends ", <name>" to the list for each name that is not listed yet (a trailing comma is
// followed by a space only). Creates the key at the end of the [Archive] section, or the section
// at the end of the text, when missing. New lines use the line ending the text uses most
// (CRLF when it has none).
[[nodiscard]] IniTextEdit addArchiveEntries(std::string_view text, const std::vector<std::string>& names);

// Removes the entries that match the names. The key stays even when its list becomes empty.
[[nodiscard]] IniTextEdit removeArchiveEntries(std::string_view text, const std::vector<std::string>& names);

struct IniFileUpdate final {
    // Empty when the file was updated or needed no change.
    std::string error;
    std::vector<std::string> added;
    std::vector<std::string> removed;
};

// Reads the INI file (a missing file counts as empty), removes the names in `remove`, adds the
// names in `add` (UTF-8) and writes the result through a temporary file. The first time a change
// is written to an existing file, the original is copied to backupPath (if that file does not
// exist yet). A UTF-16 file (byte order mark FF FE or FE FF) is refused with an error. Names are
// written as UTF-8 when the file starts with a UTF-8 byte order mark or already holds non-ASCII UTF-8
// text, and in the ANSI code page otherwise (an ASCII-only or new file included); a name the code page
// cannot hold is an error. Names that are ASCII are written the same way in every case. Nothing is
// written when the text does not change.
[[nodiscard]] IniFileUpdate updateArchiveListFile(const std::wstring& iniPath,
    const std::wstring& backupPath, const std::vector<std::string>& add,
    const std::vector<std::string>& remove);

}
