#pragma once

#include "core/installedprograms.h"

#include <filesystem>

// The places the app needs. Which ones depends only on where the program is and on the folders of
// the XDG spec, never on a setting or a schema.
//
// The installed app uses the real ones. Any other build keeps to its own folder, so no test and no
// run while developing asks the Hyprland that is running, or reads and writes the user's files
// (CLAUDE.md, "Development isolation").
namespace hyprconfig::core {

struct AppPlaces
{
    // findSchemaFolder(). Empty when the schemas are missing.
    std::filesystem::path schemas;
    // The program that tells Hyprland's version and asks it to reload its config. Not installed: a
    // stand-in, which the build makes from tools/fake-hyprctl.
    std::filesystem::path hyprctl;
    // The app's own state, such as the backups (docs/backups.md). It may not exist yet. Empty when
    // nothing says where it goes, because $HOME is missing or relative.
    std::filesystem::path state;
    // The user's config folder, where each module has its files. It only has a `.` or `..` in it
    // when no program can open it. Empty when `state` is: without backups, nothing may be saved. In
    // both cases checkModules() refuses the modules.
    std::filesystem::path config;
    // For picking a command. Not installed: only the programs of the system.
    ProgramPlaces programs;
};

// For the program at `executable`, an absolute path without links.
[[nodiscard]] AppPlaces findAppPlaces(const std::filesystem::path &executable);

} // namespace hyprconfig::core
