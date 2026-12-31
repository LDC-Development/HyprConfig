#include "modules/hyprland/rulecalls.h"

#include "core/luacall.h"
#include "core/luawriter.h"
#include "core/scalarcheck.h"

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
using core::LuaFields;
using core::LuaText;

// Which windows a rule is for.
constexpr auto kMatch = std::to_array<CallField>({
    {.name = "class", .field = "class"},
    {.name = "title", .field = "title"},
    {.name = "initial_class", .field = "initial_class"},
    {.name = "initial_title", .field = "initial_title"},
    {.name = "float", .field = "floating"},
    {.name = "fullscreen", .field = "fullscreen"},
    {.name = "pin", .field = "pinned"},
    {.name = "focus", .field = "focused"},
    {.name = "group", .field = "grouped"},
    {.name = "xwayland", .field = "xwayland"},
    {.name = "workspace", .field = "workspace"},
});

// Hyprland has the word `silent` after the workspace for a window that opens there without going to
// it.
MadeValue targetWorkspace(const json::Value &rule)
{
    const std::string workspace(textIn(rule, "workspace"));
    if (workspace.empty()) {
        return std::nullopt;
    }
    return json::Value::fromString(isTrue(rule, "silent") ? workspace + " silent" : workspace);
}

// Hyprland has both in one text: that of the window in use, and that of the others. With only one,
// it is for both.
MadeValue opacities(const json::Value &rule)
{
    const json::Value *active = rule.find("opacity");
    const json::Value *inactive = rule.find("inactive_opacity");
    if (active == nullptr && inactive == nullptr) {
        return std::nullopt;
    }
    std::optional<std::string> text =
        active != nullptr ? core::luaValue(*active) : std::optional<std::string>("1");
    const std::optional<std::string> other =
        inactive != nullptr ? core::luaValue(*inactive) : std::nullopt;
    if (!text.has_value()) {
        return std::nullopt;
    }
    return json::Value::fromString(other.has_value() ? *text + ' ' + *other : *std::move(text));
}

// Hyprland has them in one text, with spaces between.
MadeValue ignoredRequests(const json::Value &rule)
{
    const json::Value *requests = rule.find("ignore_requests");
    std::string text;
    if (requests != nullptr) {
        for (const json::Value &request : requests->items()) {
            text += text.empty() ? "" : " ";
            text += request.string();
        }
    }
    return text.empty() ? std::nullopt : std::optional(json::Value::fromString(std::move(text)));
}

constexpr auto kWindowEffects = std::to_array<CallField>({
    {.name = "float", .field = "float"},
    {.name = "fullscreen", .field = "fullscreen"},
    {.name = "maximize", .field = "maximize"},
    {.name = "center", .field = "center"},
    {.name = "pin", .field = "pin"},
    {.name = "size", .field = "size"},
    {.name = "move", .field = "position"},
    {.name = "workspace", .field = {}, .make = targetWorkspace},
    {.name = "monitor", .field = "monitor"},
    {.name = "opacity", .field = {}, .make = opacities},
    {.name = "rounding", .field = "rounding"},
    {.name = "border_size", .field = "border_size"},
    {.name = "border_color", .field = "border_color"},
    {.name = "no_blur", .field = "no_blur"},
    {.name = "no_shadow", .field = "no_shadow"},
    {.name = "no_dim", .field = "no_dim"},
    {.name = "no_anim", .field = "no_animation"},
    {.name = "dim_around", .field = "dim_around"},
    {.name = "no_focus", .field = "no_focus"},
    {.name = "no_initial_focus", .field = "no_initial_focus"},
    {.name = "stay_focused", .field = "stay_focused"},
    {.name = "keep_aspect_ratio", .field = "keep_aspect_ratio"},
    {.name = "persistent_size", .field = "persistent_size"},
    {.name = "no_screen_share", .field = "no_screen_share"},
    {.name = "immediate", .field = "allow_tearing"},
    {.name = "idle_inhibit", .field = "idle_inhibit"},
    {.name = "suppress_event", .field = {}, .make = ignoredRequests},
});

