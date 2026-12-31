#pragma once

#include "core/json.h"
#include "modules/hyprland/callfields.h"

#include <vector>

// The calls for the animations (docs/contracts/hyprland-lists.md §7). Hyprland keeps one speed, one
// curve and one style for each of its animations. A curve has a name, so the ones that are defined
// here start with `hyprconfig_`: none of the user's own changes.
namespace hyprconfig::modules::hyprland {

// `animation_speed`, one number: the animations of Hyprland's own example, that many times as fast.
//
// Those that the example leaves out follow another one in Hyprland, so they are written like that
// one. Otherwise they would keep the speed that a file of the user gives them. Only the three that
// turn colors around, such as `borderangle`, stay as they are.
[[nodiscard]] std::vector<ItemCall> animationSpeedCalls(const core::json::Value &speed);

// `animations`: one `hl.animation` for each item, after the curve that it needs. They come after
// those of the speed, and so take their place.
[[nodiscard]] std::vector<ItemCall> animationCalls(const core::json::Value &animations);

} // namespace hyprconfig::modules::hyprland
