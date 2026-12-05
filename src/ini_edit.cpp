#include "ini_edit.hpp"

#include "file_io.hpp"

#include <Windows.h>

#include <algorithm>

namespace fallout76::modBrowser {
namespace {

constexpr std::uint64_t kMaxIniBytes = 8 * 1024 * 1024;

char lowerAscii(char c) noexcept
{
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
}

bool equalsIgnoringCase(std::string_view a, std::string_view b) noexcept
{
    if (a.size() != b.size())
        return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (lowerAscii(a[i]) != lowerAscii(b[i]))
            return false;
    }
    return true;
}

bool isBlank(char c) noexcept
{
    return c == ' ' || c == '\t';
}

std::string_view trim(std::string_view text) noexcept
{
    while (!text.empty() && isBlank(text.front()))
        text.remove_prefix(1);
    while (!text.empty() && isBlank(text.back()))
        text.remove_suffix(1);
    return text;
}

struct Line final {
    // Offsets into the text. content is [start, contentEnd); the line ending is [contentEnd, end).
    std::size_t start{};
    std::size_t contentEnd{};
    std::size_t end{};
};

std::vector<Line> splitLines(std::string_view text)
{
    std::vector<Line> lines;
    std::size_t position = 0;
    while (position < text.size()) {
        Line line;
        line.start = position;
        const std::size_t newline = text.find('\n', position);
        if (newline == std::string_view::npos) {
            line.contentEnd = text.size();
            line.end = text.size();
        } else {
            line.end = newline + 1;
            line.contentEnd = newline > position && text[newline - 1] == '\r' ? newline - 1 : newline;
        }
        lines.push_back(line);
        position = line.end;
    }
    return lines;
}

std::string_view lineContent(std::string_view text, const Line& line, bool isFirst) noexcept
{
    std::size_t start = line.start;
    // A UTF-8 byte order mark belongs to the first line but is not part of its text.
    if (isFirst && text.substr(start, 3) == "\xEF\xBB\xBF")
        start += 3;
    return text.substr(start, line.contentEnd - start);
}

struct ArchiveListPosition final {
    bool sectionFound{};
    // The last line of the section that is not blank, the header included.
    std::size_t sectionLastLine{};
    bool keyFound{};
    std::size_t keyLine{};
    // Offset of the first character after '=' on the key line.
    std::size_t valueStart{};
    std::vector<Line> lines;
};

ArchiveListPosition findArchiveList(std::string_view text)
{
    ArchiveListPosition position;
    position.lines = splitLines(text);
    bool inSection = false;
    for (std::size_t i = 0; i < position.lines.size(); ++i) {
        const Line& line = position.lines[i];
        const std::string_view content = trim(lineContent(text, line, i == 0));
        if (content.empty())
            continue;
        if (content.front() == '[') {
            const std::size_t close = content.find(']');
            const bool isArchive =
                close != std::string_view::npos && equalsIgnoringCase(trim(content.substr(1, close - 1)), kArchiveSection);
            if (inSection)
                break;
            if (isArchive) {
                inSection = true;
                position.sectionFound = true;
                position.sectionLastLine = i;
            }
            continue;
        }
        if (!inSection)
            continue;
        position.sectionLastLine = i;
        if (position.keyFound || content.front() == ';' || content.front() == '#')
            continue;
        const std::string_view full = lineContent(text, line, i == 0);
        const std::size_t equals = full.find('=');
        if (equals == std::string_view::npos)
            continue;
        if (equalsIgnoringCase(trim(full.substr(0, equals)), kArchiveListKey)) {
            position.keyFound = true;
            position.keyLine = i;
            position.valueStart = static_cast<std::size_t>(full.data() - text.data()) + equals + 1;
        }
    }
    return position;
}

std::string_view valueOf(std::string_view text, const ArchiveListPosition& position)
{
    const Line& line = position.lines[position.keyLine];
    return text.substr(position.valueStart, line.contentEnd - position.valueStart);
}

std::vector<std::string_view> splitList(std::string_view value)
{
    std::vector<std::string_view> pieces;
    std::size_t start = 0;
    for (;;) {
        const std::size_t comma = value.find(',', start);
        if (comma == std::string_view::npos) {
            pieces.push_back(value.substr(start));
            break;
        }
        pieces.push_back(value.substr(start, comma - start));
        start = comma + 1;
    }
    return pieces;
}

bool listContains(const std::vector<std::string>& entries, std::string_view name)
{
    return std::any_of(entries.begin(), entries.end(),
        [&](const std::string& entry) { return equalsIgnoringCase(entry, trim(name)); });
}

std::string_view lineEnding(std::string_view text) noexcept
{
    std::size_t crlf = 0;
    std::size_t bareLf = 0;
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] != '\n')
            continue;
        if (i > 0 && text[i - 1] == '\r')
            ++crlf;
        else
            ++bareLf;
    }
    return bareLf > crlf ? "\n" : "\r\n";
}

