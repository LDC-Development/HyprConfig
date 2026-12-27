#include "core/outsidevalues.h"

#include "core/optionrules.h"
#include "core/ownstate.h"
#include "core/valuecheck.h"

#include <optional>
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

OutsideReading readOutside(const schema::SchemaFile &schema, const schema::OptionValues &values,
                           const std::vector<AskedOption> &asked, const OutsideAnswer &answer)
{
    using Said = OutsideAnswer::Value::State;
    using State = schema::OutsideValue::State;

    OutsideReading reading;
    reading.values = outsideBeforeAnswer(schema);
    if (!answer.known || answer.values.size() != asked.size()) {
        return reading;
    }
    bool ownSet = false;
    bool ownNotSet = false;
    for (std::size_t i = 0; i < asked.size(); ++i) {
        const auto &[said, value] = answer.values[i];
        const auto [index, wasSaved, wasInFile] = asked[i];
        if (joins(schema, index)) {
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
