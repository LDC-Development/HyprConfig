#pragma once

#include "core/valueschema.h"

// The commands that the user chooses in HyprConfig, such as that of a shortcut that opens a program
// (docs/contracts/schema-format.md §5.3, `command`). They are not the command fields of a target's
// own files, `x-executes`, which HyprConfig never changes.
namespace hyprconfig::core::schema {

// The field of the items of the option's list that holds a command, or null. In an option of a
// schema that was loaded, there is no command anywhere else (commandIsInPlace()).
[[nodiscard]] const Field *commandField(const ValueSchema &option);

// For an option with one `format: command`: whether it is where §5.3 allows it, on a field of the
// groups in the option's own list, and there is no command in the schema itself, as a default or as
// a choice.
[[nodiscard]] bool commandIsInPlace(const ValueSchema &option);

} // namespace hyprconfig::core::schema
