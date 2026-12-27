#pragma once

#include "core/json.h"
#include "core/luacall.h"

#include <cstddef>
#include <optional>
#include <span>
#include <string_view>

// How an item of a list becomes the fields of a call. For the files that write one list each
// (listcalls.h): the names that Hyprland gives the fields are fixed text there.
namespace hyprconfig::modules::hyprland {

// A call for one item of a list.
struct ItemCall
{
    core::LuaText text;
    std::optional<std::size_t> item = std::nullopt; // index in the list. None for one number
};

using MadeValue = std::optional<core::json::Value>;

// One field of a call: what Hyprland calls it, and where its value comes from.
struct CallField
{
    core::LuaCode name = "";
    std::string_view field; // the field of the item that has the value as Hyprland takes it
    // Or, with an empty `field`, what makes the value from the item, when Hyprland wants another.
    MadeValue (*make)(const core::json::Value &item) = nullptr;
};

// The value for `field`, or nothing when the item has none.
[[nodiscard]] MadeValue valueFor(const CallField &field, const core::json::Value &item);

// Adds the fields that the item has a value for. Whether it had one for all of them.
bool addFields(core::LuaFields &call, const core::json::Value &item,
               std::span<const CallField> fields);

// The text in a field of the item. Empty when there is none.
[[nodiscard]] std::string_view textIn(const core::json::Value &item, std::string_view field);

// Whether the field of the item is there and true.
[[nodiscard]] bool isTrue(const core::json::Value &item, std::string_view field);

} // namespace hyprconfig::modules::hyprland
