#pragma once

#include "core/module.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <vector>

// Checking what the modules say about themselves, before the core uses any of it
// (docs/contracts/module-interface.md §2 and §3.1). The core writes to the paths it finds there, so
// this is what keeps a mistake in a module away from the user's other files.
namespace hyprconfig::core {

inline constexpr std::size_t kMaxModuleIdLength = 32;

enum class ModuleMistake : std::uint8_t
{
    BadId,         // not a lowercase letter and then lowercase letters, digits and `_`, at most
                   // kMaxModuleIdLength in all; or the id of another module too
    FileCount,     // not one file for each location
    BadPath,       // not absolute, or has a part that is empty, `.` or `..`
    OutsideConfig, // not inside the user's config folder
    BadFileName,   // not one plain name, or not set exactly when each monitor has a file
    WrongFormat,   // a file of the target that is not JSON, or where a location joins, or a file of
                   // HyprConfig that is neither JSON nor Lua
    NotOurName,    // a file of HyprConfig not called `hyprconfig.lua` or `hyprconfig.json`
    DifferentFiles, // locations with the same path root that do not have the same file
    SharedFile,     // two path roots, or two modules, with the same file
};

// Its name in the list above, for the log.
[[nodiscard]] const char *nameOf(ModuleMistake mistake);

// The first mistake of each module, in the order of `modules`, or nothing for a good one. A module
// with one is not used at all: nothing of its target is read or written, not even by an undo.
// What two modules have in common is a mistake of both.
//
// `configFolder` is the user's config folder, as main() gave it to the modules. Only the texts of
// the paths are compared: nothing here looks at the disk or follows a link.
[[nodiscard]] std::vector<std::optional<ModuleMistake>>
checkModules(std::span<const ModuleInfo *const> modules, const std::filesystem::path &configFolder);

} // namespace hyprconfig::core
