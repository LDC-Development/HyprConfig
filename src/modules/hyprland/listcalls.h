#pragma once

#include "core/json.h"
#include "core/luawriter.h"
#include "core/module.h"

#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// The calls that HyprConfig makes for the lists of Hyprland, such as `hl.monitor` for the monitors
// (docs/contracts/hyprland-lists.md).
//
// The schema only has names of its own for the lists, their fields and their values. Which function
// of Hyprland a list becomes, and the name that it gives each field, is only here and in the files
// next to this one, as fixed text (core/luacall.h).
namespace hyprconfig::modules::hyprland {

struct ListCall
{
    std::string text; // one line of Lua
    // The item that it is for. None when the value is no list.
    std::optional<core::RenderedItem> from = std::nullopt;
};

// All the calls for one list.
struct ListCalls
{
    std::vector<ListCall> calls;
    bool beforeOptions = false; // the file has them before `hl.config`
    // Fixed lines around the calls, for those that belong in a function. Empty without one.
    std::string_view opening;
    std::string_view closing;
};

// The calls for the values that are in the location `calls`: one entry for each list, in the order
// that the file has them (§2 there). The other values are left out. The core has checked them all,
// and they have exactly the fields that count (core::schema::withCountingFields()).
//
// Nothing for a list that is not known here, or a value that can't be written. Both are mistakes in
// the app.
[[nodiscard]] std::optional<std::vector<ListCalls>>
listCalls(std::span<const core::StoredValue> values);

// Whether Hyprland lists this item among its own things, once it has made the calls for it
// (core::Module::isListed()). `path` is that of the option.
[[nodiscard]] bool isListedByHyprland(std::span<const std::string> path,
                                      const core::json::Value &item);

// Whether the command in this item also runs while the screen is locked
// (core::Module::worksOnLockScreen()).
[[nodiscard]] bool runsOnLockScreen(std::span<const std::string> path,
                                    const core::json::Value &item);

} // namespace hyprconfig::modules::hyprland
