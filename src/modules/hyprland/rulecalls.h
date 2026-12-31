#pragma once

#include "core/json.h"
#include "modules/hyprland/callfields.h"

#include <span>
#include <string_view>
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

// The names that `variables` can have. Everything that Hyprland starts gets them, and with some
// others every shell runs a command. So they are here too, and not only in the schema: a new one is
// a decision of both maintainers (§9).
[[nodiscard]] std::span<const std::string_view> agreedVariables();

// `variables`: one `hl.env` for each one. Any other name is left out, and so is a value that is no
// `environment-value`.
[[nodiscard]] std::vector<ItemCall> variableCalls(const core::json::Value &variables);

} // namespace hyprconfig::modules::hyprland
