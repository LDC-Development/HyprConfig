#include "core/scalarcheck.h"

#include "core/characters.h"
#include "core/commandtext.h"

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
    {"key-combination", Format::KeyCombination},
    {"monitor-mode", Format::MonitorMode},
    {"monitor-position", Format::MonitorPosition},
    {"input-device", Format::InputDevice},
    {"global-shortcut", Format::GlobalShortcut},
    {"environment-value", Format::EnvironmentValue},
    {"xkb-layouts", Format::XkbLayouts},
    {"xkb-variants", Format::XkbVariants},
    {"xkb-options", Format::XkbOptions},
    {"command", Format::Command},
});

// The modifiers of a key combination, in the one order they can have.
constexpr auto kModifiers = std::to_array<std::string_view>({"SUPER", "CTRL", "ALT", "SHIFT"});

// Words that Hyprland takes for something else, so none of them is a key: its modifiers, every
// shortcut there is, and any key.
constexpr auto kNoKeys = std::to_array<std::string_view>({
    "SUPER",
    "CTRL",
    "ALT",
    "SHIFT",
    "CONTROL",
    "CAPS",
    "WIN",
    "LOGO",
    "META",
    "MOD1",
    "MOD2",
    "MOD3",
    "MOD4",
    "MOD5",
    "ALL",
    "CATCHALL",
});

// Whether `text` is 1 to `most` digits, without a zero in front.
bool isCount(std::string_view text, std::size_t most)
{
    return !text.empty() && text.size() <= most && text.front() != '0' &&
           std::ranges::all_of(text, isDigit);
}

// As isCount(), for a number from `low` to `high`, of at most 5 digits.
bool isCountIn(std::string_view text, int low, int high)
{
    constexpr std::size_t digits = 5;
    if (!isCount(text, digits)) {
        return false;
    }
    int number = 0;
    for (const char c : text) {
        number = (number * 10) + (c - '0');
    }
    return number >= low && number <= high;
}

// Only a number at the start has a rule of its own: Hyprland 0.56 crashes with one that does not
// fit in 32 bits, and cuts spaces and the word `silent` around it before it reads the number.
bool isWorkspace(std::string_view text)
{
    constexpr std::string_view kMost = "2147483647";
    constexpr std::string_view kSpaces = " \t\n";
    text.remove_prefix(std::min(text.find_first_not_of(kSpaces), text.size()));
    const std::string_view number = text.substr(0, text.find_first_of(kSpaces));
    if (number.empty() || !std::ranges::all_of(number, isDigit)) {
        return true;
    }
    return isCount(number, kMost.size()) && (number.size() < kMost.size() || number <= kMost);
}

// The key at the end of a combination.
bool isKey(std::string_view text)
{
    constexpr int kLastCode = 65535;
    constexpr int kFirstButton = 272; // the left one, BTN_LEFT in Linux
    constexpr std::string_view kCode = "code:";
    constexpr std::string_view kMouse = "mouse:";
    if (text.starts_with(kCode)) {
        return isCountIn(text.substr(kCode.size()), 1, kLastCode);
    }
    if (text.starts_with(kMouse)) {
        return isCountIn(text.substr(kMouse.size()), kFirstButton, kLastCode);
    }
    return !text.empty() && text.size() <= kMaxKeyNameLength &&
           std::ranges::all_of(text,
                               [](char c) { return isLetter(c) || isDigit(c) || c == '_'; }) &&
           std::ranges::none_of(kNoKeys, [text](std::string_view word) {
               return equalIgnoringAsciiCase(word, text);
           });
}

// Splits `text` at the first `separator`, which is in neither part. Without one, the second part is
// nothing.
std::pair<std::string_view, std::optional<std::string_view>> splitAt(std::string_view text,
                                                                     char separator)
{
    const std::size_t at = text.find(separator);
    if (at == std::string_view::npos) {
        return {text, std::nullopt};
    }
    return {text.substr(0, at), text.substr(at + 1)};
}

// A coordinate: 1 to 6 digits, after a `-` when it is negative.
bool isCoordinate(std::string_view text)
{
    constexpr std::size_t digits = 6;
    if (text.starts_with('-')) {
        text.remove_prefix(1);
    }
    return !text.empty() && text.size() <= digits && std::ranges::all_of(text, isDigit);
}

// The code of a keyboard layout, or of an option, which can also have the characters in `more`.
bool isXkbCode(std::string_view text, std::string_view more = {})
{
    return !text.empty() && text.size() <= kMaxXkbCodeLength &&
           std::ranges::all_of(text, [more](char c) {
               return isLetter(c) || isDigit(c) || c == '_' || c == '-' ||
                      more.find(c) != std::string_view::npos;
           });
}

