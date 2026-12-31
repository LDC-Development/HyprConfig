#include "core/module.h"

#include "core/scalarcheck.h"

namespace hyprconfig::core {

std::optional<std::filesystem::path> pathOf(const LocationFile &file, std::string_view monitor)
{
    if (file.fileName.empty()) {
        return file.path;
    }
    if (!schema::isMonitorName(monitor)) {
        return std::nullopt;
    }
    return file.path / monitor / file.fileName;
}

Module::~Module() = default;

std::optional<std::string> Module::render(const std::filesystem::path & /*path*/,
                                          std::span<const StoredValue> /*values*/) const
{
    return std::nullopt;
}

void Module::askOutside(const OutsideQuestion & /*question*/) {}

} // namespace hyprconfig::core
