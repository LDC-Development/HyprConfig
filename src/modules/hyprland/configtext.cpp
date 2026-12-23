#include "modules/hyprland/configtext.h"

namespace hyprconfig::modules::hyprland {

namespace {

// Only fixed text: nothing from the values may end up in a comment.
constexpr const char *kComment = "-- Written by HyprConfig. It replaces this whole file when it "
                                 "saves, so a change made here is\n"
                                 "-- lost. Put your own settings in your own config files.\n";

} // namespace

std::optional<std::string> configText(std::span<const core::StoredValue> values)
{
    if (values.empty()) {
        return kComment;
    }
    const std::optional<std::string> table = core::luaTable(values);
    if (!table.has_value()) {
        return std::nullopt;
    }
    return kComment + ("\nhl.config(" + *table) + ")\n";
}

} // namespace hyprconfig::modules::hyprland