// Whether `isPart` is true for each part of `text`, which have a `,` between them.
template <typename IsPart> bool isListOf(std::string_view text, IsPart isPart)
{
    std::optional<std::string_view> rest = text;
    while (rest.has_value()) {
        const auto [part, next] = splitAt(*rest, ',');
        if (!isPart(part)) {
            return false;
        }
        rest = next;
    }
    return true;
}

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

bool isKeyCombination(std::string_view text)
{
    constexpr std::string_view kBetween = " + ";
    const auto *next = kModifiers.begin();
    for (std::size_t end = text.find(kBetween); end != std::string_view::npos;
         end = text.find(kBetween)) {
        next = std::find(next, kModifiers.end(), text.substr(0, end));
        if (next == kModifiers.end()) {
            return false;
        }
        ++next; // the ones after it can still come
        text.remove_prefix(end + kBetween.size());
    }
    return isKey(text);
}

bool isMonitorMode(std::string_view text)
{
    constexpr std::size_t kSizeDigits = 5;
    constexpr std::size_t kRateDigits = 4;
    constexpr std::size_t kFractionDigits = 3;
    if (text == "preferred" || text == "highres" || text == "highrr") {
        return true;
    }
    const auto [size, rate] = splitAt(text, '@');
    const auto [width, height] = splitAt(size, 'x');
    if (!height.has_value() || !isCount(width, kSizeDigits) || !isCount(*height, kSizeDigits)) {
        return false;
    }
    if (!rate.has_value()) {
        return true;
    }
    const auto [whole, fraction] = splitAt(*rate, '.');
    return isCount(whole, kRateDigits) &&
           (!fraction.has_value() || (!fraction->empty() && fraction->size() <= kFractionDigits &&
                                      std::ranges::all_of(*fraction, isDigit)));
}

bool isMonitorPosition(std::string_view text)
{
    if (text == "auto" || text == "auto-left" || text == "auto-right" || text == "auto-up" ||
        text == "auto-down") {
        return true;
    }
    const auto [x, y] = splitAt(text, 'x');
    return y.has_value() && isCoordinate(x) && isCoordinate(*y);
}

bool isLine(std::string_view text, std::size_t most)
{
    std::size_t length = 0;
    bool control = false;
    const bool utf8 = forEachCodePoint(text, [&](char32_t c) {
        ++length;
        control = control || isControl(c);
    });
    return utf8 && !control && length > 0 && length <= most;
}

bool isInputDevice(std::string_view text)
{
    return isLine(text, kMaxInputDeviceLength) && std::ranges::none_of(text, [](char c) {
               return c == ' ' || c == ',' || (c >= 'A' && c <= 'Z');
           });
}

bool isGlobalShortcut(std::string_view text)
{
    const auto [app, name] = splitAt(text, ':');
    return isLine(text, kMaxGlobalShortcutLength) && !app.empty() && name.has_value() &&
           !name->empty();
}

bool isEnvironmentValue(std::string_view text)
{
    return isLine(text, kMaxEnvironmentValueLength) && text.find('/') == std::string_view::npos;
}

bool isXkbLayouts(std::string_view text)
{
    return text.empty() || isListOf(text, [](std::string_view code) { return isXkbCode(code); });
}

bool isXkbVariants(std::string_view text)
{
    return isListOf(text, [](std::string_view code) { return code.empty() || isXkbCode(code); });
}

bool isXkbOptions(std::string_view text)
{
    return text.empty() ||
           isListOf(text, [](std::string_view code) { return isXkbCode(code, ":+."); });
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
    case Format::KeyCombination:
        return isKeyCombination(text);
    case Format::Workspace:
        return isWorkspace(text);
    case Format::MonitorMode:
        return isMonitorMode(text);
    case Format::MonitorPosition:
        return isMonitorPosition(text);
    case Format::InputDevice:
        return isInputDevice(text);
    case Format::GlobalShortcut:
        return isGlobalShortcut(text);
    case Format::EnvironmentValue:
        return isEnvironmentValue(text);
    case Format::XkbLayouts:
        return isXkbLayouts(text);
    case Format::XkbVariants:
        return isXkbVariants(text);
    case Format::XkbOptions:
        return isXkbOptions(text);
    case Format::Command:
        return isCommandForm(text);
    case Format::Path:
    case Format::FontFamily:
    case Format::IconName:
    case Format::Regex:
        return true;
    }
    return false; // Only reached for a value outside the enum.
}

std::optional<IssueCode> checkString(std::string_view text, const StringRules &rules)
{
    std::size_t length = 0;
    bool allowed = true;
    const bool isCommand = rules.format == Format::Command;
    const bool utf8 = forEachCodePoint(text, [&](char32_t c) {
        ++length;
        const bool ok = isCommand ? showsOnScreen(c) : !isControl(c) || c == U'\t' || c == U'\n';
        allowed = allowed && ok;
    });
    if (!utf8 || !allowed) {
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
