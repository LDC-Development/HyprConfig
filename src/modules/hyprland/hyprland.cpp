#include "modules/hyprland/hyprland.h"

#include <QtGlobal>

namespace hyprconfig::modules::hyprland {

core::schema::Locations locations()
{
    const auto locations = core::schema::makeLocations({
        {
            .id = "config",
            .format = core::schema::FileFormat::Lua,
            .scope = core::schema::Scope::Global,
            .pathRoot = "config",
        },
        {
            .id = "calls",
            .format = core::schema::FileFormat::Lua,
            .scope = core::schema::Scope::Global,
            .pathRoot = "config",
            .joins = true,
        },
    });
    if (!locations) {
        qFatal("the locations of Hyprland are not valid"); // a mistake in the list above
    }
    return *locations;
}

} // namespace hyprconfig::modules::hyprland
