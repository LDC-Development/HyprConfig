#include "modules/hyprland/animationcalls.h"

#include "core/luacall.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace hyprconfig::modules::hyprland {

namespace {

namespace json = core::json;
using core::LuaCode;
using core::LuaFields;
using core::LuaText;

// Three digits after the point are more than anybody can see.
json::Value rounded(double number)
{
    constexpr double kParts = 1000;
    return json::Value::fromNumber(std::round(number * kParts) / kParts);
}

// ---- the speed of all of them ------------------------------------------------------------------

// The curves of `example/hyprland.lua` in Hyprland's source, the same in 0.56 and 0.57.
constexpr auto kExampleCurves = std::to_array<LuaCode>({
    R"(hl.curve("hyprconfig_quint", { type = "bezier", points = { { 0.23, 1 }, { 0.32, 1 } } }))",
    R"(hl.curve("hyprconfig_even", { type = "bezier", points = { { 0, 0 }, { 1, 1 } } }))",
    R"(hl.curve("hyprconfig_almost", { type = "bezier", points = { { 0.5, 0.5 }, { 0.75, 1 } } }))",
    R"(hl.curve("hyprconfig_quick", { type = "bezier", points = { { 0.15, 0 }, { 0.1, 1 } } }))",
});
constexpr LuaCode kDefault = R"(bezier = "default")";
constexpr LuaCode kQuint = R"(bezier = "hyprconfig_quint")";
constexpr LuaCode kEven = R"(bezier = "hyprconfig_even")";
constexpr LuaCode kAlmost = R"(bezier = "hyprconfig_almost")";
constexpr LuaCode kQuick = R"(bezier = "hyprconfig_quick")";
constexpr LuaCode kSpring = R"(spring = "hyprconfig_spring")";
constexpr double kStiffness = 238.1191;
constexpr double kDamping = 24.21279333;

// An animation of that file. The texts are Lua.
struct Example
{
    LuaCode animation;
    double duration = 0; // in tenths of a second, as in Hyprland
    LuaCode curve;
    LuaCode style = "";
};

constexpr LuaCode kPopin = R"(, style = "popin 87%")";
constexpr LuaCode kFade = R"(, style = "fade")";
constexpr auto kExamples = std::to_array<Example>({
    {.animation = R"("global")", .duration = 10, .curve = kDefault},
    {.animation = R"("monitorAdded")", .duration = 10, .curve = kDefault}, // as `global`
    {.animation = R"("border")", .duration = 5.39, .curve = kQuint},
    {.animation = R"("windows")", .duration = 4.79, .curve = kSpring},
    {.animation = R"("windowsMove")", .duration = 4.79, .curve = kSpring}, // as `windows`
    {.animation = R"("windowsIn")", .duration = 4.1, .curve = kSpring, .style = kPopin},
    {.animation = R"("windowsOut")", .duration = 1.49, .curve = kEven, .style = kPopin},
    {.animation = R"("fade")", .duration = 3.03, .curve = kQuick},
    {.animation = R"("fadeSwitch")", .duration = 3.03, .curve = kQuick}, // the next ones as `fade`
    {.animation = R"("fadeShadow")", .duration = 3.03, .curve = kQuick},
    {.animation = R"("fadeGlow")", .duration = 3.03, .curve = kQuick},
    {.animation = R"("fadeDim")", .duration = 3.03, .curve = kQuick},
    {.animation = R"("fadeLayers")", .duration = 3.03, .curve = kQuick},
    {.animation = R"("fadePopups")", .duration = 3.03, .curve = kQuick},
    {.animation = R"("fadePopupsIn")", .duration = 3.03, .curve = kQuick},
    {.animation = R"("fadePopupsOut")", .duration = 3.03, .curve = kQuick},
    {.animation = R"("fadeDpms")", .duration = 3.03, .curve = kQuick},
    {.animation = R"("fadeIn")", .duration = 1.73, .curve = kAlmost},
    {.animation = R"("fadeOut")", .duration = 1.46, .curve = kAlmost},
    {.animation = R"("fadeLayersIn")", .duration = 1.79, .curve = kAlmost},
    {.animation = R"("fadeLayersOut")", .duration = 1.39, .curve = kAlmost},
    {.animation = R"("layers")", .duration = 3.81, .curve = kQuint},
    {.animation = R"("layersIn")", .duration = 4, .curve = kQuint, .style = kFade},
    {.animation = R"("layersOut")", .duration = 1.5, .curve = kEven, .style = kFade},
    {.animation = R"("workspaces")", .duration = 1.94, .curve = kAlmost, .style = kFade},
    {.animation = R"("workspacesIn")", .duration = 1.21, .curve = kAlmost, .style = kFade},
    {.animation = R"("workspacesOut")", .duration = 1.94, .curve = kAlmost, .style = kFade},
    // The next ones as `workspaces`.
    {.animation = R"("specialWorkspace")", .duration = 1.94, .curve = kAlmost, .style = kFade},
    {.animation = R"("specialWorkspaceIn")", .duration = 1.94, .curve = kAlmost, .style = kFade},
    {.animation = R"("specialWorkspaceOut")", .duration = 1.94, .curve = kAlmost, .style = kFade},
    {.animation = R"("zoomFactor")", .duration = 7, .curve = kQuick},
});

// ---- one of them -------------------------------------------------------------------------------

// A curve that the user can pick by name.
struct CommonCurve
{
    std::string_view curve; // in the schema
    LuaCode definition;     // empty when Hyprland always has it
    LuaCode name;           // as Lua
};

constexpr auto kCommonCurves = std::to_array<CommonCurve>({
    {.curve = "default", .definition = "", .name = R"("default")"},
    {
        .curve = "linear",
        .definition =
            R"(hl.curve("hyprconfig_linear", { type = "bezier", points = { { 0, 0 }, { 1, 1 } } }))",
        .name = R"("hyprconfig_linear")",
    },
    {
        .curve = "ease_in",
        .definition =
            R"(hl.curve("hyprconfig_ease_in", { type = "bezier", points = { { 0.32, 0 }, { 0.67, 0 } } }))",
        .name = R"("hyprconfig_ease_in")",
    },
    {
        .curve = "ease_out",
        .definition =
            R"(hl.curve("hyprconfig_ease_out", { type = "bezier", points = { { 0.33, 1 }, { 0.68, 1 } } }))",
        .name = R"("hyprconfig_ease_out")",
    },
    {
        .curve = "ease_in_out",
        .definition =
            R"(hl.curve("hyprconfig_ease_in_out", { type = "bezier", points = { { 0.65, 0.05 }, { 0.36, 1 } } }))",
        .name = R"("hyprconfig_ease_in_out")",
    },
    {
        .curve = "ease_out_strong",
        .definition =
            R"(hl.curve("hyprconfig_ease_out_strong", { type = "bezier", points = { { 0.23, 1 }, { 0.32, 1 } } }))",
        .name = R"("hyprconfig_ease_out_strong")",
    },
    {
        .curve = "overshoot",
        .definition =
            R"(hl.curve("hyprconfig_overshoot", { type = "bezier", points = { { 0.34, 1.56 }, { 0.64, 1 } } }))",
        .name = R"("hyprconfig_overshoot")",
    },
});

// The curve of an item: what defines it, when something has to, and how the animation names it.
struct Curve
{
    std::optional<LuaText> definition;
    LuaCode kind = "bezier"; // or `spring`
    LuaText name;
};

// A curve that only this item uses. Its name comes from the animation, which is there only once.
std::optional<Curve> ownCurve(const json::Value &item, bool isSpring)
{
    static constexpr auto kSpringFields = std::to_array<CallField>({
        {.name = "stiffness", .field = "stiffness"},
        // 0.56 only knows this spelling, and 0.57 both.
        {.name = "dampening", .field = "damping"},
        {.name = "mass", .field = "mass"},
    });
    LuaFields fields;
    if (isSpring) {
        fields.add("type", LuaText().add("\"spring\""));
        if (!addFields(fields, item, kSpringFields)) {
            return std::nullopt;
        }
    } else {
        const json::Value *points = item.find("points");
        if (points == nullptr || points->items().size() != 4) {
            return std::nullopt;
        }
        const auto numbers = points->items();
        LuaText both;
        both.add("{ { ").add(numbers[0]).add(", ").add(numbers[1]).add(" }, { ");
        both.add(numbers[2]).add(", ").add(numbers[3]).add(" } }");
        fields.add("type", LuaText().add("\"bezier\"")).add("points", both);
    }
    Curve curve;
    curve.name.add(json::Value::fromString("hyprconfig_" + std::string(textIn(item, "animation"))));
    curve.definition =
        LuaText().add("hl.curve(").add(curve.name).add(", ").add(fields.table()).add(")");
    curve.kind = isSpring ? LuaCode("spring") : LuaCode("bezier");
    return curve;
}

// The curve that an item names, or nothing for one that is not known. `written` has the common ones
// that are defined already.
std::optional<Curve> curveOf(const json::Value &item, std::vector<std::string_view> &written)
{
    const std::string_view wanted = textIn(item, "curve");
    if (wanted == "custom" || wanted == "spring") {
        return ownCurve(item, wanted == "spring");
    }
    const auto *const common = std::ranges::find(kCommonCurves, wanted, &CommonCurve::curve);
    if (common == kCommonCurves.end()) {
        return std::nullopt;
    }
    Curve curve;
    curve.name.add(common->name);
    if (!common->definition.text().empty() &&
        std::ranges::find(written, common->curve) == written.end()) {
        written.push_back(common->curve);
        curve.definition = LuaText().add(common->definition);
    }
    return curve;
}

// Hyprland counts in tenths of a second. An item with a spring has no duration, and Hyprland only
// wants some number there.
json::Value durationOf(const json::Value &item)
{
    constexpr double kMilliseconds = 100;
    const json::Value *duration = item.find("duration");
    return duration != nullptr ? rounded(duration->number() / kMilliseconds)
                               : json::Value::fromInteger(1);
}

// Each animation has one of the styles at most, by what it moves.
constexpr auto kStyles = std::to_array<CallField>({
    {.name = "style", .field = "window_style"},
    {.name = "style", .field = "workspace_style"},
    {.name = "style", .field = "layer_style"},
    {.name = "style", .field = "angle_style"},
});

} // namespace

