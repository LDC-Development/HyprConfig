#include "core/optionrules.h"

#include "core/scalarcheck.h"
#include "core/valueschema.h"

#include <algorithm>

namespace hyprconfig::core::schema {

namespace {

// NOLINTNEXTLINE(misc-no-recursion): at most kMaxConditionLevels deep.
void addOptions(const Condition &condition, std::vector<std::size_t> &options)
{
    if (condition.children.empty()) {
        if (std::ranges::find(options, condition.option) == options.end()) {
            options.push_back(condition.option);
        }
        return;
    }
    for (const Condition &child : condition.children) {
        addOptions(child, options);
    }
}

} // namespace

bool existsIn(const Option &option, Version version)
{
    return (!option.since || *option.since <= version) &&
           (!option.until || version < *option.until);
}

// NOLINTNEXTLINE(misc-no-recursion): at most kMaxConditionLevels deep.
bool conditionHolds(const Catalog &catalog, const Condition &condition,
                    const EffectiveValues &values)
{
    using Kind = Condition::Kind;
    if (condition.kind == Kind::All || condition.kind == Kind::Any) {
        // `all` looks for a child that does not hold, `any` for one that does. A plain loop: with
        // an algorithm, its lambda would be part of the recursion too.
        const bool wanted = condition.kind == Kind::Any;
        for (const Condition &child : condition.children) {
            if (conditionHolds(catalog, child, values) == wanted) {
                return wanted;
            }
        }
        return !wanted;
    }
    const ScalarSchema &schema = resolved(catalog.options[condition.option].value).scalar;
    const bool listed =
        isEnumMember(condition.values, values(condition.option), schema.enumCaseInsensitive);
    return listed != (condition.kind == Kind::NotEquals);
}

std::vector<std::size_t> optionsIn(const Condition &condition)
{
    std::vector<std::size_t> options;
    addOptions(condition, options);
    return options;
}

} // namespace hyprconfig::core::schema
