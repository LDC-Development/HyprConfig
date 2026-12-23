#include "core/appplaces.h"

#include "core/schemafolder.h"

#include <optional>
#include <QFile>
#include <QStandardPaths>
#include <QString>
#include <system_error>

namespace hyprconfig::core {

namespace fs = std::filesystem;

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
        };
    }
    // A relative $XDG_STATE_HOME is ignored, as the XDG spec says.
    const QString state = QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation);
    return {
        .schemas = *schemas,
        .hyprctl = "/usr/bin/hyprctl",
        .state = fs::path(QFile::encodeName(state).toStdString()) / "hyprconfig",
    };
}

} // namespace hyprconfig::core
