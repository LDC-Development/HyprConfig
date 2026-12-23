#pragma once

#include "core/schemabindings.h"

// What the core needs to know about Hyprland (docs/contracts/module-interface.md §2).
namespace hyprconfig::modules::hyprland {

inline constexpr const char *kId = "hyprland";
inline constexpr const char *kName = "Hyprland";

// Where the schemas put the options: in `hyprconfig.lua`, the one file HyprConfig writes for
// Hyprland. It has no part of its own for a monitor.
[[nodiscard]] core::schema::Locations locations();

} // namespace hyprconfig::modules::hyprland
