#include "core/commandtext.h"

#include "core/characters.h"

#include <algorithm>
#include <array>
#include <QChar>

namespace hyprconfig::core::schema {

namespace {

struct Range
{
    char32_t first;
    char32_t last;
};

// Letters, marks and symbols for Unicode, but nothing on the screen: fillers, joiners, variation
// selectors and blanks. Sorted.
constexpr auto kBlank = std::to_array<Range>({
    {.first = 0x034F, .last = 0x034F},
    {.first = 0x115F, .last = 0x1160},
    {.first = 0x17B4, .last = 0x17B5},
    {.first = 0x180B, .last = 0x180F},
    {.first = 0x2800, .last = 0x2800},
    {.first = 0x3164, .last = 0x3164},
    {.first = 0xFE00, .last = 0xFE0F},
    {.first = 0xFFA0, .last = 0xFFA0},
    {.first = 0xFFFC, .last = 0xFFFC},
    {.first = 0x13441, .last = 0x13442},
    {.first = 0x16FE4, .last = 0x16FE4},
    {.first = 0x1D159, .last = 0x1D159},
    {.first = 0xE0100, .last = 0xE01EF},
});

} // namespace

bool showsOnScreen(char32_t codePoint)
{
    if (codePoint == U' ') {
        return true;
    }
    switch (QChar::category(codePoint)) {
    case QChar::Separator_Space:
    case QChar::Separator_Line:
    case QChar::Separator_Paragraph:
    case QChar::Other_Control:
    case QChar::Other_Format:
    case QChar::Other_Surrogate:
    case QChar::Other_PrivateUse:
    case QChar::Other_NotAssigned:
        return false;
    default:
        break;
    }
    return std::ranges::none_of(kBlank, [codePoint](const Range &range) {
        return codePoint >= range.first && codePoint <= range.last;
    });
}

bool isCommandForm(std::string_view text)
{
    std::size_t length = 0;
    const bool utf8 = detail::forEachCodePoint(text, [&length](char32_t) { ++length; });
    return utf8 && length > 0 && length <= kMaxCommandLength && text.front() != ' ' &&
           text.back() != ' ' && text.front() != '[';
}

bool isCommand(std::string_view text)
{
    bool shows = true;
    const bool utf8 = detail::forEachCodePoint(
        text, [&shows](char32_t codePoint) { shows = shows && showsOnScreen(codePoint); });
    return utf8 && shows && isCommandForm(text);
}

} // namespace hyprconfig::core::schema
