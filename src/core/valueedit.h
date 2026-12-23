#pragma once

#include "core/issue.h"
#include "core/json.h"
#include "core/valueschema.h"

#include <cstddef>
#include <string>
#include <variant>
#include <vector>

// Changing an option's value, or a part of it (docs/contracts/ui-bridge.md §6.7).
//
// An edit says what the user did, not only what the value is now: this is how a list item keeps the
// fields the schema does not know when it moves (docs/contracts/schema-format.md §12, rule 3). What
// an edit does not touch stays exactly as it was read, also when it is not valid (§12, rule 6).
namespace hyprconfig::core::schema {

using ValuePath = std::vector<ValuePathStep>;

// set() and setAt(): the part at `path`, which must be there, or be a field of a group that is.
struct SetPart
{
    ValuePath path; // empty for the whole value
    json::Value value;
};

// insertAt(): `index` counts from 0; the list's length appends.
struct InsertItem
{
    ValuePath list;
    std::size_t index = 0;
    json::Value value;
};

// removeAt(): a list item, a map entry, or a group field that is not required.
struct RemovePart
{
    ValuePath path;
};

// move(): `to` is where the item is afterwards.
struct MoveItem
{
    ValuePath list;
    std::size_t from = 0;
    std::size_t to = 0;
};

struct AddEntry
{
    ValuePath map;
    std::string key;
    json::Value value;
};

// The entry stays where it is, with everything in it. A read-only entry keeps its key.
struct RenameKey
{
    ValuePath map;
    std::string oldKey;
    std::string newKey;
};

using ValueEdit = std::variant<SetPart, InsertItem, RemovePart, MoveItem, AddEntry, RenameKey>;

// The value an edit starts from.
struct CurrentValue
{
    // The value in the scope being edited, or null when the scope does not set the option.
    const json::Value *set = nullptr;
    // What applies there instead (schema contract §7): the global value or the default. Null when
    // the target works it out itself.
    const json::Value *inherited = nullptr;
};

// The value after `edit`, for the scope being edited, or why the edit is refused: at least one
// issue, each with its path inside the value. `optionId` is left empty: the caller knows the
// option.
//
// Refused before anything else, by the part the edit is about (§6.6):
// - Command: the part is a command field, or in one;
// - CommandInside: the part holds one, so setting, making, removing or moving it would do the same
//   to the command. The fields next to a command can be edited;
// - ReadOnly.
//
// What the user gives is checked in full, and the list, group or map around it for the rule the
// edit could break: a count, equal items, a required field. An item that was already wrong does not
// stand in the way of the others.
// - A field that a group does not list is refused (BadKey): the user cannot have seen it.
// - A read-only part inside a given value must be what it was. It can only go away with the item or
//   group it is in. A new one must be its default, its place in the default of a part around it
//   that is given too or, without a default, what a new part starts with (ui-bridge §7,
//   newValue()).
// - In a list given whole, an item that is not the same as the one that was at its position is new.
//   So a read-only field in it can go back to its default, as when the user removes the item and
//   adds another one. To change an item and keep such a field, edit the item, not the list.
//
// When the scope does not set the option, editing a part of it makes a value there, from what it
// inherits. That value has no unknown fields and is valid as a whole. It is refused (CommandInside)
// when it would hold a command: one is never written from a default, nor copied to another scope
// (schema contract §13, rule 4).
//
// What is kept of a part that the user gives anew (schema contract §5.4 and §12; ui-bridge §16):
// - an enum value or a color that means the same as before stays as it was written, if that is
//   valid; any other one gets the spelling of the schema, and a color the form #RRGGBBAA where the
//   schema takes it;
// - a group keeps its unknown fields, and a map those of the entries that keep their key;
// - a list item keeps its own only where the item at the same position is still the same.
[[nodiscard]] std::variant<json::Value, std::vector<Issue>>
applyEdit(const ValueSchema &schema, const CurrentValue &current, const ValueEdit &edit);

// Whether `value`, made by edits, is `saved` again, so that saving it would change nothing that
// matters: the same JSON value, but for another spelling of an enum value or a color. That one only
// counts where the saved spelling is valid, or the user could not correct it.
[[nodiscard]] bool givesBack(const ValueSchema &schema, const json::Value &saved,
                             const json::Value &value);

// Whether both values set the same command fields, at the same places and to the same: writing one
// where the other is would then not touch a command (schema contract §13, rule 4). Null stands for
// a value that is not set.
[[nodiscard]] bool sameCommands(const ValueSchema &schema, const json::Value *a,
                                const json::Value *b);

} // namespace hyprconfig::core::schema
