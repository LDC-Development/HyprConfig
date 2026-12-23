#pragma once

#include "core/luawriter.h"

#include <optional>
#include <span>
#include <string>

namespace hyprconfig::modules::hyprland {

// The whole text of `hyprconfig.lua`, the one file HyprConfig writes for Hyprland: a comment and a
// call of `hl.config` with the values. The user's own config loads it with `require`.
//
// It depends only on `values`, so the same values always give the same bytes. Without values it
// sets nothing, and Hyprland can still load it. Nothing when luaTable() refuses the values.
[[nodiscard]] std::optional<std::string> configText(std::span<const core::StoredValue> values);

} // namespace hyprconfig::modules::hyprland