std::vector<ItemCall> animationSpeedCalls(const json::Value &speed)
{
    const double times = speed.number();
    std::vector<ItemCall> calls;
    if (times <= 0) {
        return calls;
    }
    for (const LuaCode curve : kExampleCurves) {
        calls.push_back({.text = LuaText().add(curve)});
    }
    // The speed of an animation means nothing to Hyprland when it has a spring, so the spring
    // itself has to change. For the same movement in half the time, it is 4 times as stiff, with
    // twice the damping.
    LuaText spring;
    spring.add(R"(hl.curve("hyprconfig_spring", { type = "spring", mass = 1, stiffness = )");
    spring.add(rounded(kStiffness * times * times)).add(", dampening = ");
    spring.add(rounded(kDamping * times)).add(" })");
    calls.push_back({.text = std::move(spring)});
    for (const auto &[animation, duration, curve, style] : kExamples) {
        LuaText call;
        call.add("hl.animation({ leaf = ").add(animation).add(", enabled = true, speed = ");
        call.add(rounded(duration / times)).add(", ").add(curve).add(style).add(" })");
        calls.push_back({.text = std::move(call)});
    }
    return calls;
}

std::vector<ItemCall> animationCalls(const json::Value &animations)
{
    std::vector<ItemCall> calls;
    std::vector<std::string_view> written;
    const auto addAnimation = [&calls](const LuaFields &fields, std::size_t item) {
        calls.push_back(
            {.text = LuaText().add("hl.animation(").add(fields.table()).add(")"), .item = item});
    };
    for (std::size_t i = 0; i < animations.items().size(); ++i) {
        const json::Value &item = animations.items()[i];
        const json::Value *animation = item.find("animation");
        const json::Value *enabled = item.find("enabled");
        if (animation == nullptr) {
            continue;
        }
        LuaFields fields;
        fields.add("leaf", *animation);
        if (enabled != nullptr && !enabled->boolean()) {
            addAnimation(fields.add("enabled", *enabled), i);
            continue;
        }
        std::optional<Curve> curve = curveOf(item, written);
        if (!curve.has_value()) {
            continue;
        }
        if (curve->definition.has_value()) {
            calls.push_back({.text = *std::move(curve->definition), .item = i});
        }
        fields.add("enabled", json::Value::fromBoolean(true))
            .add("speed", durationOf(item))
            .add(curve->kind, curve->name);
        addFields(fields, item, kStyles);
        addAnimation(fields, i);
    }
    return calls;
}

} // namespace hyprconfig::modules::hyprland
