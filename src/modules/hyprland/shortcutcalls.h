#pragma once

#include "core/json.h"
#include "modules/hyprland/callfields.h"

#include <vector>

namespace hyprconfig::modules::hyprland {

// The calls for `shortcuts` (docs/contracts/hyprland-lists.md §4): `hl.bind` for each one, and
// before it `hl.unbind` for one that replaces those set elsewhere.
//
// An action is one of a fixed list, and one that is not known here is left out. Only `run_command`
// has a command in it (commandcalls.h), and none has code from anywhere else.
[[nodiscard]] std::vector<ItemCall> shortcutCalls(const core::json::Value &shortcuts);

// Whether Hyprland lists this shortcut once it has made its calls. Not one that only turns off what
// is set elsewhere.
[[nodiscard]] bool isShortcutListed(const core::json::Value &shortcut);

// Whether this shortcut also works while the screen is locked.
[[nodiscard]] bool worksOnLockScreen(const core::json::Value &shortcut);

} // namespace hyprconfig::modules::hyprland
