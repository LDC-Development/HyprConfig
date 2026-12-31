#pragma once

#include "core/luawriter.h"

#include <optional>
#include <span>
#include <string>

namespace hyprconfig::modules::hyprland {

// What `hyprctl eval` gets, so that Hyprland uses these values before the file has them
// (docs/contracts/hyprland-lists.md §3): the same calls as in the file (listCalls()), on one line.
// Empty when there is none.
//
// Nothing when it can't be sent. This is a security boundary: `hyprctl` and Hyprland look for a `/`
// anywhere in a request to tell its parts apart, so text with one in it could count as another
// request (docs/contracts/module-interface.md §6, rule 2).
[[nodiscard]] std::optional<std::string> trialRequest(std::span<const core::StoredValue> values);

} // namespace hyprconfig::modules::hyprland
