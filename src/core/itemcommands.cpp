#include "core/itemcommands.h"

#include "core/chosencommand.h"
#include "core/luaescape.h"

#include <algorithm>
#include <map>
#include <numeric>
#include <optional>
#include <set>
#include <utility>

namespace hyprconfig::core {

namespace {

std::vector<std::string_view> linesOf(std::string_view text)
{
    std::vector<std::string_view> lines;
    for (std::size_t end = text.find('\n'); end != std::string_view::npos; end = text.find('\n')) {
        lines.push_back(text.substr(0, end));
        text.remove_prefix(end + 1);
    }
    lines.push_back(text);
    return lines;
}

json::Value without(const json::Value &list, std::size_t item)
{
    std::vector<json::Value> items;
    for (std::size_t i = 0; i < list.items().size(); ++i) {
        if (i != item) {
            items.push_back(list.items()[i].clone());
        }
    }
    return json::Value::fromItems(std::move(items));
}

StoredValue copyOf(const StoredValue &value)
{
    return {
        .location = value.location,
        .path = value.path,
        .monitorAt = value.monitorAt,
        .value = value.value.clone(),
    };
}

// Whether the item has a part in the text. The answer does not go by the lines that the module
// gives for it, so a mistake there can't hide a command.
bool changesTheText(const Module &module, const std::filesystem::path &path,
                    const std::vector<StoredValue> &values, std::size_t value, std::size_t item,
                    const std::string &text)
{
    std::vector<StoredValue> others;
    others.reserve(values.size());
    for (const StoredValue &one : values) {
        others.push_back(copyOf(one));
    }
    others[value].value = without(others[value].value, item);
    return module.render(path, others) != text;
}

} // namespace

std::vector<WrittenCommand> writtenCommands(const Module &module, const std::filesystem::path &path,
                                            const RenderedValues &values,
                                            const schema::Catalog &catalog)
{
    std::vector<WrittenCommand> commands;
    std::map<std::pair<std::size_t, std::size_t>, std::size_t> placeOf; // of a value and an item
    for (std::size_t i = 0; i < values.values.size(); ++i) {
        const StoredValue &stored = values.values[i];
        const schema::Field *field = schema::commandField(catalog.options[values.options[i]].value);
        for (std::size_t k = 0; field != nullptr && k < stored.value.items().size(); ++k) {
            const json::Value &item = stored.value.items()[k];
            const json::Value *command = item.find(field->name);
            if (command == nullptr) {
                continue;
            }
            placeOf.emplace(std::pair(i, k), commands.size());
            commands.push_back({
                .command =
                    {
                        .option = values.options[i],
                        .item = k,
                        .command = std::string(command->string()),
                        .onLockScreen = module.worksOnLockScreen(stored.path, item),
                    },
                .lines = {},
            });
        }
    }
    if (commands.empty()) {
        return commands;
    }

    const std::string text = module.render(path, values.values).value_or(std::string());
    const std::vector<std::string_view> lines = linesOf(text);
    std::vector<std::size_t> numbers(lines.size());
    std::iota(numbers.begin(), numbers.end(), std::size_t{1});
    const auto items = module.itemsAt(path, values.values, numbers);
    for (std::size_t i = 0; i < lines.size(); ++i) {
        if (const std::optional<RenderedItem> &item = items.at(i)) {
            const auto found = placeOf.find({item->value, item->item});
            if (found != placeOf.end()) {
                commands[found->second].lines.emplace_back(lines[i]);
            }
        }
    }

    std::vector<WrittenCommand> written;
    for (const auto &[place, index] : placeOf) {
        WrittenCommand &command = commands[index];
        if (!command.lines.empty() ||
            changesTheText(module, path, values.values, place.first, place.second, text)) {
            written.push_back(std::move(command));
        }
    }
    return written;
}

std::vector<ChosenCommand> commandsAlsoIn(std::string_view text,
                                          std::vector<WrittenCommand> commands)
{
    const std::vector<std::string_view> all = linesOf(text);
    const std::set<std::string_view> lines(all.begin(), all.end());
    std::vector<ChosenCommand> found;
    for (WrittenCommand &one : commands) {
        const std::string literal = luaStringLiteral(one.command.command);
        const bool isInOne = std::ranges::any_of(one.lines, [&literal](const std::string &line) {
            return line.find(literal) != std::string::npos;
        });
        if (isInOne && std::ranges::all_of(one.lines, [&lines](const std::string &line) {
                return lines.contains(line);
            })) {
            found.push_back(std::move(one.command));
        }
    }
    return found;
}

} // namespace hyprconfig::core
