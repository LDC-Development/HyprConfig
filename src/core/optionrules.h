#pragma once

#include "core/json.h"
#include "core/schemacatalog.h"
#include "core/schemasyntax.h"

#include <cstddef>
#include <functional>
#include <vector>

// When an option exists and when it has an effect (docs/contracts/schema-format.md §8 and §11.2):
// version ranges hide an option, conditions disable it.
namespace hyprconfig::core::schema {

// Whether `version` of the target has the option (`x-since` and `x-until`, §11.2).
[[nodiscard]] bool existsIn(const Option &option, Version version);

// Gives the effective value (§7) of an option in the scope being edited, by its index in
// Catalog::options. The reference must stay valid until the call that asked for it returns.
using EffectiveValues = std::function<const json::Value &(std::size_t option)>;

// Whether `condition`, of an option of `catalog`, holds (§8). Values are equal as in §5.2; those of
// an option with `x-enumCaseInsensitive` also when they differ only by case (§5.4).
[[nodiscard]] bool conditionHolds(const Catalog &catalog, const Condition &condition,
                                  const EffectiveValues &values);

// The options a condition refers to, as indexes in Catalog::options: each one once, in the order
// the condition names them.
[[nodiscard]] std::vector<std::size_t> optionsIn(const Condition &condition);

} // namespace hyprconfig::core::schema