std::string replaceRange(std::string_view text, std::size_t start, std::size_t end, std::string_view with)
{
    std::string result;
    result.reserve(text.size() + with.size());
    result.append(text.substr(0, start));
    result.append(with);
    result.append(text.substr(end));
    return result;
}

std::string joinNames(const std::vector<std::string>& names)
{
    std::string joined;
    for (const std::string& name : names) {
        if (!joined.empty())
            joined += ", ";
        joined += name;
    }
    return joined;
}

}

std::vector<std::string> readArchiveList(std::string_view text)
{
    std::vector<std::string> entries;
    const ArchiveListPosition position = findArchiveList(text);
    if (!position.keyFound)
        return entries;
    for (const std::string_view piece : splitList(valueOf(text, position))) {
        const std::string_view entry = trim(piece);
        if (!entry.empty())
            entries.emplace_back(entry);
    }
    return entries;
}

IniTextEdit addArchiveEntries(std::string_view text, const std::vector<std::string>& names)
{
    IniTextEdit edit;
    edit.text.assign(text);
    std::vector<std::string> listed = readArchiveList(text);
    for (const std::string& name : names) {
        if (listContains(listed, name))
            continue;
        listed.emplace_back(trim(name));
        edit.changed.push_back(name);
    }
    if (edit.changed.empty())
        return edit;

    const ArchiveListPosition position = findArchiveList(text);
    const std::string_view eol = lineEnding(text);
    if (position.keyFound) {
        std::string_view value = valueOf(text, position);
        while (!value.empty() && (isBlank(value.back())))
            value.remove_suffix(1);
        std::string newValue{value};
        for (const std::string& name : edit.changed) {
            if (trim(newValue).empty())
                newValue = std::string{trim(name)};
            else if (newValue.back() == ',')
                newValue += " " + std::string{trim(name)};
            else
                newValue += ", " + std::string{trim(name)};
        }
        const Line& line = position.lines[position.keyLine];
        edit.text = replaceRange(text, position.valueStart, line.contentEnd, newValue);
        return edit;
    }

    std::vector<std::string> trimmed;
    for (const std::string& name : edit.changed)
        trimmed.emplace_back(trim(name));
    const std::string keyLine = std::string{kArchiveListKey} + "=" + joinNames(trimmed);
    if (position.sectionFound) {
        const Line& last = position.lines[position.sectionLastLine];
        const bool hasEnding = last.end > last.contentEnd;
        const std::string insertion = hasEnding ? keyLine + std::string{eol}
                                                 : std::string{eol} + keyLine;
        edit.text = replaceRange(text, last.end, last.end, insertion);
        return edit;
    }
    std::string appended;
    if (!text.empty()) {
        if (text.back() != '\n')
            appended += eol;
        appended += eol;
    }
    appended += "[" + std::string{kArchiveSection} + "]" + std::string{eol} + keyLine + std::string{eol};
    edit.text.append(appended);
    return edit;
}

IniTextEdit removeArchiveEntries(std::string_view text, const std::vector<std::string>& names)
{
    IniTextEdit edit;
    edit.text.assign(text);
    const ArchiveListPosition position = findArchiveList(text);
    if (!position.keyFound)
        return edit;

    const std::string_view value = valueOf(text, position);
    std::size_t leadingBlanks = 0;
    while (leadingBlanks < value.size() && isBlank(value[leadingBlanks]))
        ++leadingBlanks;

    std::vector<std::string_view> kept;
    for (const std::string_view piece : splitList(value)) {
        const std::string_view entry = trim(piece);
        const auto match = std::find_if(names.begin(), names.end(),
            [&](const std::string& name) { return !entry.empty() && equalsIgnoringCase(entry, trim(name)); });
        if (match == names.end()) {
            kept.push_back(piece);
            continue;
        }
        if (!listContains(edit.changed, *match))
            edit.changed.push_back(*match);
    }
    if (edit.changed.empty())
        return edit;

    std::string joined;
    for (std::size_t i = 0; i < kept.size(); ++i) {
        if (i > 0)
            joined += ',';
        joined.append(kept[i]);
    }
    std::string newValue;
    if (!trim(joined).empty()) {
        std::string_view body{joined};
        while (!body.empty() && isBlank(body.front()))
            body.remove_prefix(1);
        newValue = std::string{value.substr(0, leadingBlanks)} + std::string{body};
    }
    const Line& line = position.lines[position.keyLine];
    edit.text = replaceRange(text, position.valueStart, line.contentEnd, newValue);
    return edit;
}

namespace {

bool isUtf16Text(const std::string& bytes) noexcept
{
    return bytes.size() >= 2 &&
        ((bytes[0] == '\xFF' && bytes[1] == '\xFE') || (bytes[0] == '\xFE' && bytes[1] == '\xFF'));
}

bool hasUtf8Bom(const std::string& bytes) noexcept
{
    return bytes.starts_with("\xEF\xBB\xBF");
}

bool isValidUtf8(const std::string& bytes)
{
    if (bytes.empty())
        return true;
    return MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, bytes.data(), static_cast<int>(bytes.size()),
               nullptr, 0) > 0;
}

