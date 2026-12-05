#include "description_blocks.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <iterator>
#include <utility>

namespace fallout76::modBrowser {
namespace {

// A bold-only line is a heading only when it is short; a bold sentence is still a sentence.
constexpr std::size_t kMaxBoldHeadingCharacters = 100;
// Tags longer than this are text in square brackets, not BBCode.
constexpr std::size_t kMaxTagLength = 300;
constexpr int kMinHeadingSize = 5;

struct NamedEntity final {
    std::string_view name;
    std::uint32_t codePoint;
};

constexpr NamedEntity kNamedEntities[]{
    {"amp", '&'}, {"lt", '<'}, {"gt", '>'}, {"quot", '"'}, {"apos", '\''},
    {"nbsp", 0x00A0}, {"hellip", 0x2026}, {"ndash", 0x2013}, {"mdash", 0x2014},
    {"lsquo", 0x2018}, {"rsquo", 0x2019}, {"ldquo", 0x201C}, {"rdquo", 0x201D},
    {"bull", 0x2022}, {"middot", 0x00B7}, {"copy", 0x00A9}, {"reg", 0x00AE},
    {"trade", 0x2122}, {"deg", 0x00B0}, {"times", 0x00D7}, {"plusmn", 0x00B1},
    {"laquo", 0x00AB}, {"raquo", 0x00BB}, {"euro", 0x20AC}, {"pound", 0x00A3},
    {"larr", 0x2190}, {"rarr", 0x2192},
};

constexpr std::string_view kKnownTags[]{
    "b", "i", "u", "s", "strike", "del", "size", "color", "font", "center", "left", "right",
    "justify", "align", "quote", "code", "pre", "url", "email", "img", "youtube", "video",
    "spoiler", "list", "*", "heading", "h1", "h2", "h3", "line", "hr", "table", "tr", "td", "th",
    "sup", "sub", "indent", "attachment",
};

// The tags whose content is dropped together with the tag, when the tag is closed.
constexpr std::string_view kContentTags[]{"img", "youtube", "video"};

char lowerAscii(char c) noexcept
{
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
}

std::string lowerText(std::string_view text)
{
    std::string lowered{text};
    for (char& c : lowered)
        c = lowerAscii(c);
    return lowered;
}

template <std::size_t N>
bool contains(const std::string_view (&names)[N], std::string_view name) noexcept
{
    return std::find(std::begin(names), std::end(names), name) != std::end(names);
}

void appendUtf8(std::string& output, std::uint32_t codePoint)
{
    if (codePoint < 0x80) {
        output += static_cast<char>(codePoint);
    } else if (codePoint < 0x800) {
        output += static_cast<char>(0xC0 | (codePoint >> 6));
        output += static_cast<char>(0x80 | (codePoint & 0x3F));
    } else if (codePoint < 0x10000) {
        output += static_cast<char>(0xE0 | (codePoint >> 12));
        output += static_cast<char>(0x80 | ((codePoint >> 6) & 0x3F));
        output += static_cast<char>(0x80 | (codePoint & 0x3F));
    } else {
        output += static_cast<char>(0xF0 | (codePoint >> 18));
        output += static_cast<char>(0x80 | ((codePoint >> 12) & 0x3F));
        output += static_cast<char>(0x80 | ((codePoint >> 6) & 0x3F));
        output += static_cast<char>(0x80 | (codePoint & 0x3F));
    }
}

bool isAsciiSpace(char c) noexcept
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\v' || c == '\f';
}

// Length in bytes of the whitespace character at the start of text, or 0.
std::size_t whitespaceLength(std::string_view text) noexcept
{
    if (text.empty())
        return 0;
    if (isAsciiSpace(text.front()))
        return 1;
    if (text.size() >= 2 && static_cast<unsigned char>(text[0]) == 0xC2 &&
        static_cast<unsigned char>(text[1]) == 0xA0)
        return 2;
    return 0;
}

// Spaces, tabs, line breaks and no-break spaces become single spaces; the ends are trimmed.
// Zero-width spaces and byte order marks, which editors leave in descriptions, are removed.
std::string collapseWhitespace(std::string_view text)
{
    std::string output;
    bool pendingSpace = false;
    for (std::size_t i = 0; i < text.size();) {
        if (text.substr(i, 3) == "\xEF\xBB\xBF" || text.substr(i, 3) == "\xE2\x80\x8B") {
            i += 3;
            continue;
        }
        const std::size_t length = whitespaceLength(text.substr(i));
        if (length != 0) {
            pendingSpace = !output.empty();
            i += length;
            continue;
        }
        if (pendingSpace)
            output += ' ';
        pendingSpace = false;
        output += text[i++];
    }
    return output;
}

std::size_t countCharacters(std::string_view text) noexcept
{
    std::size_t count = 0;
    for (const char c : text)
        if ((static_cast<unsigned char>(c) & 0xC0) != 0x80)
            ++count;
    return count;
}

// The first `characters` code points of text.
std::string_view firstCharacters(std::string_view text, std::size_t characters) noexcept
{
    std::size_t seen = 0;
    for (std::size_t i = 0; i < text.size(); ++i) {
        if ((static_cast<unsigned char>(text[i]) & 0xC0) == 0x80)
            continue;
        if (seen == characters)
            return text.substr(0, i);
        ++seen;
    }
    return text;
}

// Matches "<br>", "<br/>" and "<br />" (any case) at the start of text.
// Returns the length of the tag, or 0.
std::size_t matchLineBreakTag(std::string_view text) noexcept
{
    if (text.size() < 4 || text[0] != '<' || lowerAscii(text[1]) != 'b' || lowerAscii(text[2]) != 'r')
        return 0;
    std::size_t i = 3;
    while (i < text.size() && text[i] == ' ')
        ++i;
    if (i < text.size() && text[i] == '/')
        ++i;
    return i < text.size() && text[i] == '>' ? i + 1 : 0;
}

struct Tag final {
    std::string name;
    std::string value;
    bool closing{};
    // Offset just after the closing bracket.
    std::size_t end{};
};

// Reads "[name]", "[name=value]", "[name value]" or "[/name]" at text[start]. Only
// the tags in kKnownTags count; anything else in brackets stays text.
bool readTag(std::string_view text, std::size_t start, Tag& tag)
{
    const std::size_t limit = std::min(text.size(), start + kMaxTagLength);
    std::size_t close = start + 1;
    while (close < limit && text[close] != ']' && text[close] != '[')
        ++close;
    if (close >= limit || text[close] != ']')
        return false;

    std::string_view inner = text.substr(start + 1, close - start - 1);
    tag.closing = !inner.empty() && inner.front() == '/';
    if (tag.closing)
        inner.remove_prefix(1);
    std::size_t nameLength = 0;
    while (nameLength < inner.size() &&
        (inner[nameLength] == '*' || (inner[nameLength] >= '0' && inner[nameLength] <= '9') ||
            (lowerAscii(inner[nameLength]) >= 'a' && lowerAscii(inner[nameLength]) <= 'z')))
        ++nameLength;
    tag.name = lowerText(inner.substr(0, nameLength));
    if (!contains(kKnownTags, tag.name))
        return false;
    std::string_view rest = inner.substr(nameLength);
    if (tag.closing && !rest.empty())
        return false;
    if (!rest.empty() && rest.front() != '=' && rest.front() != ' ')
        return false;
    if (!rest.empty())
        rest.remove_prefix(1);
    tag.value.assign(rest);
    tag.end = close + 1;
    return true;
}

// True when text equals lowered (which is lower case) without regard to ASCII case.
bool equalsLowered(std::string_view text, std::string_view lowered) noexcept
{
    if (text.size() != lowered.size())
        return false;
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (lowerAscii(text[i]) != lowered[i])
            return false;
    }
    return true;
}

