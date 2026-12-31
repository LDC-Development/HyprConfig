#pragma once

#include "core/schemabindings.h"

#include <cstddef>

// What the core needs to know about Hyprland (docs/contracts/module-interface.md §2).
namespace hyprconfig::modules::hyprland {

inline constexpr const char *kId = "hyprland";
inline constexpr const char *kName = "Hyprland";

// Where the schemas put the options: in `hyprconfig.lua`, the one file HyprConfig writes for
// Hyprland. It has no part of its own for a monitor.
// - `config` is the table that `hl.config` gets.
// - `calls` is every other call: monitors and the like, one list for each option
//   (docs/contracts/hyprland-lists.md §2). The user's own files add to them, so it joins.
[[nodiscard]] core::schema::Locations locations();

// The place of each in locations().
inline constexpr std::size_t kConfigLocation = 0;
inline constexpr std::size_t kCallsLocation = 1;

// The first key of every path in `calls`. Hyprland has no option that is called so.
inline constexpr const char *kCallsKey = "calls";
// The second one, for the lists that more than one file knows.
inline constexpr const char *kShortcutsKey = "shortcuts";
inline constexpr const char *kDevicesKey = "devices";

} // namespace hyprconfig::modules::hyprland
