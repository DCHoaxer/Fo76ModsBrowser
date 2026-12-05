#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace fallout76::modBrowser {

// One piece of a mod description after the BBCode has been reduced to plain text.
struct DescriptionBlock final {
    enum class Type {
        Heading,
        Paragraph,
        List,
    };

    Type type{Type::Paragraph};
    // Heading and Paragraph text. A paragraph keeps one "\n" between its lines.
    std::string text;
    // List only: one entry per item.
    std::vector<std::string> items;

    [[nodiscard]] bool operator==(const DescriptionBlock&) const noexcept = default;
};

// The text length at which convertDescription() stops, counted in characters
// (UTF-8 code points) of all headings, paragraphs and list items together.
inline constexpr std::size_t kMaxDescriptionCharacters = 20'000;

// Converts the description field of a Nexus Mods mod (BBCode with "<br />" line
// breaks and HTML entities) to plain text blocks.
//
// - "<br />", "<br>" and newlines end a line. A newline next to a "<br />" is
//   part of it and does not end a second line. Blank lines split paragraphs.
// - A line whose text is all inside [size=5] or larger, [heading] or [h1]-[h3]
//   becomes a heading. So does a line whose text is all inside [b] and is at
//   most 100 characters long.
// - [list], [list=1], [*] and [/list] make list blocks; nested lists are flattened.
// - [img], [youtube] and [video] are removed together with their content when
//   they are closed. Every other known tag is removed and its content is kept.
//   Text in square brackets that is not a known tag stays as written.
// - Named entities for common characters and numeric entities (&#NN; and &#xNN;)
//   are decoded to UTF-8 after the tags are read. Spaces, tabs and no-break
//   spaces collapse to one space.
// - Empty blocks are dropped. The last block is cut with "..." at maxCharacters.
[[nodiscard]] std::vector<DescriptionBlock> convertDescription(
    std::string_view bbcode, std::size_t maxCharacters = kMaxDescriptionCharacters);

// Decodes &name;, &#NN; and &#xNN; to UTF-8. Unknown names and invalid numbers stay as written.
[[nodiscard]] std::string decodeHtmlEntities(std::string_view text);

}
