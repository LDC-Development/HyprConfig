#pragma once

#include <compare>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

// Syntax checks for the names and versions found in schema files
// (docs/contracts/schema-format.md, §3, §5.5, §9.2 and §11.1).
//
// Some of these names end up as keys in a generated Lua file, so they are a security boundary
// (schema contract §13, rule 5): a name that passes isLuaPathSegment() can be written as a bare
// Lua key without quoting, and can never become Lua code.
//
// "As a key" means only these two positions: a field of a table constructor (`{ name = value }`)
// and a field access (`t.name`). Never a variable, an assignment target or a declaration: Lua
// names such as `_ENV` pass these checks (§9.2 allows them), and `_ENV = …` at the top of a chunk
// would replace the environment of all the code after it. The Lua writer must keep to this.
//
// Every check is written by hand, one byte at a time, on ASCII only. No std::regex and no
// <cctype> functions, whose answers depend on the locale: a byte outside ASCII is never a
// letter here. Every function accepts any bytes, including NUL and invalid UTF-8, and only
// answers yes or no. None of them allocates.
namespace hyprconfig::core::schema {

// §3: ids of options, groups, sections, targets and migrations.
inline constexpr std::size_t kMaxIdLength = 128;
inline constexpr std::size_t kMaxIdSegments = 8;

// §9.2 and §5.5: segments of a binding path and property names of a group.
inline constexpr std::size_t kMaxPathSegmentLength = 64;

// One segment of an id (§3): a lowercase ASCII letter, then ASCII letters, digits or `_`, at
// most 128 characters (the limit of a whole id). This is also the check for a name that uses the
// id syntax with a single segment, such as an icon name (§6).
[[nodiscard]] bool isIdSegment(std::string_view text);

// An id (§3): one to 8 segments separated by `.`, each one an isIdSegment(), at most 128
// characters in total. `panel.height` is an id; `Panel.height`, `panel..height`, `.panel` and
// `example-shell` are not.
[[nodiscard]] bool isId(std::string_view text);

// A key segment of a binding path, or a property name of a group (§9.2, §5.5): an ASCII letter
// or `_`, then ASCII letters, digits, `_` or `-`, 1 to 64 characters.
[[nodiscard]] bool isPathSegment(std::string_view text);

// One of the reserved words of Lua 5.5 (Lua 5.5 reference manual, §3.1):
// and break do else elseif end false for function global goto if in local nil not or repeat
// return then true until while.
//
// `global` is new in Lua 5.5. A Lua built with LUA_COMPAT_GLOBAL (the default in luaconf.h)
// still accepts it as a name, but a Lua built without that option does not, and HyprConfig
// cannot know how the target's Lua was built. So it always counts as reserved.
[[nodiscard]] bool isLuaReservedWord(std::string_view text);

// A Lua name that can be written as a bare key: an ASCII letter or `_`, then ASCII letters,
// digits or `_`, and not a reserved word. Lua itself only accepts ASCII here unless it is built
// with LUA_UCID, so this is the portable form. No length limit of its own.
[[nodiscard]] bool isLuaName(std::string_view text);

// A path segment or property name that may be used with a `lua` location (§9.2, §5.5): both an
// isPathSegment() and an isLuaName(). This is the check the Lua writer relies on.
[[nodiscard]] bool isLuaPathSegment(std::string_view text);

// §11.1: MAJOR.MINOR.PATCH, compared number by number.
struct Version
{
    std::uint32_t major = 0;
    std::uint32_t minor = 0;
    std::uint32_t patch = 0;

    friend constexpr auto operator<=>(const Version &, const Version &) = default;
};

// Reads a version (§11.1): exactly three parts separated by `.`, each one either `0` or ASCII
// digits with no leading zero, at most 4294967295. Nothing else is allowed: no sign, no space,
// no suffix such as `-rc1`. The module turns what it detects into this form before matching.
// Returns nothing when `text` is not a version.
[[nodiscard]] std::optional<Version> parseVersion(std::string_view text);

// A version range (§11.1): `min` is included; `max` is excluded, and no `max` means no upper
// bound yet. Made only by makeVersionRange(), so `max` is always greater than `min`.
class VersionRange
{
  public:
    [[nodiscard]] Version min() const { return m_min; }
    [[nodiscard]] std::optional<Version> max() const { return m_max; }

    // Whether `version` is in the range: at least min() and, when there is a max(), less than
    // it.
    [[nodiscard]] bool contains(Version version) const;

  private:
    friend std::optional<VersionRange> makeVersionRange(Version min, std::optional<Version> max);
    VersionRange(Version min, std::optional<Version> max) : m_min(min), m_max(max) {}

    Version m_min;
    std::optional<Version> m_max;
};

// Makes a range, or returns nothing when `max` is given and is not greater than `min`.
[[nodiscard]] std::optional<VersionRange> makeVersionRange(Version min, std::optional<Version> max);

} // namespace hyprconfig::core::schema
