#include "modules/hyprland/listcalls.h"

#include "core/json.h"
#include "core/luacall.h"
#include "modules/hyprland/hyprland.h"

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

// A field of an item whose value Hyprland takes as it is, and what Hyprland calls it.
struct FieldName
{
    std::string_view field;
    LuaCode name;
};

// Those of the fields that the item has.
void addFields(LuaFields &fields, const json::Value &item, std::span<const FieldName> names)
{
    for (const FieldName &entry : names) {
        if (const json::Value *value = item.find(entry.field)) {
            fields.add(entry.name, *value);
        }
    }
}

std::vector<LuaText> monitorCalls(const json::Value &monitors)
{
    static constexpr auto kName = std::to_array<FieldName>({
        {.field = "monitor", .name = "output"},
    });
    static constexpr auto kOthers = std::to_array<FieldName>({
        {.field = "mode", .name = "mode"},
        {.field = "position", .name = "position"},
        {.field = "scale", .name = "scale"},
        {.field = "rotation", .name = "transform"},
        {.field = "mirror", .name = "mirror"},
        {.field = "vrr", .name = "vrr"},
        {.field = "bit_depth", .name = "bitdepth"},
    });
    std::vector<LuaText> calls;
    for (const json::Value &monitor : monitors.items()) {
        const json::Value *enabled = monitor.find("enabled");
        LuaFields fields;
        addFields(fields, monitor, kName);
        // Always written: Hyprland joins this call with one of the user's own files, which may have
        // turned the monitor off.
        fields.add("disabled", json::Value::fromBoolean(enabled != nullptr && !enabled->boolean()));
        addFields(fields, monitor, kOthers);
        calls.push_back(LuaText().add("hl.monitor(").add(fields.table()).add(")"));
    }
    return calls;
}

struct List
{
    std::string_view key; // the last one of its path, after `calls`
    std::vector<LuaText> (*calls)(const json::Value &value);
};

// In the order of the file.
constexpr auto kLists = std::to_array<List>({
    {.key = "monitors", .calls = monitorCalls},
});

// The place of its list in kLists, or nothing.
std::optional<std::size_t> listOf(const StoredValue &stored)
{
    if (stored.path.size() != 2 || stored.path.front() != kCallsKey) {
        return std::nullopt;
    }
    const auto *const found = std::ranges::find(kLists, stored.path.back(), &List::key);
    return found != kLists.end() ? std::optional<std::size_t>(found - kLists.begin())
                                 : std::nullopt;
}

} // namespace

std::optional<std::vector<std::vector<std::string>>>
listCalls(std::span<const core::StoredValue> values)
{
    std::array<const json::Value *, kLists.size()> found{};
    for (const StoredValue &stored : values) {
        if (stored.location != kCallsLocation) {
            continue;
        }
        const std::optional<std::size_t> list = listOf(stored);
        if (!list.has_value()) {
            return std::nullopt;
        }
        found.at(*list) = &stored.value;
    }
    std::vector<std::vector<std::string>> lines;
    for (std::size_t i = 0; i < kLists.size(); ++i) {
        if (found.at(i) == nullptr) {
            continue;
        }
        std::vector<std::string> &own = lines.emplace_back();
        for (const LuaText &call : kLists.at(i).calls(*found.at(i))) {
            if (!call.text().has_value()) {
                return std::nullopt;
            }
            own.push_back(*call.text());
        }
    }
    return lines;
}

} // namespace hyprconfig::modules::hyprland
