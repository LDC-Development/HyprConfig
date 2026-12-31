#pragma once

#include "core/json.h"
#include "core/module.h"

#include <cstddef>
#include <optional>
#include <string_view>
#include <vector>

// Reading what `hyprctl` lists: the shortcuts, the connected devices, and what running programs
// offer (docs/hyprland-module.md §5). It is text from another program, so what is not exactly as
// expected is not used. Hyprland escapes these texts, unlike the values of options
// (optionanswer.h).
namespace hyprconfig::modules::hyprland {

// The most that is read from one list. A shortcut takes about 500 bytes.
inline constexpr std::size_t kMaxListBytes = std::size_t{1024} * 1024;

// The answer to `binds`: the shortcuts in the form of the option `shortcuts`, each with only its
// `keys` and a `description`. Those that this form can't say are left out: with a modifier that it
// does not have, in a submap, or on any key. Nothing when the answer is no such list.
//
// A shortcut without a description has the name of its action there, if Hyprland tells it (0.57).
[[nodiscard]] std::optional<core::json::Value> readShortcuts(std::string_view output);

// The answer to `globalshortcuts`. Nothing when it is no such list.
[[nodiscard]] std::optional<std::vector<core::GlobalShortcut>>
readGlobalShortcuts(std::string_view output);

// The answer to `devices`: the mice, touchpads and keyboards. Empty when it is something else.
// Hyprland lists touchpads as mice, so those are told apart by their names.
[[nodiscard]] std::vector<core::InputDevice> readDevices(std::string_view output);

// Those of the errors in the answer to `configerrors` that are about HyprConfig's own file.
[[nodiscard]] std::vector<core::OutsideAnswer::Refused> readRefused(std::string_view output);

} // namespace hyprconfig::modules::hyprland
