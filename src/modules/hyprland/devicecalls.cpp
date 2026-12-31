#include "modules/hyprland/devicecalls.h"

#include "core/luacall.h"

#include <array>
#include <cstddef>

namespace hyprconfig::modules::hyprland {

namespace {

namespace json = core::json;
using core::LuaFields;
using core::LuaText;

// The schema says which of them a kind of device has. `kind` itself is not for Hyprland.
constexpr auto kSettings = std::to_array<CallField>({
    {.name = "enabled", .field = "enabled"},
    {.name = "sensitivity", .field = "sensitivity"},
    {.name = "accel_profile", .field = "accel_profile"},
    {.name = "left_handed", .field = "left_handed"},
    {.name = "natural_scroll", .field = "natural_scroll"},
    {.name = "scroll_factor", .field = "scroll_factor"},
    {.name = "tap_to_click", .field = "tap_to_click"},
    {.name = "tap_and_drag", .field = "tap_and_drag"},
    {.name = "disable_while_typing", .field = "disable_while_typing"},
    {.name = "clickfinger_behavior", .field = "clickfinger_behavior"},
    {.name = "middle_button_emulation", .field = "middle_button_emulation"},
    {.name = "kb_layout", .field = "kb_layout"},
    {.name = "kb_variant", .field = "kb_variant"},
    {.name = "kb_options", .field = "kb_options"},
    {.name = "repeat_rate", .field = "repeat_rate"},
    {.name = "repeat_delay", .field = "repeat_delay"},
    {.name = "numlock_by_default", .field = "numlock_by_default"},
});

} // namespace

std::vector<ItemCall> deviceCalls(const json::Value &devices)
{
    std::vector<ItemCall> calls;
    for (std::size_t i = 0; i < devices.items().size(); ++i) {
        const json::Value &device = devices.items()[i];
        const json::Value *name = device.find("device");
        LuaFields settings;
        addFields(settings, device, kSettings);
        if (name == nullptr || settings.isEmpty()) {
            continue;
        }
        LuaFields fields;
        fields.add("name", *name).add(settings);
        calls.push_back(
            {.text = LuaText().add("hl.device(").add(fields.table()).add(")"), .item = i});
    }
    return calls;
}

} // namespace hyprconfig::modules::hyprland
