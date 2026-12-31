#include "modules/hyprland/configtext.h"

#include "modules/hyprland/hyprland.h"
#include "modules/hyprland/listcalls.h"

#include <vector>

namespace hyprconfig::modules::hyprland {

namespace {

// Only fixed text: nothing from the values may end up in a comment.
constexpr const char *kComment = "-- Written by HyprConfig. It replaces this whole file when it "
                                 "saves, so a change made here is\n"
                                 "-- lost. Put your own settings in your own config files.\n";

} // namespace

std::optional<std::string> configText(std::span<const core::StoredValue> values)
{
    std::string text = kComment;
    std::vector<const core::StoredValue *> options;
    for (const core::StoredValue &value : values) {
        if (value.location == kConfigLocation) {
            options.push_back(&value);
        }
    }
    if (!options.empty()) {
        const std::optional<std::string> table = core::luaTable(options);
        if (!table.has_value()) {
            return std::nullopt;
        }
        text += "\nhl.config(" + *table + ")\n";
    }
    const auto lists = listCalls(values);
    if (!lists.has_value()) {
        return std::nullopt;
    }
    for (const std::vector<std::string> &calls : *lists) {
        text += calls.empty() ? "" : "\n";
        for (const std::string &call : calls) {
            text += call + '\n';
        }
    }
    return text;
}

} // namespace hyprconfig::modules::hyprland
