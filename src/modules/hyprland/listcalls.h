#pragma once

#include "core/luawriter.h"

#include <optional>
#include <span>
#include <string>
#include <vector>

// The calls that HyprConfig makes for the lists of Hyprland, such as `hl.monitor` for the monitors
// (docs/contracts/hyprland-lists.md).
//
// The schema only has names of its own for the lists, their fields and their values. Which function
// of Hyprland a list becomes, and the name that it gives each field, is only here, as fixed text
// (core/luacall.h).
namespace hyprconfig::modules::hyprland {

// The calls for the values that are in the location `calls`: one entry for each list, in the order
// that the file has them (§2 there), with one line of Lua for each call. The other values are left
// out. The core has checked them all, and they have exactly the fields that count
// (core::schema::withCountingFields()).
//
// Nothing for a list that is not known here, or a value that can't be written. Both are mistakes in
// the app.
[[nodiscard]] std::optional<std::vector<std::vector<std::string>>>
listCalls(std::span<const core::StoredValue> values);

} // namespace hyprconfig::modules::hyprland
