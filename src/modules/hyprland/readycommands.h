#pragma once

#include "core/module.h"

#include <span>

namespace hyprconfig::modules::hyprland {

// The ready-made commands for shortcuts (docs/contracts/hyprland-lists.md §4). They are fixed text
// here and nowhere else, and a change of the list is a change of security (CLAUDE.md, "Commands
// chosen by the user"). A test has the same list.
[[nodiscard]] std::span<const core::ReadyCommand> readyCommands();

} // namespace hyprconfig::modules::hyprland