// Offset of the "[/name]" that follows `from`, or npos.
std::size_t findClosingTag(std::string_view text, std::size_t from, std::string_view name)
{
    const std::string closing = "[/" + std::string{name} + "]";
    for (std::size_t i = text.find('[', from); i != std::string_view::npos; i = text.find('[', i + 1)) {
        if (i + closing.size() > text.size())
            return std::string_view::npos;
        if (equalsLowered(text.substr(i, closing.size()), closing))
            return i;
    }
    return std::string_view::npos;
}

// Turns the text into blocks, one line at a time.
class Converter final {
public:
    explicit Converter(std::size_t maxCharacters) : maxCharacters_(maxCharacters) {}

    void convert(std::string_view text);
    std::vector<DescriptionBlock> takeBlocks() { return std::move(blocks_); }

private:
    struct Run final {
        std::string text;
        bool heading{};
        bool bold{};
    };

    void addText(std::string_view raw);
    void endLine();
    void applyTag(const Tag& tag);
    void startList();
    void endList();
    void closeItem();
    void flushParagraph();
    void addBlock(DescriptionBlock block);
    [[nodiscard]] bool isHeadingStyle() const noexcept;

    const std::size_t maxCharacters_;
    std::size_t characters_{};
    bool full_{};

    std::vector<DescriptionBlock> blocks_;
    std::vector<Run> runs_;
    std::vector<std::string> paragraphLines_;
    std::vector<int> sizes_;
    int boldDepth_{};
    int headingDepth_{};
    int listDepth_{};
    std::vector<std::string> listItems_;
    std::string item_;
};

