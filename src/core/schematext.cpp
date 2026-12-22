#include "core/schematext.h"

#include "core/characters.h"

namespace hyprconfig::core::schema {

namespace {

using detail::forEachCodePoint;
using detail::isControl;
using detail::isDigit;
using detail::isLetter;

std::size_t maxLength(TextKind kind)
{
    switch (kind) {
    case TextKind::Title:
        return kMaxTitleLength;
    case TextKind::Description:
        return kMaxDescriptionLength;
    case TextKind::SearchWord:
        return kMaxSearchWordLength;
    }
    return 0; // Only reached for a value outside the enum.
}

constexpr bool isBidiControl(char32_t c)
{
    return (c >= 0x202A && c <= 0x202E) || (c >= 0x2066 && c <= 0x2069);
}

// The checks below look at bytes. Every character they look for is ASCII, and in UTF-8 an ASCII
// byte is never part of another character.

bool hasLink(std::string_view text)
{
    constexpr std::string_view scheme = "://";
    for (std::size_t at = text.find(scheme); at != std::string_view::npos;
         at = text.find(scheme, at + 1)) {
        if (at > 0 && isLetter(text[at - 1])) {
            return true;
        }
    }
    constexpr std::string_view www = "www.";
    for (std::size_t at = text.find(www); at != std::string_view::npos;
         at = text.find(www, at + 1)) {
        if (at == 0 || (!isLetter(text[at - 1]) && !isDigit(text[at - 1]))) {
            return true;
        }
    }
    return false;
}

bool hasMarkup(std::string_view text)
{
    for (std::size_t at = text.find('<'); at != std::string_view::npos;
         at = text.find('<', at + 1)) {
        if (at + 1 == text.size()) {
            return false;
        }
        const char next = text[at + 1];
        if (isLetter(next) || next == '/' || next == '!' || next == '?') {
            return true;
        }
    }
    return false;
}

} // namespace

std::optional<TextProblem> checkText(std::string_view text, TextKind kind)
{
    std::size_t length = 0;
    bool control = false;
    bool bidi = false;
    const bool utf8 = forEachCodePoint(text, [&](char32_t c) {
        ++length;
        control = control || (isControl(c) && (c != U'\n' || kind != TextKind::Description));
        bidi = bidi || isBidiControl(c);
    });
    if (!utf8) {
        return TextProblem::NotUtf8;
    }
    if (length > maxLength(kind)) {
        return TextProblem::TooLong;
    }
    if (control) {
        return TextProblem::ControlCharacter;
    }
    if (hasLink(text)) {
        return TextProblem::Link;
    }
    if (hasMarkup(text)) {
        return TextProblem::Markup;
    }
    if (bidi) {
        return TextProblem::BidiControl;
    }
    return std::nullopt;
}

} // namespace hyprconfig::core::schema
