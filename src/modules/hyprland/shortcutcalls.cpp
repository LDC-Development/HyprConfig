#include "modules/hyprland/shortcutcalls.h"

#include "core/luacall.h"
#include "modules/hyprland/callfields.h"
#include "modules/hyprland/commandcalls.h"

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

// The action that only takes away what is set elsewhere.
constexpr std::string_view kNothing = "nothing";

MadeValue specialWorkspace(const json::Value &item)
{
    const std::string_view name = textIn(item, "special");
    return json::Value::fromString(name.empty() ? "special" : "special:" + std::string(name));
}

// How Hyprland names the monitor that `to` means: `l`, `+1` or its own name. Nothing for a named
// one without a name.
MadeValue monitorSelector(const json::Value &item)
{
    static constexpr auto kPlaces = std::to_array<std::pair<std::string_view, std::string_view>>({
        {"left", "l"},
        {"right", "r"},
        {"up", "u"},
        {"down", "d"},
        {"next", "+1"},
        {"previous", "-1"},
    });
    const std::string_view to = textIn(item, "to");
    const auto *const place =
        std::ranges::find(kPlaces, to, &std::pair<std::string_view, std::string_view>::first);
    const std::string_view selector =
        place != kPlaces.end() ? place->second : textIn(item, "monitor");
    return selector.empty() ? std::nullopt
                            : std::optional(json::Value::fromString(std::string(selector)));
}

// An action whose whole call is always the same.
struct PlainAction
{
    std::string_view name; // in the schema
    LuaCode call;
};

constexpr auto kPlainActions = std::to_array<PlainAction>({
    {.name = "close_window", .call = "hl.dsp.window.close()"},
    {.name = "kill_window", .call = "hl.dsp.window.kill()"},
    {.name = "center_window", .call = "hl.dsp.window.center()"},
    {.name = "raise_window", .call = "hl.dsp.window.bring_to_top()"},
    {.name = "drag_window", .call = "hl.dsp.window.drag()"},
    {.name = "drag_window_edge", .call = "hl.dsp.window.resize()"},
    {.name = "focus_next_window", .call = "hl.dsp.window.cycle_next({ next = true })"},
    {.name = "focus_previous_window", .call = "hl.dsp.window.cycle_next({ next = false })"},
    {.name = "focus_last_window", .call = "hl.dsp.focus({ last = true })"},
    {.name = "focus_urgent_window", .call = "hl.dsp.focus({ urgent_or_last = true })"},
    {.name = "toggle_group", .call = "hl.dsp.group.toggle()"},
    {.name = "focus_next_in_group", .call = "hl.dsp.group.next()"},
    {.name = "focus_previous_in_group", .call = "hl.dsp.group.prev()"},
    {.name = "move_out_of_group", .call = "hl.dsp.window.move({ out_of_group = true })"},
    {.name = "log_out", .call = "hl.dsp.exit()"},
});

// An action that gets a table with values of the item. It needs each of them.
struct TableAction
{
    std::string_view name;
    LuaCode function;
    CallField first;
    CallField second = {}; // without a name when there is only one
    LuaCode more = "";     // the rest of the table, the same for every item
};

constexpr CallField kState{.name = "action", .field = "state"};
constexpr CallField kDirection{.name = "direction", .field = "direction"};
constexpr CallField kFollow{.name = "follow", .field = "follow"};
constexpr CallField kMonitor{.name = "monitor", .field = {}, .make = monitorSelector};
constexpr CallField kWorkspace{.name = "workspace", .field = "workspace"};
constexpr CallField kSpecial{.name = "workspace", .field = {}, .make = specialWorkspace};
constexpr CallField kX{.name = "x", .field = "x"};
constexpr CallField kY{.name = "y", .field = "y"};

constexpr auto kTableActions = std::to_array<TableAction>({
    {.name = "float_window", .function = "hl.dsp.window.float", .first = kState},
    {
        .name = "fullscreen",
        .function = "hl.dsp.window.fullscreen",
        .first = {.name = "mode", .field = "size"},
    },
    {.name = "pin_window", .function = "hl.dsp.window.pin", .first = kState},
    {
        .name = "resize_window",
        .function = "hl.dsp.window.resize",
        .first = kX,
        .second = kY,
        .more = ", relative = true",
    },
    {
        .name = "move_window_by",
        .function = "hl.dsp.window.move",
        .first = kX,
        .second = kY,
        .more = ", relative = true",
    },
    {.name = "focus_direction", .function = "hl.dsp.focus", .first = kDirection},
    {.name = "move_window", .function = "hl.dsp.window.move", .first = kDirection},
    {.name = "swap_window", .function = "hl.dsp.window.swap", .first = kDirection},
    {.name = "go_to_workspace", .function = "hl.dsp.focus", .first = kWorkspace},
    {
        .name = "move_to_workspace",
        .function = "hl.dsp.window.move",
        .first = kWorkspace,
        .second = kFollow,
    },
    {
        .name = "move_to_special_workspace",
        .function = "hl.dsp.window.move",
        .first = kSpecial,
        .second = kFollow,
    },
    {.name = "focus_monitor", .function = "hl.dsp.focus", .first = kMonitor},
    {
        .name = "move_to_monitor",
        .function = "hl.dsp.window.move",
        .first = kMonitor,
        .second = kFollow,
    },
    {.name = "move_workspace_to_monitor", .function = "hl.dsp.workspace.move", .first = kMonitor},
    {
        .name = "move_into_group",
        .function = "hl.dsp.window.move",
        .first = {.name = "into_group", .field = "direction"},
    },
    {.name = "screens", .function = "hl.dsp.dpms", .first = kState},
});

