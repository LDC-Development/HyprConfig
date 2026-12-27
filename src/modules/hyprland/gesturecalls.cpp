#include "modules/hyprland/gesturecalls.h"

#include "core/luacall.h"
#include "modules/hyprland/callfields.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>

namespace hyprconfig::modules::hyprland {

namespace {

namespace json = core::json;
using core::LuaCode;
using core::LuaFields;
using core::LuaText;

// How many directions a gesture covers: one, both ways of a line, or all.
struct Direction
{
    std::string_view name; // in the schema
    LuaCode word;          // for Hyprland
    int width = 0;
};

constexpr auto kDirections = std::to_array<Direction>({
    {.name = "left", .word = "\"left\"", .width = 1},
    {.name = "right", .word = "\"right\"", .width = 1},
    {.name = "up", .word = "\"up\"", .width = 1},
    {.name = "down", .word = "\"down\"", .width = 1},
    {.name = "pinch_in", .word = "\"pinchin\"", .width = 1},
    {.name = "pinch_out", .word = "\"pinchout\"", .width = 1},
    {.name = "horizontal", .word = "\"horizontal\"", .width = 2},
    {.name = "vertical", .word = "\"vertical\"", .width = 2},
    {.name = "pinch", .word = "\"pinch\"", .width = 2},
    {.name = "swipe", .word = "\"swipe\"", .width = 4},
});

struct Modifier
{
    std::string_view name;
    LuaCode word;
};

constexpr auto kModifiers = std::to_array<Modifier>({
    {.name = "super", .word = "\"SUPER\""},
    {.name = "ctrl", .word = "\"CTRL\""},
    {.name = "alt", .word = "\"ALT\""},
    {.name = "shift", .word = "\"SHIFT\""},
});

// For `float`, Hyprland takes `float` and `tile`, and anything else is both in turn.
MadeValue floatMode(const json::Value &item)
{
    const std::string_view state = textIn(item, "state");
    if (state == "on" || state == "off") {
        return json::Value::fromString(state == "on" ? "float" : "tile");
    }
    return std::nullopt;
}

MadeValue fullscreenMode(const json::Value &item)
{
    return json::Value::fromString(textIn(item, "size") == "maximized" ? "maximize" : "fullscreen");
}

struct Action
{
    std::string_view name; // in the schema
    LuaCode word;          // for Hyprland
    CallField more = {};   // a value of the item that goes with it, when it has one
};

constexpr auto kActions = std::to_array<Action>({
    {.name = "workspace", .word = "\"workspace\""},
    {
        .name = "special_workspace",
        .word = "\"special\"",
        .more = {.name = "workspace_name", .field = "special"},
    },
    {.name = "move_window", .word = "\"move\""},
    {.name = "resize_window", .word = "\"resize\""},
    {.name = "close_window", .word = "\"close\""},
    {
        .name = "float_window",
        .word = "\"float\"",
        .more = {.name = "mode", .field = {}, .make = floatMode},
    },
    {
        .name = "fullscreen",
        .word = "\"fullscreen\"",
        .more = {.name = "mode", .field = {}, .make = fullscreenMode},
    },
    {
        .name = "zoom",
        .word = "\"cursor_zoom\"",
        .more = {.name = "zoom_level", .field = "zoom"},
    },
    {.name = "scroll", .word = "\"scroll_move\""},
});

} // namespace

std::vector<ItemCall> gestureCalls(const json::Value &gestures)
{
    std::vector<std::pair<int, ItemCall>> calls; // with the width of the direction
    for (std::size_t i = 0; i < gestures.items().size(); ++i) {
        const json::Value &item = gestures.items()[i];
        const json::Value *fingers = item.find("fingers");
        const auto *const direction =
            std::ranges::find(kDirections, textIn(item, "direction"), &Direction::name);
        const auto *const action =
            std::ranges::find(kActions, textIn(item, "action"), &Action::name);
        if (fingers == nullptr || direction == kDirections.end() || action == kActions.end()) {
            continue;
        }
        LuaFields fields;
        fields.add("fingers", *fingers);
        fields.add("direction", LuaText().add(direction->word));
        if (const auto *const modifier =
                std::ranges::find(kModifiers, textIn(item, "modifier"), &Modifier::name);
            modifier != kModifiers.end()) {
            fields.add("mods", LuaText().add(modifier->word));
        }
        fields.add("action", LuaText().add(action->word));
        if (const MadeValue more = valueFor(action->more, item)) {
            fields.add(action->more.name, *more);
        }
        if (const json::Value *speed = item.find("speed")) {
            fields.add("scale", *speed);
        }
        calls.emplace_back(
            direction->width,
            ItemCall{.text = LuaText().add("hl.gesture(").add(fields.table()).add(")"), .item = i});
    }
    std::ranges::stable_sort(calls, {}, &std::pair<int, ItemCall>::first);
    std::vector<ItemCall> sorted;
    sorted.reserve(calls.size());
    for (auto &[width, call] : calls) {
        sorted.push_back(std::move(call));
    }
    return sorted;
}

} // namespace hyprconfig::modules::hyprland