constexpr auto kWorkspaceEffects = std::to_array<CallField>({
    {.name = "monitor", .field = "monitor"},
    {.name = "default", .field = "default"},
    {.name = "persistent", .field = "persistent"},
    {.name = "default_name", .field = "name"},
    {.name = "layout", .field = "layout"},
    {.name = "gaps_in", .field = "gaps_in"},
    {.name = "gaps_out", .field = "gaps_out"},
    {.name = "border_size", .field = "border_size"},
    {.name = "no_border", .field = "no_border"},
    {.name = "no_rounding", .field = "no_rounding"},
    {.name = "no_shadow", .field = "no_shadow"},
});

// None of these makes a program load code from a file, or look for programs in another place.
constexpr auto kVariables = std::to_array<std::string_view>({
    "XCURSOR_THEME",
    "XCURSOR_SIZE",
    "HYPRCURSOR_THEME",
    "HYPRCURSOR_SIZE",
    "QT_QPA_PLATFORM",
    "QT_QPA_PLATFORMTHEME",
    "QT_STYLE_OVERRIDE",
    "QT_SCALE_FACTOR",
    "QT_AUTO_SCREEN_SCALE_FACTOR",
    "QT_WAYLAND_DISABLE_WINDOWDECORATION",
    "GDK_BACKEND",
    "GDK_SCALE",
    "GDK_DPI_SCALE",
    "GTK_THEME",
    "SDL_VIDEODRIVER",
    "CLUTTER_BACKEND",
    "ELECTRON_OZONE_PLATFORM_HINT",
    "MOZ_ENABLE_WAYLAND",
    "LIBVA_DRIVER_NAME",
    "NVD_BACKEND",
    "GBM_BACKEND",
    "__GLX_VENDOR_LIBRARY_NAME",
    "__GL_GSYNC_ALLOWED",
    "__GL_VRR_ALLOWED",
});

} // namespace

std::vector<ItemCall> windowRuleCalls(const json::Value &rules)
{
    std::vector<ItemCall> calls;
    for (std::size_t i = 0; i < rules.items().size(); ++i) {
        const json::Value &rule = rules.items()[i];
        const json::Value *enabled = rule.find("enabled");
        const json::Value *match = rule.find("match");
        if (match == nullptr || (enabled != nullptr && !enabled->boolean())) {
            continue;
        }
        LuaFields windows;
        addFields(windows, *match, kMatch);
        LuaFields effects;
        addFields(effects, rule, kWindowEffects);
        if (windows.isEmpty() || effects.isEmpty()) {
            continue; // without a match, Hyprland would not know the windows
        }
        LuaFields fields;
        fields.add("match", windows.table()).add(effects);
        calls.push_back({
            .text = LuaText().add("hl.window_rule(").add(fields.table()).add(")"),
            .item = i,
        });
    }
    return calls;
}

std::vector<ItemCall> workspaceRuleCalls(const json::Value &rules)
{
    std::vector<ItemCall> calls;
    for (std::size_t i = 0; i < rules.items().size(); ++i) {
        const json::Value &rule = rules.items()[i];
        const json::Value *workspace = rule.find("workspace");
        LuaFields effects;
        addFields(effects, rule, kWorkspaceEffects);
        if (workspace == nullptr || effects.isEmpty()) {
            continue;
        }
        LuaFields fields;
        fields.add("workspace", *workspace).add(effects);
        calls.push_back({
            .text = LuaText().add("hl.workspace_rule(").add(fields.table()).add(")"),
            .item = i,
        });
    }
    return calls;
}

std::span<const std::string_view> agreedVariables()
{
    return kVariables;
}

std::vector<ItemCall> variableCalls(const json::Value &variables)
{
    std::vector<ItemCall> calls;
    for (std::size_t i = 0; i < variables.items().size(); ++i) {
        const json::Value &variable = variables.items()[i];
        const json::Value *name = variable.find("name");
        const json::Value *value = variable.find("value");
        if (name == nullptr || value == nullptr ||
            std::ranges::find(kVariables, name->string()) == kVariables.end() ||
            !core::schema::isEnvironmentValue(value->string())) {
            continue;
        }
        calls.push_back({
            .text = LuaText().add("hl.env(").add(*name).add(", ").add(*value).add(")"),
            .item = i,
        });
    }
    return calls;
}

} // namespace hyprconfig::modules::hyprland
