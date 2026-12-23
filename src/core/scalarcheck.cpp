#include "core/scalarcheck.h"

#include "core/characters.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

namespace hyprconfig::core::schema {

namespace {

using detail::forEachCodePoint;
using detail::isControl;
using detail::isDigit;
using detail::isLetter;
using detail::isLower;

constexpr bool isHexDigit(char c)
{
    return isDigit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

constexpr char foldAscii(char c)
{
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}

using FormatEntry = std::pair<std::string_view, Format>;

constexpr auto kFormats = std::to_array<FormatEntry>({
    {"color", Format::Color},
    {"path", Format::Path},
    {"font-family", Format::FontFamily},
    {"icon-name", Format::IconName},
    {"monitor", Format::Monitor},
    {"workspace", Format::Workspace},
    {"identifier", Format::Identifier},
    {"hyprland-option", Format::HyprlandOption},
    {"regex", Format::Regex},
});

bool isHyprlandOptionSegment(std::string_view segment)
{
    if (segment.empty() || !isLower(segment.front())) {
        return false;
    }
    char previous = segment.front();
    for (std::size_t i = 1; i < segment.size(); ++i) {
        const char c = segment[i];
        if (!isLower(c) && !isDigit(c) && c != '_' && c != '.' && c != '-') {
            return false;
        }
        // `--` starts a Lua comment and `..` joins Lua strings (§5.3).
        if ((c == '-' || c == '.') && c == previous) {
            return false;
        }
        previous = c;
    }
    // Joined with one of these, a segment that ends in it would make `--` or `..`.
    return previous != '-' && previous != '.';
}

} // namespace

std::optional<Format> parseFormat(std::string_view name)
{
    for (const auto &[entryName, entryFormat] : kFormats) {
        if (entryName == name) {
            return entryFormat;
        }
    }
    return std::nullopt;
}

std::string_view formatName(Format format)
{
    for (const auto &[entryName, entryFormat] : kFormats) {
        if (entryFormat == format) {
            return entryName;
        }
    }
    return {};
}

std::optional<std::size_t> codePointCount(std::string_view text)
{
    std::size_t count = 0;
    if (!forEachCodePoint(text, [&count](char32_t) { ++count; })) {
        return std::nullopt;
    }
    return count;
}

bool isColor(std::string_view text, bool alpha)
{
    if ((text.size() != 7 && text.size() != 9) || text.front() != '#') {
        return false;
    }
    if (!std::all_of(text.begin() + 1, text.end(), isHexDigit)) {
        return false;
    }
    if (!alpha && text.size() == 9) {
        return foldAscii(text[7]) == 'f' && foldAscii(text[8]) == 'f';
    }
    return true;
}

bool isMonitorName(std::string_view text)
{
    if (text.empty() || text.size() > kMaxMonitorNameLength || text == "." || text == "..") {
        return false;
    }
    return std::ranges::all_of(
        text, [](char c) { return isLetter(c) || isDigit(c) || c == '_' || c == '-' || c == '.'; });
}

bool isIdentifier(std::string_view text)
{
    if (text.empty() || !isLetter(text.front())) {
        return false;
    }
    return std::all_of(text.begin() + 1, text.end(),
                       [](char c) { return isLetter(c) || isDigit(c) || c == '_' || c == '-'; });
}

bool isHyprlandOption(std::string_view text)
{
    if (text.empty() || text.size() > kMaxHyprlandOptionLength) {
        return false;
    }
    std::size_t segments = 0;
    std::size_t start = 0;
    while (true) {
        const std::size_t colon = text.find(':', start);
        const std::size_t end = colon == std::string_view::npos ? text.size() : colon;
        ++segments;
        if (segments > kMaxHyprlandOptionSegments ||
            !isHyprlandOptionSegment(text.substr(start, end - start))) {
            return false;
        }
        if (colon == std::string_view::npos) {
            return true;
        }
        start = colon + 1;
    }
}

bool matchesFormat(std::string_view text, Format format, bool alpha)
{
    switch (format) {
    case Format::Color:
        return isColor(text, alpha);
    case Format::Monitor:
        return isMonitorName(text);
    case Format::Identifier:
        return isIdentifier(text);
    case Format::HyprlandOption:
        return isHyprlandOption(text);
    case Format::Path:
    case Format::FontFamily:
    case Format::IconName:
    case Format::Workspace:
    case Format::Regex:
        return true;
    }
    return false; // Only reached for a value outside the enum.
}

std::optional<IssueCode> checkString(std::string_view text, const StringRules &rules)
{
    std::size_t length = 0;
    bool control = false;
    const bool utf8 = forEachCodePoint(text, [&](char32_t c) {
        ++length;
        if (isControl(c) && c != U'\t' && c != U'\n') {
            control = true;
        }
    });
    if (!utf8 || control) {
        return IssueCode::BadCharacter;
    }
    if (length < rules.minLength) {
        return IssueCode::TooShort;
    }
    if (length > std::min(rules.maxLength, kMaxStringLength)) {
        return IssueCode::TooLong;
    }
    if (rules.format && !matchesFormat(text, *rules.format, rules.alpha)) {
        return IssueCode::BadFormat;
    }
    return std::nullopt;
}

std::optional<IssueCode> checkNumber(const json::Value &value, const NumberRules &rules)
{
    if (value.kind() != json::Kind::Integer && value.kind() != json::Kind::Number) {
        return IssueCode::WrongType;
    }
    const double number = value.number();
    if (!std::isfinite(number)) {
        return IssueCode::NotFinite;
    }
    if (rules.integer) {
        if (!value.isWholeNumber()) {
            return IssueCode::WrongType;
        }
        // integer() is empty for a whole Number outside the range of std::int64_t; its sign
        // then says on which side it is.
        const std::optional<std::int64_t> whole = value.integer();
        if (whole ? *whole < -kMaxSafeInteger : number < 0) {
            return IssueCode::BelowMinimum;
        }
        if (whole ? *whole > kMaxSafeInteger : number > 0) {
            return IssueCode::AboveMaximum;
        }
    }
    if ((rules.minimum && number < *rules.minimum) ||
        (rules.exclusiveMinimum && number <= *rules.exclusiveMinimum)) {
        return IssueCode::BelowMinimum;
    }
    if ((rules.maximum && number > *rules.maximum) ||
        (rules.exclusiveMaximum && number >= *rules.exclusiveMaximum)) {
        return IssueCode::AboveMaximum;
    }
    return std::nullopt;
}

bool equalIgnoringAsciiCase(std::string_view a, std::string_view b)
{
    return a.size() == b.size() &&
           std::ranges::equal(a, b, [](char x, char y) { return foldAscii(x) == foldAscii(y); });
}

bool isEnumMember(std::span<const json::Value> values, const json::Value &value,
                  bool caseInsensitive)
{
    return std::ranges::any_of(values, [&](const json::Value &candidate) {
        if (candidate == value) {
            return true;
        }
        return caseInsensitive && candidate.kind() == json::Kind::String &&
               value.kind() == json::Kind::String &&
               equalIgnoringAsciiCase(candidate.string(), value.string());
    });
}

} // namespace hyprconfig::core::schema
