#pragma once

#include "core/json.h"

#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <vector>

// The one place that writes option values as Lua. Everything a Lua file of HyprConfig holds goes
// through here, but for the fixed text of the module around it (core/luacall.h).
//
// Lua runs whatever is in the file, so this is a security boundary (CLAUDE.md, security rule 2;
// docs/contracts/schema-format.md §13, rule 5). No text from a schema, a file or the user is ever
// written as it is:
// - a key of a path is written as a bare name only after it passes isLuaPathSegment();
// - the name of a monitor, every key inside a value and every string go through
//   luaStringLiteral() (core/luaescape.h);
// - numbers are written by std::to_chars(), booleans from two fixed words.
namespace hyprconfig::core {

// A value to write, and where. The core has checked it against the schema and changed its colors to
// the target's encoding.
struct StoredValue
{
    std::size_t location = 0;             // index in the module's locations; not used here
    std::vector<std::string> path;        // at least one key
    std::optional<std::size_t> monitorAt; // which key of `path` is the name of a monitor
    json::Value value;
    // In a list whose items have a command that the user chooses (`format: command`), the field
    // with it. The core asks the user about this one and about nothing else in the value, so a
    // module never takes a command from anywhere else (docs/contracts/module-interface.md §4).
    std::optional<std::string> commandField = std::nullopt;
};

// The deepest nesting of tables written. Lua refuses a file at almost 200, and one that Lua refuses
// would take the user's whole config down with it.
inline constexpr std::size_t kMaxLuaNesting = 64;

// A Lua table that holds the values, each at its path: "{", one line for each value, and "}",
// without a newline at the end. The same values give the same text in any order: keys are sorted by
// their bytes. Without values it is "{}".
//
// Nothing when it cannot be written. The checks before this leave no such value, so that is a
// mistake in the app:
// - a path is empty or too long, or one of its keys may not be a bare name;
// - two paths are the same, or one goes through the other;
// - a value holds a null or a number that is not finite, or nests too deep.
[[nodiscard]] std::optional<std::string> luaTable(std::span<const StoredValue> values);
// The same for some of the values of a file. No pointer is null.
[[nodiscard]] std::optional<std::string> luaTable(std::span<const StoredValue *const> values);

// One value on one line, as luaTable() writes it. Nothing for one that it refuses.
[[nodiscard]] std::optional<std::string> luaValue(const json::Value &value);

} // namespace hyprconfig::core