// An action that gets one text of the item, and no table.
struct TextAction
{
    std::string_view name;
    LuaCode function;
    std::string_view field;
    bool needed = true;
};

constexpr auto kTextActions = std::to_array<TextAction>({
    {
        .name = "toggle_special_workspace",
        .function = "hl.dsp.workspace.toggle_special",
        .field = "special",
        .needed = false, // the one without a name
    },
    {.name = "layout_command", .function = "hl.dsp.layout", .field = "layout_command"},
    {.name = "global_shortcut", .function = "hl.dsp.global", .field = "app_shortcut"},
});

std::optional<LuaText> tableCall(const TableAction &action, const json::Value &item)
{
    const MadeValue first = valueFor(action.first, item);
    if (!first.has_value()) {
        return std::nullopt;
    }
    LuaText call;
    call.add(action.function).add("({ ").add(action.first.name).add(" = ").add(*first);
    if (!action.second.name.text().empty()) {
        const MadeValue second = valueFor(action.second, item);
        if (!second.has_value()) {
            return std::nullopt;
        }
        call.add(", ").add(action.second.name).add(" = ").add(*second);
    }
    call.add(action.more).add(" })");
    return call;
}

std::optional<LuaText> textCall(const TextAction &action, const json::Value &item)
{
    const json::Value *text = item.find(action.field);
    if (text == nullptr && action.needed) {
        return std::nullopt;
    }
    LuaText call;
    call.add(action.function).add("(");
    if (text != nullptr) {
        call.add(*text);
    }
    call.add(")");
    return call;
}

// What the shortcut does, as Hyprland's `hl.bind` takes it. Nothing for an action that is not known
// here, or without a value that it needs.
std::optional<LuaText> actionCall(const json::Value &item)
{
    const std::string_view name = textIn(item, "action");
    if (name == "run_command") {
        return runCommandCall(item);
    }
    if (const auto *plain = std::ranges::find(kPlainActions, name, &PlainAction::name);
        plain != kPlainActions.end()) {
        return LuaText().add(plain->call);
    }
    if (const auto *table = std::ranges::find(kTableActions, name, &TableAction::name);
        table != kTableActions.end()) {
        return tableCall(*table, item);
    }
    const auto *text = std::ranges::find(kTextActions, name, &TextAction::name);
    return text != kTextActions.end() ? textCall(*text, item) : std::nullopt;
}

LuaFields optionsOf(const json::Value &item)
{
    const std::string_view action = textIn(item, "action");
    const std::string_view trigger = textIn(item, "trigger");
    const auto yes = LuaText().add("true");
    LuaFields options;
    if (action == "drag_window" || action == "drag_window_edge") {
        options.add("mouse", yes); // Hyprland takes none of the next ones with it
    } else {
        if (trigger == "repeat") {
            options.add("repeating", yes);
        } else if (trigger == "release") {
            options.add("release", yes);
        } else if (trigger == "hold") {
            options.add("long_press", yes);
        }
        if (isTrue(item, "locked")) {
            options.add("locked", yes);
        }
    }
    if (const json::Value *description = item.find("description")) {
        options.add("description", *description);
    }
    return options;
}

// The parts of a key combination: its modifiers, and the key at the end.
std::vector<std::string> partsOf(std::string_view keys)
{
    constexpr std::string_view kBetween = " + ";
    std::vector<std::string> parts;
    for (std::size_t end = keys.find(kBetween); end != std::string_view::npos;
         end = keys.find(kBetween)) {
        parts.emplace_back(keys.substr(0, end));
        keys.remove_prefix(end + kBetween.size());
    }
    parts.emplace_back(keys);
    return parts;
}

// Hyprland compares the text of the keys, and the user can have written the modifiers in any order.
// So there is one call for each order: at most 24, with four modifiers.
std::vector<LuaText> unbindCalls(std::string_view keys)
{
    std::vector<std::string> modifiers = partsOf(keys);
    const std::string key = std::move(modifiers.back());
    modifiers.pop_back();
    std::ranges::sort(modifiers);
    std::vector<LuaText> calls;
    do {
        std::string text;
        for (const std::string &modifier : modifiers) {
            text += modifier + " + ";
        }
        calls.push_back(
            LuaText().add("hl.unbind(").add(json::Value::fromString(text + key)).add(")"));
    } while (std::ranges::next_permutation(modifiers).found);
    return calls;
}

} // namespace

std::vector<ItemCall> shortcutCalls(const json::Value &shortcuts)
{
    std::vector<ItemCall> calls;
    for (std::size_t i = 0; i < shortcuts.items().size(); ++i) {
        const json::Value &item = shortcuts.items()[i];
        const json::Value *keys = item.find("keys");
        const bool onlyOff = textIn(item, "action") == kNothing;
        const std::optional<LuaText> action = actionCall(item);
        if (keys == nullptr || (!onlyOff && !action.has_value())) {
            continue; // nothing of it: it would only take away what is set elsewhere
        }
        if (onlyOff || isTrue(item, "replaces")) {
            for (LuaText &call : unbindCalls(keys->string())) {
                calls.push_back({.text = std::move(call), .item = i});
            }
        }
        if (!action.has_value()) {
            continue;
        }
        LuaText bind;
        bind.add("hl.bind(").add(*keys).add(", ").add(*action);
        if (const LuaFields options = optionsOf(item); !options.isEmpty()) {
            bind.add(", ").add(options.table());
        }
        calls.push_back({.text = std::move(bind.add(")")), .item = i});
    }
    return calls;
}

bool isShortcutListed(const json::Value &shortcut)
{
    return textIn(shortcut, "action") != kNothing;
}

bool worksOnLockScreen(const json::Value &shortcut)
{
    return isTrue(shortcut, "locked");
}

} // namespace hyprconfig::modules::hyprland
