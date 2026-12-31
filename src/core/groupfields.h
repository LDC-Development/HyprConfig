#pragma once

#include "core/json.h"
#include "core/valueschema.h"

#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <vector>

// What the fields of a group say about each other (docs/contracts/schema-format.md §5.5): which of
// them count for a value, by their `x-when`, and which make an item of a list unique, by the
// `x-uniqueBy` of the list.
namespace hyprconfig::core::schema {

// What a field counts with in `group`, a value of its group: its value there, or its default. Null
// without either.
[[nodiscard]] const json::Value *valueOfField(const Field &field, const json::Value &group);

// Whether the field at `index` in the fields of `shape` counts for `group`, a value of it. A field
// without a condition always does. `shape` is resolved.
[[nodiscard]] bool fieldCounts(const ValueSchema &shape, std::size_t index,
                               const json::Value &group);

// `value` as the one who writes it needs it (§12, rule 9): every group in it has the default of
// each field that counts and is not there, and none of the fields that do not count. A default that
// holds a command stays out (§13, rule 4). `value` is valid, holds no command and has only fields
// that the schema lists.
[[nodiscard]] json::Value withCountingFields(const ValueSchema &schema, const json::Value &value);

// What an item of `list` has in the fields of its `x-uniqueBy`, as one text: two items are the same
// thing exactly when these are equal. Nothing when the list has no such fields, or when the item
// has a value of the wrong type there. `list` is resolved.
[[nodiscard]] std::optional<std::string> identityOf(const ValueSchema &list,
                                                    const json::Value &item);

// The items that are the same thing as an earlier one, as indexes, in order. O(n log n).
[[nodiscard]] std::vector<std::size_t> repeatedItems(const ValueSchema &list,
                                                     std::span<const json::Value> items);

} // namespace hyprconfig::core::schema
