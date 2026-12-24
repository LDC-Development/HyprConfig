#include "core/appplaces.h"

#include "core/schemafolder.h"

#include <optional>
#include <QDir>
#include <QFile>
#include <QString>
#include <QtEnvironmentVariables>
#include <system_error>

namespace hyprconfig::core {

namespace fs = std::filesystem;

namespace {

// The user can write `..` in a folder's path. Without it, a path is the same for every program that
// reads it, also after a link. Any other path stays as the user wrote it, and so does one with a
// `..` after something that is no folder: no program can open that.
fs::path withoutSteps(const fs::path &folder)
{
    fs::path withSteps; // up to the last `.` or `..`
    fs::path rest;
    for (const fs::path &part : folder) {
        rest /= part;
        if (part == "." || part == "..") {
            withSteps /= rest;
            rest.clear();
        }
    }
    if (withSteps.empty()) {
        return folder;
    }
    std::error_code error;
    const fs::path real = fs::canonical(withSteps, error);
    return error ? folder : real / rest;
}

// The folder that `variable` of the XDG spec names, or `standard` in the home folder. A relative
// one is ignored, as the spec says. QStandardPaths would do the same, but it cleans $HOME first, so
// a
// `..` after a link there would lead to another folder than the one Hyprland reads.
fs::path xdgFolder(const char *variable, const fs::path &standard)
{
    const fs::path folder = qgetenv(variable).toStdString();
    if (folder.is_absolute()) {
        return withoutSteps(folder);
    }
    fs::path home = qgetenv("HOME").toStdString();
    if (!home.is_absolute()) {
        home = QFile::encodeName(QDir::homePath()).toStdString();
    }
    return withoutSteps(home / standard);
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
    return {
        .schemas = *schemas,
        .hyprctl = "/usr/bin/hyprctl",
        .state = xdgFolder("XDG_STATE_HOME", ".local/state") / "hyprconfig",
        .config = xdgFolder("XDG_CONFIG_HOME", ".config"),
    };
}

} // namespace hyprconfig::core
