#pragma once

#include <filesystem>

// The places the app needs that are not the user's configuration. Which ones depends only on where
// the program is, never on a setting or a schema.
//
// The installed app uses the real ones. Any other build keeps to its own folder, so no test and no
// run while developing asks the Hyprland that is running, or writes among the user's files
// (CLAUDE.md, "Development isolation").
namespace hyprconfig::core {

struct AppPlaces
{
    // findSchemaFolder(). Empty when the schemas are missing.
    std::filesystem::path schemas;
    // The program that tells Hyprland's version. Not installed: a stand-in, which the build makes
    // from tools/fake-hyprctl.
    std::filesystem::path hyprctl;
    // The app's own state, such as the backups (docs/backups.md). It may not exist yet.
    std::filesystem::path state;
};

// For the program at `executable`, an absolute path without links.
[[nodiscard]] AppPlaces findAppPlaces(const std::filesystem::path &executable);

} // namespace hyprconfig::core
