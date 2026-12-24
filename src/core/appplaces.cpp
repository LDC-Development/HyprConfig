#include "core/appplaces.h"

#include "core/schemafolder.h"

#include <algorithm>
#include <optional>
#include <QFile>
#include <QStandardPaths>
#include <QString>
#include <system_error>

namespace hyprconfig::core {

namespace fs = std::filesystem;

namespace {

// The user can write `..` in a folder's path. Without it, a path is the same for every program that
// reads it, also after a link. Any other path stays as the user wrote it.
fs::path withoutSteps(const fs::path &folder)
{
    const bool hasSteps = std::ranges::any_of(
        folder, [](const fs::path &part) { return part == "." || part == ".."; });
    if (!hasSteps) {
        return folder;
    }
    std::error_code error;
    const fs::path real = fs::weakly_canonical(folder, error);
    return error ? folder : real;
}

} // namespace

AppPlaces findAppPlaces(const fs::path &executable)
{
    const fs::path folder = executable.parent_path();
    const std::optional<fs::path> schemas = schema::findSchemaFolder(executable);
    const fs::path standIn = folder / "fake-hyprctl";
    // Each of these is enough to know a build that is not installed, whichever schemas were found:
    // CMakeLists.txt puts both next to the program. Without any schemas, nothing says that the app
    // is installed either.
    std::error_code error;
    if (!schemas || fs::is_directory(folder / "schemas", error) || fs::exists(standIn, error)) {
        return {
            .schemas = schemas.value_or(fs::path()),
            .hyprctl = standIn,
            .state = folder / "state",
            .config = folder / "config",
        };
    }
    // A relative $XDG_STATE_HOME or $XDG_CONFIG_HOME is ignored, as the XDG spec says.
    const auto standard = [](QStandardPaths::StandardLocation place) {
        return withoutSteps(
            QFile::encodeName(QStandardPaths::writableLocation(place)).toStdString());
    };
    return {
        .schemas = *schemas,
        .hyprctl = "/usr/bin/hyprctl",
        .state = standard(QStandardPaths::GenericStateLocation) / "hyprconfig",
        .config = standard(QStandardPaths::GenericConfigLocation),
    };
}

} // namespace hyprconfig::core
