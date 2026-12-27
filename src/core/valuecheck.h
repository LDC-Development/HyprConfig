#pragma once

#include "core/issue.h"
#include "core/json.h"
#include "core/valueschema.h"

#include <cstddef>
#include <span>
#include <vector>

// Checking a whole value against its schema node (docs/contracts/schema-format.md §5 and §12,
// rule 5), and finding the node for a part of a value (docs/contracts/ui-bridge.md §6.7).
namespace hyprconfig::core::schema {

// The most problems validateValue() reports. A value from a file can hold a problem in every one of
// a million items, and nobody reads past the first few.
inline constexpr std::size_t kMaxValueIssues = 100;

// Every problem of `value`, each with its path inside the value; empty when the value is valid.
// `optionId` is left empty: the caller knows the option.
//
// Problems come in the order of the value: a list's or map's count, then its items or entries, then
// the items that repeat an earlier one; for a group, the fields it sets, then the required fields
// it lacks, in `x-order`. Only the first kMaxValueIssues are kept.
//
// - A scalar has at most one problem, the first that checkValue() finds.
// - DuplicateItem is at the later item, MissingField at the field that is not there, and BadKey at
//   the entry with that key.
// - The items of a list, or the entries of a map, that holds too many are not checked: the count
//   is the problem, and the value may be huge.
// - A field that does not count (core/groupfields.h) is checked like any other: it is kept.
// - A field that a group does not list is not a problem (§5.5): a newer version of the target may
//   have added it. A schema's own `default` is checked more strictly, by parseValueSchema().
[[nodiscard]] std::vector<Issue> validateValue(const ValueSchema &schema, const json::Value &value);

// The problems of `value` that `before` does not have. `before` is what `value` was made from, or
// null: a change is checked on what it changes, and what was already wrong in a file stays as it
// was read (ui-bridge §16, item 1).
//
// A problem is an old one when `before` has it too: the same code, for the same value, at the same
// place. The position in a list and the key in a map do not count, because an edit can move an item
// or rename an entry. Each old problem counts once, so a second one like it is new. A list or map
// that holds too many or too few is an old problem until that gets worse, and what is new in it is
// still checked.
//
// Of a `before` with more than kMaxOldIssues problems, only the first ones count as old.
[[nodiscard]] std::vector<Issue>
validateChange(const ValueSchema &schema, const json::Value *before, const json::Value &value);

inline constexpr std::size_t kMaxOldIssues = 1000;

// The node for a part of a value, as schemaAt() finds it.
struct SchemaPart
{
    // The node, or null when no value can exist at the path. It can be a `$ref`, whose title and
    // other annotations are its own: use resolved() for the shape.
    const ValueSchema *schema = nullptr;
    // The part is one string of an `array-of-string`, which has no node of its own (§5.8): then
    // `schema` is the `x-anyType` node, whose lengths apply to it.
    bool stringItem = false;
    // The part is read-only, or belongs to a command field (§13, rule 4), because its node or any
    // node above it on the path says so (ui-bridge §7). Decide whether the part can be edited with
    // these, never with the flags of `schema`, which hold only what that one node says.
    // They say nothing about a command field below the part: that one rules out replacing the part,
    // and adding, removing or moving items or entries in it (`CommandInside`, ui-bridge §6.6).
    bool readOnly = false;
    bool executes = false;

    explicit operator bool() const { return schema != nullptr; }
};

// Follows `path` through the schema, never through a value (ui-bridge §6.7): a number leads to a
// list's `items` whatever the index, and a string to a group's field or, whatever the key, to a
// map's `additionalProperties`. An empty path is the node itself.
//
// The result points into `schema`, or into a definition it shares, and lives as long as `schema`.
[[nodiscard]] SchemaPart schemaAt(const ValueSchema &schema, std::span<const ValuePathStep> path);
SchemaPart schemaAt(const ValueSchema &&schema, std::span<const ValuePathStep> path) = delete;

} // namespace hyprconfig::core::schema
