#pragma once

#include "core/json.h"

#include <cstddef>
#include <span>
#include <vector>

// Finding equal items in a list with `uniqueItems` (docs/contracts/schema-format.md §5.2, §5.5).
namespace hyprconfig::core::schema {

// The indexes of the items that are equal to an earlier item, in order: for ["a", "b", "a", "a"],
// {2, 3}. Scalars are equal as in §5.2 (1 equals 1.0, and `true` never equals 1). An item that is
// not a boolean, a finite number or a string is never a duplicate: a list with `uniqueItems` holds
// scalars only, so the value check already refuses it.
//
// O(n log n), so a long list cannot make a check slow.
[[nodiscard]] std::vector<std::size_t> duplicateItems(std::span<const json::Value> items);

} // namespace hyprconfig::core::schema
