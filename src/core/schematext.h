#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

// The rules for the texts of a schema (docs/contracts/schema-format.md §10): titles, descriptions,
// enum labels, search words, `$comment` and the like. They are plain text, never markup, and hold
// no link. The UI shows them as plain text in any case; this is the second barrier.
//
// Every reader of a schema file checks its texts with checkText() while it reads them, so a text
// that was read is a text that passed. Values and defaults are not texts: they are the target's
// data and may hold markup, links or commands (§13, rule 2).
namespace hyprconfig::core::schema {

// §10 and §13: the longest texts, in code points.
inline constexpr std::size_t kMaxTitleLength = 80;
inline constexpr std::size_t kMaxDescriptionLength = 1000;
inline constexpr std::size_t kMaxSearchWordLength = 32;

// §13: the most search words an option has, in each language.
inline constexpr std::size_t kMaxSearchWords = 16;

enum class TextKind : std::uint8_t
{
    Title,       // a title or an enum label
    Description, // a description, a deprecation message, a migration note or a `$comment`: the
                 // only texts that may hold a newline
    SearchWord,  // one of the `x-keywords`
};

// What is wrong with a text.
enum class TextProblem : std::uint8_t
{
    NotUtf8,
    TooLong,
    ControlCharacter, // any (§2), except a newline in a Description
    Link,             // `://` right after an ASCII letter, or `www.` at the start or right after a
                      // character that is not an ASCII letter or digit
    Markup,           // `<` followed by an ASCII letter, `/`, `!` or `?`
    BidiControl,      // U+202A to U+202E or U+2066 to U+2069, which reorder what is shown
};

// The first problem of `text`, in the order of TextProblem, or nothing when it is a valid text.
// Accepts any bytes and never allocates.
[[nodiscard]] std::optional<TextProblem> checkText(std::string_view text, TextKind kind);

} // namespace hyprconfig::core::schema
