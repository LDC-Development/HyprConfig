#include "core/schemasyntax.h"

#include <algorithm>
#include <array>
#include <limits>

namespace hyprconfig::core::schema {

namespace {

constexpr bool isLower(char c)
{
    return c >= 'a' && c <= 'z';
}

constexpr bool isLetter(char c)
{
    return isLower(c) || (c >= 'A' && c <= 'Z');
}

constexpr bool isDigit(char c)
{
    return c >= '0' && c <= '9';
}

// Whether every character after the first one passes `allowed`.
template <typename Predicate> constexpr bool restAll(std::string_view text, Predicate allowed)
{
    for (std::size_t i = 1; i < text.size(); ++i) {
        if (!allowed(text[i])) {
            return false;
        }
    }
    return true;
}

constexpr bool isIdChar(char c)
{
    return isLetter(c) || isDigit(c) || c == '_';
}

constexpr bool isPathSegmentChar(char c)
{
    return isLetter(c) || isDigit(c) || c == '_' || c == '-';
}

constexpr std::array<std::string_view, 23> kLuaReservedWords = {
    "and",      "break",  "do",     "else", "elseif", "end",   "false", "for",
    "function", "global", "goto",   "if",   "in",     "local", "nil",   "not",
    "or",       "repeat", "return", "then", "true",   "until", "while",
};

// Reads one version part: `0`, or digits with no leading zero, at most UINT32_MAX.
std::optional<std::uint32_t> parseVersionPart(std::string_view part)
{
    if (part.empty() || (part.size() > 1 && part.front() == '0')) {
        return std::nullopt;
    }
    std::uint64_t value = 0;
    for (const char c : part) {
        if (!isDigit(c)) {
            return std::nullopt;
        }
        value = (value * 10) + static_cast<std::uint64_t>(c - '0');
        // Checked after every digit, so `value` never goes past 10 * UINT32_MAX + 9, far below
        // the limit of std::uint64_t, however long the part is.
        if (value > std::numeric_limits<std::uint32_t>::max()) {
            return std::nullopt;
        }
    }
    return static_cast<std::uint32_t>(value);
}

} // namespace

bool isIdSegment(std::string_view text)
{
    return !text.empty() && text.size() <= kMaxIdLength && isLower(text.front()) &&
           restAll(text, isIdChar);
}

bool isId(std::string_view text)
{
    if (text.empty() || text.size() > kMaxIdLength) {
        return false;
    }
    std::size_t segments = 0;
    std::size_t start = 0;
    while (true) {
        const std::size_t dot = text.find('.', start);
        const std::string_view segment = text.substr(
            start, dot == std::string_view::npos ? std::string_view::npos : dot - start);
        ++segments;
        if (segments > kMaxIdSegments || !isIdSegment(segment)) {
            return false;
        }
        if (dot == std::string_view::npos) {
            return true;
        }
        start = dot + 1;
    }
}

bool isPathSegment(std::string_view text)
{
    return !text.empty() && text.size() <= kMaxPathSegmentLength &&
           (isLetter(text.front()) || text.front() == '_') && restAll(text, isPathSegmentChar);
}

bool isLuaReservedWord(std::string_view text)
{
    return std::ranges::any_of(kLuaReservedWords,
                               [text](std::string_view word) { return text == word; });
}

bool isLuaName(std::string_view text)
{
    return !text.empty() && (isLetter(text.front()) || text.front() == '_') &&
           restAll(text, isIdChar) && !isLuaReservedWord(text);
}

bool isLuaPathSegment(std::string_view text)
{
    return isPathSegment(text) && isLuaName(text);
}

std::optional<Version> parseVersion(std::string_view text)
{
    const std::size_t firstDot = text.find('.');
    if (firstDot == std::string_view::npos) {
        return std::nullopt;
    }
    const std::size_t secondDot = text.find('.', firstDot + 1);
    if (secondDot == std::string_view::npos) {
        return std::nullopt;
    }
    // A third dot makes the last part fail, since `.` is not a digit.
    const auto major = parseVersionPart(text.substr(0, firstDot));
    const auto minor = parseVersionPart(text.substr(firstDot + 1, secondDot - firstDot - 1));
    const auto patch = parseVersionPart(text.substr(secondDot + 1));
    if (!major || !minor || !patch) {
        return std::nullopt;
    }
    return Version{.major = *major, .minor = *minor, .patch = *patch};
}

bool VersionRange::contains(Version version) const
{
    return version >= m_min && (!m_max || version < *m_max);
}

std::optional<VersionRange> makeVersionRange(Version min, std::optional<Version> max)
{
    if (max && !(*max > min)) {
        return std::nullopt;
    }
    return VersionRange(min, max);
}

} // namespace hyprconfig::core::schema
