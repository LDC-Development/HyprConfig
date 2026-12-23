#pragma once

#include "core/issue.h"
#include "core/json.h"
#include "core/optionvalues.h"
#include "core/schemabindings.h"
#include "core/schemaloader.h"

#include <cstddef>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

// Putting the user's changes into a JSON file that a target owns, rules 1 to 6 of
// docs/contracts/schema-format.md §12. The counterpart of readValues() (core/targetfile.h).
//
// Only the tree changes here. Checking that no other program changed the file, the backup and the
// writing come after, in the save.
namespace hyprconfig::core {

// What the user changed in one option and one scope.
struct ValueChange
{
    std::size_t option = 0;    // index in Catalog::options
    std::string monitor;       // empty for the global scope
    schema::SharedValue value; // the new value, unknown fields included; null for a reset
};

// `tree`, the file of the locations whose path root is `pathRoot` and of `monitor` (as in
// readValues()), with the changes that are stored in it. The changes of other files are left out.
// Each option and scope has at most one change, made from the value that `tree` has.
//
// - A change writes its key and nothing else. The objects on the way are made when missing.
// - A reset removes the key, and the objects on the way that this leaves empty. The tree itself
//   stays an object.
// - Everything else stays as it is, in the same order: what the schema does not know, and what the
//   user did not change, valid or not.
// - Colors are written in the encoding of the option (core/storedcolor.h).
// - A field that the schema does not know is written as it is in the value. That it comes from the
//   user's file and from nowhere else is up to the edits: applyEdit() refuses a new one (BadKey).
//   This cannot be checked again here. When another program changed the file and the user keeps
//   their value, it can hold a field that the file has just lost.
//
// All or nothing: with any issue, the changes are refused together. Every issue has its
// `optionId`:
// - what validateChange() finds in a value (§12, rule 5). What was already wrong in the file, and
//   the user did not change, is no reason to refuse the rest (ui-bridge §16, item 1);
// - Command: the change would write, change or remove a command field (§13, rule 4). The edits
//   already refuse this; the check here is the last one before the file;
// - NotInScope: the option is not stored in that scope;
// - UnsupportedMonitor: the name could be a path or anything else (§13, rule 3);
// - BadPath: the file has something other than an object where the path goes through. Writing the
//   value would drop it.
[[nodiscard]] std::variant<json::Value, std::vector<Issue>>
changeValues(const schema::SchemaFile &schema, const schema::Locations &locations,
             std::string_view pathRoot, const json::Value &tree, std::string_view monitor,
             std::span<const ValueChange> changes);

} // namespace hyprconfig::core
