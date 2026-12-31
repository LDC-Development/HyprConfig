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

std::optional<RenderedItem> Module::itemAt(const std::filesystem::path & /*path*/,
                                           std::span<const StoredValue> /*values*/,
                                           std::size_t /*line*/) const
{
    return std::nullopt;
}

bool Module::isListed(std::span<const std::string> /*path*/, const json::Value & /*item*/) const
{
    return true;
}

void Module::askOutside(const OutsideQuestion & /*question*/) {}

void Module::tryValues(const Trial &trial)
{
    // Nothing was changed, so there is nothing to take back either.
    QMetaObject::invokeMethod(
        this, [this, number = trial.number] { emit tried(number, false); }, Qt::QueuedConnection);
}

void Module::endTrial(std::uint64_t number)
{
    QMetaObject::invokeMethod(
        this, [this, number] { emit trialEnded(number, true); }, Qt::QueuedConnection);
}

} // namespace hyprconfig::core
