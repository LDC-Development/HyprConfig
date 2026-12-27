#pragma once

#include "core/json.h"
#include "modules/hyprland/callfields.h"

#include <vector>

namespace hyprconfig::modules::hyprland {

// `devices` (docs/contracts/hyprland-lists.md §6): one `hl.device` for each device that has a
// setting of its own. What an item does not set follows the options for all devices.
[[nodiscard]] std::vector<ItemCall> deviceCalls(const core::json::Value &devices);

} // namespace hyprconfig::modules::hyprland
