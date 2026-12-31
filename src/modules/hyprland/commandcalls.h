#pragma once

#include "core/json.h"
#include "core/luacall.h"
#include "modules/hyprland/callfields.h"

#include <optional>
#include <string_view>
#include <vector>

// The only calls that run a command (docs/contracts/hyprland-lists.md §2, §4 and §9.2). It is one
// that the user chose and confirmed (CLAUDE.md, "Commands chosen by the user"), and it is always
// one escaped string between fixed text. Hyprland gives it to a shell, so there is no other
// argument and nothing around it.
namespace hyprconfig::modules::hyprland {

// The field of an item that has its command. listCalls() only leaves it there when it is the one
// that the core asks the user about (core::StoredValue::commandField).
inline constexpr std::string_view kCommandField = "command";

// For the action `run_command` of a shortcut: `hl.dsp.exec_cmd("…")`. Nothing without a command, or
// with a text that can't be one (core::schema::isCommand()).
[[nodiscard]] std::optional<core::LuaText> runCommandCall(const core::json::Value &shortcut);

// `startup_programs`: `hl.exec_cmd("…")` for each one that is on, in the order of the list. It runs
// its command at once, so it only ever stands between the next two lines.
[[nodiscard]] std::vector<ItemCall> startupCalls(const core::json::Value &programs);

// The only Lua function in the file. Hyprland calls it once, when it starts, and not when it loads
// its files again.
inline constexpr core::LuaCode kStartupOpening = "hl.on(\"hyprland.start\", function()";
inline constexpr core::LuaCode kStartupClosing = "end)";

} // namespace hyprconfig::modules::hyprland
