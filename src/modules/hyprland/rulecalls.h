#pragma once

#include "core/json.h"
#include "modules/hyprland/callfields.h"

#include <vector>

// The calls for the rules and the environment variables (docs/contracts/hyprland-lists.md §8 and
// §9). None of them has a command: no `on_created_empty`, and never the third argument of `hl.env`,
// with which Hyprland puts the name of the variable into a shell command.
namespace hyprconfig::modules::hyprland {

// `window_rules`: one `hl.window_rule` for each rule, in the order of the list, because a later one
// wins. A rule that is off, is for no window or changes nothing is left out.
[[nodiscard]] std::vector<ItemCall> windowRuleCalls(const core::json::Value &rules);

// `workspace_rules`: one `hl.workspace_rule` for each rule that changes something.
[[nodiscard]] std::vector<ItemCall> workspaceRuleCalls(const core::json::Value &rules);

// `variables`: one `hl.env` for each one. The schema has a closed list of names. Here, one that
// can't be the name of a variable, or that the loader of programs reads (`LD_…`), is left out.
[[nodiscard]] std::vector<ItemCall> variableCalls(const core::json::Value &variables);

} // namespace hyprconfig::modules::hyprland
