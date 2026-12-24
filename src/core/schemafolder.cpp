#include "core/schemafolder.h"

#include <initializer_list>
#include <system_error>

namespace hyprconfig::core::schema {

namespace fs = std::filesystem;

std::optional<fs::path> findSchemaFolder(const fs::path &executable)
{
    const fs::path folder = executable.parent_path();
    if (!folder.is_absolute()) {
        return std::nullopt;
    }
    // HYPRCONFIG_SCHEMAS_FROM_BIN is set by src/core/CMakeLists.txt from the install folders, for
    // example "../share/hyprconfig/schemas". The other one is a link that CMakeLists.txt makes.
    for (const char *place : {HYPRCONFIG_SCHEMAS_FROM_BIN, "schemas"}) {
        fs::path found = (folder / place).lexically_normal();
        std::error_code error;
        if (fs::is_directory(found, error)) {
            return found;
        }
    }
    return std::nullopt;
}

std::optional<fs::path> findSchemaFolder()
{
    std::error_code error;
    const fs::path executable = fs::read_symlink("/proc/self/exe", error);
    return error ? std::nullopt : findSchemaFolder(executable);
}

} // namespace hyprconfig::core::schema
