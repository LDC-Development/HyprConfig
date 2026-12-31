#include "modules/hyprland/listanswer.h"

#include "core/scalarcheck.h"

#include <array>
#include <charconv>
#include <cstdint>
#include <string>
#include <system_error>
#include <utility>
#include <variant>

namespace hyprconfig::modules::hyprland {

namespace json = core::json;
namespace schema = core::schema;
using core::OutsideAnswer;

namespace {

// A list of objects without anything inside them.
constexpr json::Limits kLimits{.maxBytes = kMaxListBytes, .maxDepth = 2};

// The list in the answer. Nothing when it is something else.
std::optional<json::Value> listIn(std::string_view output)
{
    auto parsed = json::parse(output, kLimits);
    auto *root = std::get_if<json::Value>(&parsed);
    return root != nullptr && root->kind() == json::Kind::Array ? std::optional(std::move(*root))
                                                                : std::nullopt;
}

// The member of an object that has this kind, or null.
const json::Value *member(const json::Value &object, std::string_view name, json::Kind kind)
{
    const json::Value *value = object.find(name);
    return value != nullptr && value->kind() == kind ? value : nullptr;
}

// The modifiers that a key combination can have, in its order, with the bit of each in Hyprland.
struct Modifier
{
    std::uint32_t bit;
    std::string_view name;
};

constexpr auto kModifiers = std::to_array<Modifier>({
    {.bit = 64, .name = "SUPER + "},
    {.bit = 4, .name = "CTRL + "},
    {.bit = 8, .name = "ALT + "},
    {.bit = 1, .name = "SHIFT + "},
});

// The keys of a shortcut, as `key-combination` has them. Nothing when that can't say them.
std::optional<std::string> keysOf(std::int64_t modmask, std::string_view key, std::int64_t keycode)
{
    if (!std::in_range<std::uint32_t>(modmask)) {
        return std::nullopt;
    }
    auto modifiers = static_cast<std::uint32_t>(modmask);
    std::string keys;
    for (const auto &[bit, name] : kModifiers) {
        if ((modifiers & bit) != 0) {
            keys += name;
            modifiers &= ~bit;
        }
    }
    if (modifiers != 0) {
        return std::nullopt;
    }
    keys += keycode > 0 ? "code:" + std::to_string(keycode) : std::string(key);
    return schema::isKeyCombination(keys) ? std::optional(std::move(keys)) : std::nullopt;
}

// What a shortcut says about itself. Empty when it says nothing.
std::string_view descriptionOf(std::string_view description, std::string_view dispatcher)
{
    constexpr std::string_view kStart = "HL.Dispatcher(";
    if (!description.empty()) {
        return description;
    }
    if (!dispatcher.starts_with(kStart) || !dispatcher.ends_with(')')) {
        return {}; // 0.56 has the same word for all of them, and a function has no name
    }
    dispatcher.remove_prefix(kStart.size());
    dispatcher.remove_suffix(1);
    return dispatcher;
}

} // namespace

std::optional<json::Value> readShortcuts(std::string_view output)
{
    const std::optional<json::Value> list = listIn(output);
    if (!list.has_value()) {
        return std::nullopt;
    }
    std::vector<json::Value> shortcuts;
    for (const json::Value &bind : list->items()) {
        const json::Value *modifiers = member(bind, "modmask", json::Kind::Integer);
        const json::Value *key = member(bind, "key", json::Kind::String);
        const json::Value *keycode = member(bind, "keycode", json::Kind::Integer);
        const json::Value *submap = member(bind, "submap", json::Kind::String);
        const json::Value *anyKey = member(bind, "catch_all", json::Kind::Boolean);
        const json::Value *description = member(bind, "description", json::Kind::String);
        const json::Value *dispatcher = member(bind, "dispatcher", json::Kind::String);
        if (modifiers == nullptr || key == nullptr || keycode == nullptr || submap == nullptr ||
            anyKey == nullptr || description == nullptr || dispatcher == nullptr) {
            return std::nullopt;
        }
        std::optional<std::string> keys = keysOf(modifiers->integer().value_or(-1), key->string(),
                                                 keycode->integer().value_or(0));
        if (!keys.has_value() || !submap->string().empty() || anyKey->boolean()) {
            continue;
        }
        std::vector<json::Member> members;
        members.push_back({.key = "keys", .value = json::Value::fromString(*std::move(keys))});
        const std::string_view text = descriptionOf(description->string(), dispatcher->string());
        if (!text.empty()) {
            members.push_back(
                {.key = "description", .value = json::Value::fromString(std::string(text))});
        }
        shortcuts.push_back(json::Value::fromMembers(std::move(members)).value_or(json::Value()));
    }
    return json::Value::fromItems(std::move(shortcuts));
}

std::optional<std::vector<core::GlobalShortcut>> readGlobalShortcuts(std::string_view output)
{
    const std::optional<json::Value> list = listIn(output);
    if (!list.has_value()) {
        return std::nullopt;
    }
    std::vector<core::GlobalShortcut> shortcuts;
    for (const json::Value &entry : list->items()) {
        const json::Value *name = member(entry, "name", json::Kind::String);
        const json::Value *description = member(entry, "description", json::Kind::String);
        if (name == nullptr || description == nullptr) {
            return std::nullopt;
        }
        shortcuts.push_back({
            .name = std::string(name->string()),
            .description = std::string(description->string()),
        });
    }
    return shortcuts;
}

std::vector<core::InputDevice> readDevices(std::string_view output)
{
    using Kind = core::InputDevice::Kind;
    // The lists, the devices in them, and for a drawing tablet the device that it is a part of.
    constexpr json::Limits kDeviceLimits{.maxBytes = kMaxListBytes, .maxDepth = 4};
    std::vector<core::InputDevice> devices;
    const auto parsed = json::parse(output, kDeviceLimits);
    const auto *root = std::get_if<json::Value>(&parsed);
    if (root == nullptr) {
        return devices;
    }
    for (const auto &[list, isKeyboard] :
         {std::pair{"mice", false}, std::pair{"keyboards", true}}) {
        const json::Value *all = member(*root, list, json::Kind::Array);
        if (all == nullptr) {
            return {};
        }
        for (const json::Value &device : all->items()) {
            const json::Value *name = member(device, "name", json::Kind::String);
            if (name == nullptr) {
                return {};
            }
            const std::string_view text = name->string();
            const bool isTouchpad = text.find("touchpad") != std::string_view::npos ||
                                    text.find("trackpad") != std::string_view::npos;
            Kind kind = isTouchpad ? Kind::Touchpad : Kind::Mouse;
            if (isKeyboard) {
                kind = Kind::Keyboard;
            }
            devices.push_back({.name = std::string(text), .kind = kind});
        }
    }
    return devices;
}

std::vector<OutsideAnswer::Refused> readRefused(std::string_view output)
{
    // Such as `/home/…/hypr/hyprconfig.lua:12: hl.gesture: Gesture will be overshadowed by …`.
    constexpr std::string_view kFile = "/hyprconfig.lua:";
    constexpr std::string_view kShadowed =
        ": hl.gesture: Gesture will be overshadowed by a previous";
    std::vector<OutsideAnswer::Refused> refused;
    const std::optional<json::Value> errors = listIn(output);
    if (!errors.has_value()) {
        return refused;
    }
    for (const json::Value &error : errors->items()) {
        std::string_view text = error.string();
        const std::size_t file = text.find(kFile);
        // Only at the start: an error of another file can name this one further on.
        if (file == std::string_view::npos ||
            text.substr(0, file).find(": ") != std::string_view::npos) {
            continue;
        }
        text.remove_prefix(file + kFile.size());
        std::size_t line = 0;
        const auto [end, problem] = std::from_chars(text.data(), text.data() + text.size(), line);
        if (problem != std::errc() || line == 0) {
            continue;
        }
        text.remove_prefix(static_cast<std::size_t>(end - text.data()));
        using Why = OutsideAnswer::Refused::Why;
        refused.push_back({
            .why = text.starts_with(kShadowed) ? Why::SetElsewhere : Why::Other,
            .line = line,
        });
    }
    return refused;
}

} // namespace hyprconfig::modules::hyprland
