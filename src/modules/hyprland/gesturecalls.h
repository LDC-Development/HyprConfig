#pragma once

#include "core/json.h"
#include "modules/hyprland/callfields.h"

#include <vector>

namespace hyprconfig::modules::hyprland {

// The calls for `touchpad_gestures` (docs/contracts/hyprland-lists.md §5): one `hl.gesture` for
// each one, in the order that Hyprland needs. It refuses a gesture that an earlier one covers, so
// the ones for a single direction come first. One without a known action is left out.
[[nodiscard]] std::vector<ItemCall> gestureCalls(const core::json::Value &gestures);

} // namespace hyprconfig::modules::hyprland
