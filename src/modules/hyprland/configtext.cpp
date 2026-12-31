#include "modules/hyprland/configtext.h"

#include "modules/hyprland/hyprland.h"
#include "modules/hyprland/listcalls.h"

#include <cstddef>
#include <string_view>

namespace hyprconfig::modules::hyprland {

namespace {

// Only fixed text: nothing from the values may end up in a comment.
constexpr std::string_view kComment = "-- Written by HyprConfig. It replaces this whole file when "
                                      "it saves, so a change made here is\n"
                                      "-- lost. Put your own settings in your own config files.";

void addLines(std::vector<FileLine> &lines, std::string_view text)
{
    for (std::size_t end = text.find('\n'); end != std::string_view::npos; end = text.find('\n')) {
        lines.push_back({.text = std::string(text.substr(0, end))});
        text.remove_prefix(end + 1);
    }
    lines.push_back({.text = std::string(text)});
}

} // namespace

std::optional<std::vector<FileLine>> configLines(std::span<const core::StoredValue> values)
{
    std::vector<FileLine> lines;
    addLines(lines, kComment);
    std::vector<const core::StoredValue *> options;
    for (const core::StoredValue &value : values) {
        if (value.location == kConfigLocation) {
            options.push_back(&value);
        }
    }
    const auto lists = listCalls(values);
    if (!lists.has_value()) {
        return std::nullopt;
    }
    const auto addLists = [&lines, &lists](bool beforeOptions) {
        for (const ListCalls &list : *lists) {
            if (list.calls.empty() || list.beforeOptions != beforeOptions) {
                continue;
            }
            lines.emplace_back(); // between the lists
            if (!list.opening.empty()) {
                lines.push_back({.text = std::string(list.opening)});
            }
            for (const auto &[text, from] : list.calls) {
                lines.push_back({.text = text, .from = from});
            }
            if (!list.closing.empty()) {
                lines.push_back({.text = std::string(list.closing)});
            }
        }
    };
    addLists(true);
    if (!options.empty()) {
        const std::optional<std::string> table = core::luaTable(options);
        if (!table.has_value()) {
            return std::nullopt;
        }
        addLines(lines, "\nhl.config(" + *table + ")");
    }
    addLists(false);
    return lines;
}

std::optional<std::string> configText(std::span<const core::StoredValue> values)
{
    const auto lines = configLines(values);
    if (!lines.has_value()) {
        return std::nullopt;
    }
    std::string text;
    for (const FileLine &line : *lines) {
        text += line.text + '\n';
    }
    return text;
}

} // namespace hyprconfig::modules::hyprland
