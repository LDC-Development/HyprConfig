#pragma once

#include <cstddef>
#include <string_view>

// Internal to the core's checks of names, values and texts: what an ASCII letter, a digit, a code
// point and a control character are. Written by hand, on bytes, so the answers never depend on the
// locale: a byte outside ASCII is never a letter here. Not part of the core's interface.
namespace hyprconfig::core::schema::detail {

constexpr bool isLower(char c)
{
    return c >= 'a' && c <= 'z';
}

constexpr bool isUpper(char c)
{
    return c >= 'A' && c <= 'Z';
}

constexpr bool isLetter(char c)
{
    return isLower(c) || isUpper(c);
}

constexpr bool isDigit(char c)
{
    return c >= '0' && c <= '9';
}

constexpr bool inRange(unsigned char byte, unsigned char low, unsigned char high)
{
    return byte >= low && byte <= high;
}

// Calls `visit(codePoint)` for each code point of `text` in order. Returns false, at the first
// problem, when `text` is not strict UTF-8 (RFC 3629): no overlong form, no surrogate, nothing
// above U+10FFFF, no cut sequence.
template <typename Visit> bool forEachCodePoint(std::string_view text, Visit visit)
{
    std::size_t i = 0;
    while (i < text.size()) {
        const auto lead = static_cast<unsigned char>(text[i]);
        std::size_t length = 0;
        unsigned char secondLow = 0x80;
        unsigned char secondHigh = 0xBF;
        char32_t codePoint = 0;
        if (lead < 0x80) {
            length = 1;
            codePoint = lead;
        } else if (inRange(lead, 0xC2, 0xDF)) {
            length = 2;
            codePoint = lead & 0x1FU;
        } else if (inRange(lead, 0xE0, 0xEF)) {
            length = 3;
            codePoint = lead & 0x0FU;
            if (lead == 0xE0) {
                secondLow = 0xA0; // no overlong form
            } else if (lead == 0xED) {
                secondHigh = 0x9F; // no surrogate
            }
        } else if (inRange(lead, 0xF0, 0xF4)) {
            length = 4;
            codePoint = lead & 0x07U;
            if (lead == 0xF0) {
                secondLow = 0x90; // no overlong form
            } else if (lead == 0xF4) {
                secondHigh = 0x8F; // nothing above U+10FFFF
            }
        } else {
            return false; // a continuation byte, 0xC0, 0xC1 or 0xF5-0xFF
        }
        if (text.size() - i < length) {
            return false;
        }
        for (std::size_t k = 1; k < length; ++k) {
            const auto byte = static_cast<unsigned char>(text[i + k]);
            const bool ok =
                k == 1 ? inRange(byte, secondLow, secondHigh) : inRange(byte, 0x80, 0xBF);
            if (!ok) {
                return false;
            }
            codePoint = (codePoint << 6U) | (byte & 0x3FU);
        }
        visit(codePoint);
        i += length;
    }
    return true;
}

// §2: the Unicode category Cc, U+0000-U+001F, U+007F and U+0080-U+009F.
constexpr bool isControl(char32_t c)
{
    return c <= 0x1F || (c >= 0x7F && c <= 0x9F);
}

} // namespace hyprconfig::core::schema::detail
