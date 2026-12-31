#pragma once

#include "core/valueschema.h"

// The commands that the user chooses in HyprConfig, such as that of a shortcut that opens a program
// (docs/contracts/schema-format.md §5.3, `command`). They are not the command fields of a target's
// own files, `x-executes`, which HyprConfig never changes.
namespace hyprconfig::core::schema {

// The field of the items of the option's list that holds a command, or null. In an option of a
// schema that was loaded, there is no command anywhere else (commandIsInPlace()).
[[nodiscard]] const Field *commandField(const ValueSchema &option);

// Whether the option has `format: command` nowhere, or only as §5.3 allows it: on one field of the
// groups in its own list, and with no command in the schema itself, as a default or as a choice.
[[nodiscard]] bool commandIsInPlace(const ValueSchema &option);

} // namespace hyprconfig::core::schema
