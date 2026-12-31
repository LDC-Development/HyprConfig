#pragma once

#include "core/luawriter.h"
#include "core/module.h"

#include <optional>
#include <span>
#include <string>
#include <vector>

namespace hyprconfig::modules::hyprland {

// A line of `hyprconfig.lua`, without its newline.
struct FileLine
{
    std::string text;
    std::optional<core::RenderedItem> from = std::nullopt; // the item of a list that it is for
};

// The lines of `hyprconfig.lua`, the one file HyprConfig writes for Hyprland: a comment, a call of
// `hl.config` with the values of the options, and before and after it the calls for the lists
// (listcalls.h). The user's own config loads it with `require`.
//
// They depend only on `values`, so the same values always give the same bytes. Without values the
// file sets nothing, and Hyprland can still load it. Nothing when luaTable() or listCalls() refuses
// the values.
[[nodiscard]] std::optional<std::vector<FileLine>>
configLines(std::span<const core::StoredValue> values);

// The whole text: those lines, each with a newline.
[[nodiscard]] std::optional<std::string> configText(std::span<const core::StoredValue> values);

} // namespace hyprconfig::modules::hyprland