bool Converter::isHeadingStyle() const noexcept
{
    return headingDepth_ > 0 || (!sizes_.empty() && sizes_.back() >= kMinHeadingSize);
}

void Converter::convert(std::string_view text)
{
    std::string raw;
    // The newline of "\n<br />" is part of the break. prevWasBreakTag covers "<br />\n".
    bool prevWasBreakTag = false;
    const auto flushRaw = [&] {
        addText(raw);
        raw.clear();
    };

    // Names of content tags that have no closing tag after some offset, so none after any later offset
    // either. Without it every unclosed [img] would scan the rest of the text again.
    std::vector<std::string> unclosedTags;

    for (std::size_t i = 0; i < text.size() && !full_;) {
        const char c = text[i];
        if (c == '<') {
            if (const std::size_t length = matchLineBreakTag(text.substr(i)); length != 0) {
                flushRaw();
                endLine();
                i += length;
                prevWasBreakTag = true;
                continue;
            }
        } else if (c == '\r' || c == '\n') {
            std::size_t next = i + 1;
            if (c == '\r' && next < text.size() && text[next] == '\n')
                ++next;
            const bool nextIsBreakTag = matchLineBreakTag(text.substr(next)) != 0;
            if (!prevWasBreakTag && !nextIsBreakTag) {
                flushRaw();
                endLine();
            }
            prevWasBreakTag = false;
            i = next;
            continue;
        } else if (c == '[') {
            Tag tag;
            if (readTag(text, i, tag)) {
                flushRaw();
                std::size_t resume = tag.end;
                if (!tag.closing && contains(kContentTags, tag.name) &&
                    std::find(unclosedTags.begin(), unclosedTags.end(), tag.name) == unclosedTags.end()) {
                    const std::size_t close = findClosingTag(text, tag.end, tag.name);
                    if (close != std::string_view::npos)
                        resume = close + tag.name.size() + 3;
                    else
                        unclosedTags.push_back(tag.name);
                }
                if (resume == tag.end)
                    applyTag(tag);
                i = resume;
                prevWasBreakTag = false;
                continue;
            }
        }
        raw += c;
        ++i;
        prevWasBreakTag = false;
    }
    flushRaw();
    endLine();
    while (listDepth_ > 0)
        endList();
    flushParagraph();
}

void Converter::addText(std::string_view raw)
{
    if (raw.empty())
        return;
    runs_.push_back(Run{decodeHtmlEntities(raw), isHeadingStyle(), boldDepth_ > 0});
}

void Converter::endLine()
{
    std::string line;
    bool hasText = false;
    bool allHeading = true;
    bool allBold = true;
    for (const Run& run : runs_) {
        line += run.text;
        const std::string trimmed = collapseWhitespace(run.text);
        if (trimmed.empty())
            continue;
        hasText = true;
        allHeading = allHeading && run.heading;
        allBold = allBold && run.bold;
    }
    runs_.clear();

    if (!hasText) {
        if (listDepth_ == 0)
            flushParagraph();
        return;
    }
    line = collapseWhitespace(line);
    if (listDepth_ > 0) {
        if (!item_.empty())
            item_ += ' ';
        item_ += line;
    } else if (allHeading || (allBold && countCharacters(line) <= kMaxBoldHeadingCharacters)) {
        flushParagraph();
        DescriptionBlock block;
        block.type = DescriptionBlock::Type::Heading;
        block.text = std::move(line);
        addBlock(std::move(block));
    } else {
        paragraphLines_.push_back(std::move(line));
    }
}

void Converter::applyTag(const Tag& tag)
{
    const std::string& name = tag.name;
    if (name == "size") {
        if (tag.closing) {
            if (!sizes_.empty())
                sizes_.pop_back();
        } else {
            sizes_.push_back(static_cast<int>(std::strtol(tag.value.c_str(), nullptr, 10)));
        }
    } else if (name == "b") {
        boldDepth_ = std::max(0, boldDepth_ + (tag.closing ? -1 : 1));
    } else if (name == "heading" || name == "h1" || name == "h2" || name == "h3") {
        headingDepth_ = std::max(0, headingDepth_ + (tag.closing ? -1 : 1));
    } else if (name == "list") {
        // A closing tag without an open list is dropped without ending the line.
        if (tag.closing && listDepth_ == 0)
            return;
        endLine();
        if (tag.closing)
            endList();
        else
            startList();
    } else if (name == "*") {
        if (!tag.closing && listDepth_ > 0) {
            endLine();
            closeItem();
        }
    } else if (name == "line" || name == "hr") {
        endLine();
        if (listDepth_ == 0)
            flushParagraph();
    } else if (name == "tr" && tag.closing) {
        endLine();
    } else if ((name == "td" || name == "th") && tag.closing) {
        addText(" ");
    }
}

