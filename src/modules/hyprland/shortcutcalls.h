#pragma once

#include "core/json.h"
#include "modules/hyprland/callfields.h"

#include <vector>

namespace hyprconfig::modules::hyprland {

// The calls for `shortcuts` (docs/contracts/hyprland-lists.md §4): `hl.bind` for each one, and
// before it `hl.unbind` for one that replaces those set elsewhere.
//
// No command and no code is ever among them: an action is one of a fixed list, and one that is not
// known here is left out.
[[nodiscard]] std::vector<ItemCall> shortcutCalls(const core::json::Value &shortcuts);

// Whether Hyprland lists this shortcut once it has made its calls. Not one that only turns off what
// is set elsewhere.
[[nodiscard]] bool isShortcutListed(const core::json::Value &shortcut);

} // namespace hyprconfig::modules::hyprland
