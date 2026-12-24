#pragma once

#include <filesystem>
#include <optional>

// Where the schemas that come with the app are. There are only two places: the one the build
// installs them to and, for a build that is not installed, next to the program. A path never comes
// from a setting, a schema or the environment: whoever chooses the schemas chooses which keys of
// the user's files are written.
namespace hyprconfig::core::schema {

// The folder that holds one folder of schemas for each target, for the program at `executable`, an
// absolute path without links. Nothing when it is in neither place.
[[nodiscard]] std::optional<std::filesystem::path>
findSchemaFolder(const std::filesystem::path &executable);

// The same for the running program. The kernel says where it is.
[[nodiscard]] std::optional<std::filesystem::path> findSchemaFolder();

} // namespace hyprconfig::core::schema