// True when the file has a UTF-8 byte order mark or non-ASCII bytes that form valid UTF-8. A file that
// is only ASCII does not say which encoding its owner expects, so non-ASCII names go in as ANSI.
bool isUtf8Ini(const std::string& bytes)
{
    if (hasUtf8Bom(bytes))
        return true;
    const bool hasHighByte = std::any_of(bytes.begin(), bytes.end(),
        [](char c) { return static_cast<unsigned char>(c) >= 0x80; });
    return hasHighByte && isValidUtf8(bytes);
}

// Converts a UTF-8 name to the ANSI code page. Returns false when a character has no
// representation there.
bool toAnsi(const std::string& utf8, std::string& ansi)
{
    const std::wstring wide = toWide(utf8);
    if (wide.empty())
        return utf8.empty();
    // A UTF-8 ANSI code page (the Windows "use UTF-8" option) rejects WC_NO_BEST_FIT_CHARS and has no
    // default character, so every name converts.
    const bool codePageIsUtf8 = GetACP() == CP_UTF8;
    const DWORD flags = codePageIsUtf8 ? 0 : WC_NO_BEST_FIT_CHARS;
    BOOL usedDefault = FALSE;
    BOOL* usedDefaultPointer = codePageIsUtf8 ? nullptr : &usedDefault;
    const int size = WideCharToMultiByte(CP_ACP, flags, wide.data(), static_cast<int>(wide.size()), nullptr, 0,
        nullptr, usedDefaultPointer);
    if (size <= 0 || usedDefault)
        return false;
    ansi.assign(static_cast<std::size_t>(size), '\0');
    WideCharToMultiByte(CP_ACP, flags, wide.data(), static_cast<int>(wide.size()), ansi.data(), size, nullptr,
        usedDefaultPointer);
    return !usedDefault;
}

}

IniFileUpdate updateArchiveListFile(const std::wstring& iniPath, const std::wstring& backupPath,
    const std::vector<std::string>& add, const std::vector<std::string>& remove)
{
    IniFileUpdate update;
    if (iniPath.empty()) {
        update.error = "Could not find the Documents folder";
        return update;
    }
    std::string original;
    const bool existed = fileExists(iniPath);
    if (existed && !readFileBytes(iniPath, kMaxIniBytes, original)) {
        update.error = "Could not read Fallout76Custom.ini";
        return update;
    }

    // Editing the bytes of a UTF-16 file as 8-bit text would corrupt it.
    if (isUtf16Text(original)) {
        update.error = "Fallout76Custom.ini is saved as UTF-16 and cannot be edited; save it as UTF-8 or ANSI";
        return update;
    }

    // Names in the encoding of the file; the lists in `update` keep the UTF-8 names.
    const bool utf8 = isUtf8Ini(original);
    const auto encode = [&](const std::vector<std::string>& names, std::vector<std::string>& encoded) {
        for (const std::string& name : names) {
            std::string converted = name;
            if (!utf8 && !toAnsi(name, converted)) {
                update.error = "The archive name \"" + name + "\" cannot be written to Fallout76Custom.ini, "
                    "which is not UTF-8 and has no such character in its code page";
                return false;
            }
            encoded.push_back(std::move(converted));
        }
        return true;
    };
    std::vector<std::string> encodedAdd;
    std::vector<std::string> encodedRemove;
    if (!encode(add, encodedAdd) || !encode(remove, encodedRemove))
        return update;

    const IniTextEdit removed = removeArchiveEntries(original, encodedRemove);
    const IniTextEdit added = addArchiveEntries(removed.text, encodedAdd);
    const auto mapToPlainNames = [&](const std::vector<std::string>& changed,
                                 const std::vector<std::string>& encoded, const std::vector<std::string>& plain,
                                 std::vector<std::string>& out) {
        for (const std::string& name : changed) {
            const auto found = std::find_if(encoded.begin(), encoded.end(),
                [&](const std::string& candidate) { return equalsIgnoringCase(candidate, name); });
            out.push_back(plain[static_cast<std::size_t>(found - encoded.begin())]);
        }
    };
    mapToPlainNames(removed.changed, encodedRemove, remove, update.removed);
    mapToPlainNames(added.changed, encodedAdd, add, update.added);
    if (update.removed.empty() && update.added.empty())
        return update;

    if (existed && !backupPath.empty() && !fileExists(backupPath) &&
        CopyFileW(iniPath.c_str(), backupPath.c_str(), TRUE) == 0) {
        update.error = "Could not copy Fallout76Custom.ini to its backup";
        update.added.clear();
        update.removed.clear();
        return update;
    }
    if (!existed) {
        const std::size_t separator = iniPath.find_last_of(L'\\');
        if (separator != std::wstring::npos && !createDirectories(iniPath.substr(0, separator))) {
            update.error = "Could not create the folder of Fallout76Custom.ini";
            update.added.clear();
            update.removed.clear();
            return update;
        }
    }
    if (!writeFileViaTemp(iniPath, added.text)) {
        update.error = "Could not write Fallout76Custom.ini";
        update.added.clear();
        update.removed.clear();
    }
    return update;
}

}
