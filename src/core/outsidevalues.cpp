#include "core/outsidevalues.h"

#include "core/optionrules.h"
#include "core/valuecheck.h"

#include <optional>
#include <utility>

namespace hyprconfig::core {

OutsideOptions outsideOptions(const schema::SchemaFile &schema, const schema::OptionValues &values,
                              schema::Version version)
{
    OutsideOptions options;
    for (std::size_t index = 0; index < schema.catalog.options.size(); ++index) {
        const schema::Option &option = schema.catalog.options[index];
        const std::optional<schema::Place> &place = schema.bindings[index].global;
        if (place.has_value() && schema::existsIn(option, version)) {
            options.asked.push_back({.index = index, .wasSaved = values.isSaved(index)});
            options.question.push_back({.path = place->path, .schema = &option.value});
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
    reading.values.resize(schema.catalog.options.size());
    if (!answer.known || answer.values.size() != asked.size()) {
        return reading;
    }
    bool ownSet = false;
    bool ownNotSet = false;
    for (std::size_t i = 0; i < asked.size(); ++i) {
        const auto &[said, value] = answer.values[i];
        const auto [index, wasSaved] = asked[i];
        const bool isSaved = values.isSaved(index);
        if (wasSaved && isSaved) {
            ownSet = ownSet || said == Said::Set;
            ownNotSet = ownNotSet || said == Said::NotSet;
        } else if (wasSaved || isSaved) {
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
