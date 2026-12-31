#include "modules/hyprland/listcalls.h"

#include "core/luacall.h"
#include "modules/hyprland/animationcalls.h"
#include "modules/hyprland/callfields.h"
#include "modules/hyprland/commandcalls.h"
#include "modules/hyprland/devicecalls.h"
#include "modules/hyprland/gesturecalls.h"
#include "modules/hyprland/hyprland.h"
#include "modules/hyprland/rulecalls.h"
#include "modules/hyprland/shortcutcalls.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <string_view>
#include <utility>

namespace hyprconfig::modules::hyprland {

namespace {

namespace json = core::json;
using core::LuaCode;
using core::LuaFields;
using core::LuaText;
using core::StoredValue;

// Always written, and on when the item does not say: Hyprland joins this call with one of the
// user's own files, which may have turned the monitor off.
MadeValue isOff(const json::Value &monitor)
{
    const json::Value *enabled = monitor.find("enabled");
    return json::Value::fromBoolean(enabled != nullptr && !enabled->boolean());
}

std::vector<ItemCall> monitorCalls(const json::Value &monitors)
{
    static constexpr auto kFields = std::to_array<CallField>({
        {.name = "output", .field = "monitor"},
        {.name = "disabled", .field = {}, .make = isOff},
        {.name = "mode", .field = "mode"},
        {.name = "position", .field = "position"},
        {.name = "scale", .field = "scale"},
        {.name = "transform", .field = "rotation"},
        {.name = "mirror", .field = "mirror"},
        {.name = "vrr", .field = "vrr"},
        {.name = "bitdepth", .field = "bit_depth"},
    });
    std::vector<ItemCall> calls;
    for (std::size_t i = 0; i < monitors.items().size(); ++i) {
        LuaFields fields;
        addFields(fields, monitors.items()[i], kFields);
        calls.push_back(
            {.text = LuaText().add("hl.monitor(").add(fields.table()).add(")"), .item = i});
    }
    return calls;
}

struct List
{
    std::string_view key; // the last one of its path, after `calls`
    std::vector<ItemCall> (*calls)(const json::Value &value);
    // Whether Hyprland lists an item among its own things. Null when it always does.
    bool (*isListed)(const json::Value &item) = nullptr;
    // Whether the command of an item runs on the lock screen. Null when none does.
    bool (*onLockScreen)(const json::Value &item) = nullptr;
    bool beforeOptions = false;
    LuaCode opening = ""; // of the function that has the calls
    LuaCode closing = "";
};

// In the order of the file. The variables come first, for all that Hyprland starts after them.
constexpr auto kLists = std::to_array<List>({
    {.key = "variables", .calls = variableCalls, .beforeOptions = true},
    {.key = "animation_speed", .calls = animationSpeedCalls},
    {.key = "animations", .calls = animationCalls}, // these take the place of the ones above
    {.key = "monitors", .calls = monitorCalls},
    {.key = kDevicesKey, .calls = deviceCalls},
    {.key = "workspace_rules", .calls = workspaceRuleCalls},
    {.key = "window_rules", .calls = windowRuleCalls},
    {.key = "gestures", .calls = gestureCalls},
    {
        .key = kShortcutsKey,
        .calls = shortcutCalls,
        .isListed = isShortcutListed,
        .onLockScreen = worksOnLockScreen,
    },
    {
        .key = "startup_programs",
        .calls = startupCalls,
        .opening = kStartupOpening,
        .closing = kStartupClosing,
    },
});

// The list without the commands that nobody asked the user about, or nothing when it has none of
// these. So a schema that is wrong can't bring one in: with another format, a command would only be
// a text to the core.
std::optional<json::Value> withoutUnasked(const StoredValue &list)
{
    const auto items = list.value.items();
    const auto hasOne = [](const json::Value &item) { return item.find(kCommandField) != nullptr; };
    if (list.commandField == kCommandField || std::ranges::none_of(items, hasOne)) {
        return std::nullopt;
    }
    std::vector<json::Value> others;
    for (const json::Value &item : items) {
        std::vector<json::Member> members;
        for (const json::Member &member : item.members()) {
            if (member.key != kCommandField) {
                members.push_back({.key = member.key, .value = member.value.clone()});
            }
        }
        others.push_back(
            json::Value::fromMembers(std::move(members)).value_or(json::Value::fromItems({})));
    }
    return json::Value::fromItems(std::move(others));
}

// The place of its list in kLists, or nothing.
std::optional<std::size_t> listAt(std::span<const std::string> path)
{
    if (path.size() != 2 || path.front() != kCallsKey) {
        return std::nullopt;
    }
    const auto *const found = std::ranges::find(kLists, path.back(), &List::key);
    return found != kLists.end() ? std::optional<std::size_t>(found - kLists.begin())
                                 : std::nullopt;
}

} // namespace

std::optional<std::vector<ListCalls>> listCalls(std::span<const core::StoredValue> values)
{
    std::array<std::optional<std::size_t>, kLists.size()> found; // the value of each list
    for (std::size_t i = 0; i < values.size(); ++i) {
        if (values[i].location != kCallsLocation) {
            continue;
        }
        const std::optional<std::size_t> list = listAt(values[i].path);
        if (!list.has_value()) {
            return std::nullopt;
        }
        found.at(*list) = i;
    }
    std::vector<ListCalls> lists;
    for (std::size_t i = 0; i < kLists.size(); ++i) {
        const std::optional<std::size_t> &at = found.at(i);
        if (!at.has_value()) {
            continue;
        }
        ListCalls &own = lists.emplace_back();
        own.beforeOptions = kLists.at(i).beforeOptions;
        own.opening = kLists.at(i).opening.text();
        own.closing = kLists.at(i).closing.text();
        const std::optional<json::Value> asked = withoutUnasked(values[*at]);
        for (const auto &[call, item] :
             kLists.at(i).calls(asked.has_value() ? *asked : values[*at].value)) {
            const std::optional<std::string> &text = call.text();
            if (!text.has_value()) {
                return std::nullopt;
            }
            own.calls.push_back({.text = *text});
            if (item.has_value()) {
                own.calls.back().from = {.value = *at, .item = *item};
            }
        }
    }
    return lists;
}

bool isListedByHyprland(std::span<const std::string> path, const json::Value &item)
{
    const std::optional<std::size_t> list = listAt(path);
    return !list.has_value() || kLists.at(*list).isListed == nullptr ||
           kLists.at(*list).isListed(item);
}

bool runsOnLockScreen(std::span<const std::string> path, const json::Value &item)
{
    const std::optional<std::size_t> list = listAt(path);
    return list.has_value() && kLists.at(*list).onLockScreen != nullptr &&
           kLists.at(*list).onLockScreen(item);
}

} // namespace hyprconfig::modules::hyprland