void Converter::startList()
{
    if (listDepth_ == 0)
        flushParagraph();
    ++listDepth_;
}

void Converter::endList()
{
    if (listDepth_ == 0)
        return;
    --listDepth_;
    closeItem();
    if (listDepth_ != 0 || listItems_.empty())
        return;
    DescriptionBlock block;
    block.type = DescriptionBlock::Type::List;
    block.items = std::move(listItems_);
    listItems_.clear();
    addBlock(std::move(block));
}

void Converter::closeItem()
{
    if (!item_.empty())
        listItems_.push_back(std::move(item_));
    item_.clear();
}

void Converter::flushParagraph()
{
    if (paragraphLines_.empty())
        return;
    DescriptionBlock block;
    for (const std::string& line : paragraphLines_) {
        if (!block.text.empty())
            block.text += '\n';
        block.text += line;
    }
    paragraphLines_.clear();
    addBlock(std::move(block));
}

void Converter::addBlock(DescriptionBlock block)
{
    if (full_)
        return;
    const auto fit = [&](std::string& text) {
        const std::size_t length = countCharacters(text);
        const std::size_t room = maxCharacters_ - characters_;
        if (length <= room) {
            characters_ += length;
            return true;
        }
        text = std::string{firstCharacters(text, room)};
        while (!text.empty() && text.back() == ' ')
            text.pop_back();
        text += "...";
        characters_ = maxCharacters_;
        full_ = true;
        return false;
    };

    if (block.type == DescriptionBlock::Type::List) {
        std::vector<std::string> kept;
        for (std::string& itemText : block.items) {
            const bool whole = fit(itemText);
            if (!itemText.empty() && itemText != "...")
                kept.push_back(std::move(itemText));
            if (!whole)
                break;
        }
        block.items = std::move(kept);
        if (block.items.empty())
            return;
    } else {
        const bool whole = fit(block.text);
        if (!whole && block.text == "...")
            return;
    }
    blocks_.push_back(std::move(block));
}

}

std::string decodeHtmlEntities(std::string_view text)
{
    std::string output;
    output.reserve(text.size());
    for (std::size_t i = 0; i < text.size();) {
        if (text[i] != '&') {
            output += text[i++];
            continue;
        }
        // Entities are at most 10 bytes long, so only the next 10 bytes are searched.
        const std::size_t window = text.substr(i + 1, 10).find(';');
        const std::size_t semicolon = window == std::string_view::npos ? window : i + 1 + window;
        if (semicolon == std::string_view::npos) {
            output += text[i++];
            continue;
        }
        const std::string_view name = text.substr(i + 1, semicolon - i - 1);
        std::uint32_t codePoint = 0;
        bool known = false;
        if (name.size() >= 2 && name[0] == '#') {
            const bool hex = name[1] == 'x' || name[1] == 'X';
            const std::string_view digits = name.substr(hex ? 2 : 1);
            std::uint64_t value = 0;
            bool valid = !digits.empty();
            for (const char d : digits) {
                int digit = -1;
                if (d >= '0' && d <= '9')
                    digit = d - '0';
                else if (hex && lowerAscii(d) >= 'a' && lowerAscii(d) <= 'f')
                    digit = lowerAscii(d) - 'a' + 10;
                if (digit < 0) {
                    valid = false;
                    break;
                }
                value = value * (hex ? 16 : 10) + static_cast<std::uint64_t>(digit);
            }
            known = valid && value != 0 && value <= 0x10FFFF && (value < 0xD800 || value > 0xDFFF);
            codePoint = static_cast<std::uint32_t>(value);
        } else {
            for (const NamedEntity& entity : kNamedEntities) {
                if (entity.name == name) {
                    codePoint = entity.codePoint;
                    known = true;
                    break;
                }
            }
        }
        if (!known) {
            output += text[i++];
            continue;
        }
        appendUtf8(output, codePoint);
        i = semicolon + 1;
    }
    return output;
}

std::vector<DescriptionBlock> convertDescription(std::string_view bbcode, std::size_t maxCharacters)
{
    Converter converter{maxCharacters};
    converter.convert(bbcode);
    return converter.takeBlocks();
}

}
