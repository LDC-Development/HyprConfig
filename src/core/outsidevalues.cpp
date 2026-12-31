#include "core/outsidevalues.h"

#include "core/groupfields.h"
#include "core/json.h"
#include "core/optionrules.h"
#include "core/ownstate.h"
#include "core/scalarcheck.h"
#include "core/valuecheck.h"
#include "core/valueschema.h"

#include <algorithm>
#include <iterator>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>

namespace hyprconfig::core {

namespace {

// Whether HyprConfig's file sets the option, one that the installed version has.
bool isInFile(const schema::SchemaFile &schema, const schema::OptionValues &values,
              std::size_t index)
{
    const schema::SharedValue saved = values.saved(index, {});
    return saved != nullptr && isRendered(schema.catalog.options[index].value, *saved);
}

bool joins(const schema::SchemaFile &schema, std::size_t index)
{
    const std::optional<schema::Place> &place = schema.bindings[index].global;
    return place.has_value() && place->joins;
}

// What makes each item of the option unique that HyprConfig's file has and the program lists.
std::multiset<std::string> ownIdentities(const Module &module, const schema::SchemaFile &schema,
                                         const schema::OptionValues &values, std::size_t index)
{
    std::multiset<std::string> own;
    const schema::ValueSchema &node = schema.catalog.options[index].value;
    const std::optional<schema::Place> &place = schema.bindings[index].global;
    if (!place.has_value() || !isInFile(schema, values, index)) {
        return own;
    }
    const json::Value ready = schema::withCountingFields(node, *values.saved(index, {}));
    for (const json::Value &item : ready.items()) {
        std::optional<std::string> identity = schema::identityOf(schema::resolved(node), item);
        if (identity.has_value() && module.isListed(place->path, item)) {
            own.insert(*std::move(identity));
        }
    }
    return own;
}

// A listed thing with only its valid fields. Nothing without those that make it unique.
std::optional<json::Value> validPart(const schema::ValueSchema &list, const json::Value &listed)
{
    const schema::ValueSchema &group = schema::resolved(*list.items);
    std::vector<json::Member> members;
    for (const json::Member &member : listed.members()) {
        const schema::Field *field = group.findField(member.key);
        if (field != nullptr && schema::validateValue(*field->schema, member.value).empty()) {
            members.push_back({.key = member.key, .value = member.value.clone()});
        }
    }
    std::optional<json::Value> item = json::Value::fromMembers(std::move(members));
    const bool isWhole =
        item.has_value() && std::ranges::all_of(list.uniqueBy, [&item](const std::string &name) {
            return item->find(name) != nullptr;
        });
    return isWhole ? std::move(item) : std::nullopt;
}

// The listed things without those of `own`.
schema::SharedValue setElsewhere(const schema::ValueSchema &node, const json::Value &listed,
                                 std::multiset<std::string> own)
{
    const schema::ValueSchema &list = schema::resolved(node);
    std::vector<json::Value> others;
    for (const json::Value &thing : listed.items()) {
        std::optional<json::Value> item = validPart(list, thing);
        const std::optional<std::string> identity =
            item.has_value() ? schema::identityOf(list, *item) : std::nullopt;
        if (!identity.has_value()) {
            continue;
        }
        if (const auto mine = own.find(*identity); mine != own.end()) {
            own.erase(mine);
        } else {
            others.push_back(*std::move(item));
        }
    }
    return std::make_shared<const json::Value>(json::Value::fromItems(std::move(others)));
}

} // namespace

std::vector<schema::OutsideValue> outsideBeforeAnswer(const schema::SchemaFile &schema)
{
    std::vector<schema::OutsideValue> values(schema.catalog.options.size());
    for (std::size_t index = 0; index < values.size(); ++index) {
        if (joins(schema, index)) {
            values[index].state = schema::OutsideValue::State::Joins;
        }
    }
    return values;
}

OutsideOptions outsideOptions(const schema::SchemaFile &schema, const schema::OptionValues &values,
                              schema::Version version)
{
    OutsideOptions options;
    for (std::size_t index = 0; index < schema.catalog.options.size(); ++index) {
        const schema::Option &option = schema.catalog.options[index];
        const std::optional<schema::Place> &place = schema.bindings[index].global;
        if (place.has_value() && schema::existsIn(option, version)) {
            options.asked.push_back({
                .index = index,
                .wasSaved = values.isSaved(index),
                .wasInFile = isInFile(schema, values, index),
            });
            options.question.push_back({
                .path = place->path,
                .schema = &option.value,
                .joins = place->joins,
            });
        }
    }
    return options;
}

OutsideReading readOutside(const Module &module, const schema::SchemaFile &schema,
                           const schema::OptionValues &values,
                           const std::vector<AskedOption> &asked, const OutsideAnswer &answer)
{
    using Said = OutsideAnswer::Value::State;
    using State = schema::OutsideValue::State;

    OutsideReading reading;
    reading.values = outsideBeforeAnswer(schema);
    if (!answer.known || answer.values.size() != asked.size()) {
        return reading;
    }
    std::ranges::copy_if(
        answer.inputDevices, std::back_inserter(reading.inputDevices),
        [](const InputDevice &device) { return schema::isInputDevice(device.name); });
    std::ranges::copy_if(answer.globalShortcuts, std::back_inserter(reading.globalShortcuts),
                         [](const GlobalShortcut &shortcut) {
                             return schema::isGlobalShortcut(shortcut.name) &&
                                    !schema::checkString(shortcut.description, {}).has_value();
                         });
    bool ownSet = false;
    bool ownNotSet = false;
    for (std::size_t i = 0; i < asked.size(); ++i) {
        const auto &[said, value] = answer.values[i];
        const auto [index, wasSaved, wasInFile] = asked[i];
        if (joins(schema, index)) {
            if (said == Said::Listed && value != nullptr) {
                reading.values[index].value =
                    setElsewhere(schema.catalog.options[index].value, *value,
                                 ownIdentities(module, schema, values, index));
            }
            continue;
        }
        if (wasInFile && isInFile(schema, values, index)) {
            ownSet = ownSet || said == Said::Set;
            ownNotSet = ownNotSet || said == Said::NotSet;
        } else if (wasSaved || values.isSaved(index)) {
            continue;
        } else if (said == Said::NotSet) {
            reading.values[index].state = State::NotSet;
        } else if (said == Said::Set && value != nullptr &&
                   schema::validateValue(schema.catalog.options[index].value, *value).empty()) {
            reading.values[index] = {.state = State::Set, .value = value};
        }
    }
    reading.ownFileNotLoaded = ownNotSet && !ownSet;
    return reading;
}

} // namespace hyprconfig::core
