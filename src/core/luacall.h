#pragma once

#include "core/json.h"

#include <optional>
#include <string>
#include <string_view>

// Calls of the target's own functions, such as `hl.monitor({ output = "DP-1" })`: for what is no
// table of options (core/luawriter.h).
//
// Lua runs whatever is in the file, so this is a security boundary too (CLAUDE.md, security rule
// 2). A call is made of two things only, and the types keep them apart:
// - fixed text, a LuaCode, which can only be a literal in HyprConfig's own code;
// - values, which are written like everywhere else: a string always goes through
//   luaStringLiteral() (core/luaescape.h).
// So a name or a text from a schema, a file or the user never becomes code.
namespace hyprconfig::core {

// Lua that is written as it is. The compiler makes it, so it can't hold anything that is only known
// when the app runs.
class LuaCode
{
  public:
    // Not explicit: a literal is meant to be used as one.
    // NOLINTNEXTLINE(misc-explicit-constructor,google-explicit-constructor)
    consteval LuaCode(const char *text) : m_text(text) {}

    [[nodiscard]] constexpr std::string_view text() const { return m_text; }

  private:
    std::string_view m_text;
};

// A piece of Lua on one line, whatever is in its values.
class LuaText
{
  public:
    LuaText &add(LuaCode code);
    // As luaTable() writes a value.
    LuaText &add(const json::Value &value);
    LuaText &add(const LuaText &other);

    // Nothing when one of the values can't be written (luaTable()). The checks before this leave no
    // such value, so that is a mistake in the app.
    [[nodiscard]] const std::optional<std::string> &text() const { return m_text; }

  private:
    std::optional<std::string> m_text = std::string();
};

// A table on one line, with names from HyprConfig's own code: `{ output = "DP-1", scale = 1.5 }`.
class LuaFields
{
  public:
    LuaFields &add(LuaCode name, const json::Value &value);
    LuaFields &add(LuaCode name, const LuaText &value);
    LuaFields &add(const LuaFields &others); // after these ones

    [[nodiscard]] bool isEmpty() const { return m_isEmpty; }
    [[nodiscard]] LuaText table() const;

  private:
    LuaText m_inside;
    bool m_isEmpty = true;
};

} // namespace hyprconfig::core
