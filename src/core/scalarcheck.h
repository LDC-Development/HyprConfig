#pragma once

#include "core/issue.h"
#include "core/json.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

// Checks for scalar values against the rules of docs/contracts/schema-format.md §2, §5.2, §5.3
// and §5.4: strings, numbers, string formats and enum membership.
//
// These are the building blocks of the value validator. They also check the `default` and the
// `enum` values of a schema node when the schema is loaded. Each check returns the first
// problem it finds as an IssueCode (ui-bridge §9.4), or nothing when the value is valid.
//
// Like core/schemasyntax.h, every check is written by hand on bytes: no std::regex, no <cctype>.
// They accept any bytes, including NUL and invalid UTF-8, and never allocate.
namespace hyprconfig::core::schema {

// §5.2 and §13: the longest string value, in code points. `maxLength` may only lower it.
inline constexpr std::size_t kMaxStringLength = 4096;

// §5.2: integers stay within ±(2^53 - 1), the range a double (and QML) holds exactly.
inline constexpr std::int64_t kMaxSafeInteger = 9'007'199'254'740'991;

// §13, rule 3: the longest monitor name.
inline constexpr std::size_t kMaxMonitorNameLength = 64;

// §5.3: the longest name of a key, input device, global shortcut and value of a variable.
inline constexpr std::size_t kMaxKeyNameLength = 64;
inline constexpr std::size_t kMaxInputDeviceLength = 128;
inline constexpr std::size_t kMaxGlobalShortcutLength = 256;
inline constexpr std::size_t kMaxEnvironmentValueLength = 256;

// §5.3: the longest code of a keyboard layout, of a variant and of an option.
inline constexpr std::size_t kMaxXkbCodeLength = 64;

// §5.3: the limits of a `hyprland-option` name.
inline constexpr std::size_t kMaxHyprlandOptionLength = 128;
inline constexpr std::size_t kMaxHyprlandOptionSegments = 8;

// The closed list of string formats (§5.3).
enum class Format : std::uint8_t
{
    Color,
    Path,
    FontFamily,
    IconName,
    Monitor,
    Workspace,
    Identifier,
    HyprlandOption,
    Regex,
    KeyCombination,
    MonitorMode,
    MonitorPosition,
    InputDevice,
    GlobalShortcut,
    EnvironmentValue,
    XkbLayouts,
    XkbVariants,
    XkbOptions,
    Command,
};

// The format named `name` exactly as the contract writes it (`color`, `font-family`, …), or
// nothing when the contract does not list it.
[[nodiscard]] std::optional<Format> parseFormat(std::string_view name);

// The contract's name of a format, for example "hyprland-option".
[[nodiscard]] std::string_view formatName(Format format);

// The number of code points in `text`, or nothing when it is not strict UTF-8 (overlong forms,
// surrogates, code points above U+10FFFF and cut sequences are all rejected).
[[nodiscard]] std::optional<std::size_t> codePointCount(std::string_view text);

// §5.3 `color`: `#RRGGBB` or `#RRGGBBAA`, hex digits in either case. With `alpha` false (the
// schema says `"x-alpha": false`), only `#RRGGBB` and `#RRGGBBFF` (`ff` in either case).
[[nodiscard]] bool isColor(std::string_view text, bool alpha);

// §5.3 `monitor` and §13, rule 3: ASCII letters, digits, `_`, `-` and `.`, 1 to 64 characters,
// and not `.` or `..`.
[[nodiscard]] bool isMonitorName(std::string_view text);

// §5.3 `identifier`: an ASCII letter, then ASCII letters, digits, `_` and `-`. No length limit
// of its own beyond the string limit.
[[nodiscard]] bool isIdentifier(std::string_view text);

// §5.3 `hyprland-option`: 1 to 8 segments separated by `:`, at most 128 characters in total.
// Each segment starts with a lowercase ASCII letter, followed by lowercase ASCII letters, digits,
// `_`, `.` or `-`, contains neither `--` nor `..`, and does not end in `.` or `-`. Syntax only: it
// does not check that Hyprland has the option.
[[nodiscard]] bool isHyprlandOption(std::string_view text);

// §5.3 `key-combination`: the modifiers `SUPER`, `CTRL`, `ALT` and `SHIFT`, each at most once and
// in this order, and then one key, with ` + ` between them. Syntax only: it does not check that a
// keyboard has the key.
[[nodiscard]] bool isKeyCombination(std::string_view text);

// §5.3 `monitor-mode`: `preferred`, `highres`, `highrr`, or a size with an optional refresh rate,
// such as `1920x1080@59.94`.
[[nodiscard]] bool isMonitorMode(std::string_view text);

// §5.3 `monitor-position`: `auto`, `auto-left`, `auto-right`, `auto-up`, `auto-down`, or two whole
// numbers, such as `-1920x0`.
[[nodiscard]] bool isMonitorPosition(std::string_view text);

// §5.3 `input-device`: the name of a device as Hyprland lists it, without spaces, commas, uppercase
// ASCII letters and control characters.
[[nodiscard]] bool isInputDevice(std::string_view text);

// §5.3 `global-shortcut`: such as `caelestia:launcher`, without control characters.
[[nodiscard]] bool isGlobalShortcut(std::string_view text);

// §5.3 `environment-value`: no `/`, so it never names a file, and no control character.
[[nodiscard]] bool isEnvironmentValue(std::string_view text);

// §5.3 `xkb-layouts`, `xkb-variants` and `xkb-options`: codes of keyboard layouts such as `br`, of
// a variant for each of them, or empty for none, and of options such as `grp:alt_shift_toggle`,
// with a `,` between them. An empty text is none. Syntax only: the system may not know a code.
[[nodiscard]] bool isXkbLayouts(std::string_view text);
[[nodiscard]] bool isXkbVariants(std::string_view text);
[[nodiscard]] bool isXkbOptions(std::string_view text);

// Whether `text` is strict UTF-8 of 1 to `most` code points, none of them a control character.
[[nodiscard]] bool isLine(std::string_view text, std::size_t most);

// Whether `text` has the syntax of `format`. `path`, `font-family`, `icon-name` and `regex` have no
// syntax of their own (only the string rules apply), so they always match. `alpha` only matters for
// Format::Color. For `command`, see also core/commandtext.h: checkString() looks at its characters.
[[nodiscard]] bool matchesFormat(std::string_view text, Format format, bool alpha);

// The keywords of a string node that a value is checked against.
struct StringRules
{
    std::size_t minLength = 0;
    std::size_t maxLength = kMaxStringLength; // never above kMaxStringLength, whatever is set
    std::optional<Format> format = std::nullopt;
    bool alpha = true; // `x-alpha`, for Format::Color
};

// Checks a string value (§5.2, §5.3), in this order:
// - BadCharacter: not strict UTF-8, or a control character (§2) other than tab and newline;
// - TooShort, TooLong: length in code points against minLength and maxLength;
// - BadFormat: does not match `format`.
[[nodiscard]] std::optional<IssueCode> checkString(std::string_view text, const StringRules &rules);

// The keywords of an `integer` or `number` node that a value is checked against.
struct NumberRules
{
    bool integer = false; // `type: integer`
    std::optional<double> minimum = std::nullopt;
    std::optional<double> maximum = std::nullopt;
    std::optional<double> exclusiveMinimum = std::nullopt;
    std::optional<double> exclusiveMaximum = std::nullopt;
};

// Checks a number value (§5.2), in this order:
// - WrongType: not a number;
// - NotFinite: NaN or infinity;
// - WrongType: not a whole number when `integer` is set (1.0 and 1e2 are whole);
// - BelowMinimum, AboveMaximum: outside ±(2^53 - 1) when `integer` is set, or outside the bounds.
// Bounds are compared as doubles. Within ±(2^53 - 1) every integer is exact, so for an `integer`
// node the comparison is exact. For a `number` node, an integer beyond 2^53 is compared as the
// nearest double.
[[nodiscard]] std::optional<IssueCode> checkNumber(const json::Value &value,
                                                   const NumberRules &rules);

// Whether `value` is one of `values` (§5.4): equal as JSON Schema defines it (1 equals 1.0).
// With `caseInsensitive` (`x-enumCaseInsensitive`), two strings also match when they are equal
// after ASCII case folding, `A`-`Z` to `a`-`z` and nothing else.
[[nodiscard]] bool isEnumMember(std::span<const json::Value> values, const json::Value &value,
                                bool caseInsensitive);

// Whether two strings are equal after ASCII case folding (`A`-`Z` to `a`-`z`, nothing else).
[[nodiscard]] bool equalIgnoringAsciiCase(std::string_view a, std::string_view b);

} // namespace hyprconfig::core::schema
