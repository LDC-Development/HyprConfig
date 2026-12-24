#include "core/bridge/monitorbridge.h"

#include "core/bridge/qmlvalue.h"
#include "core/scalarcheck.h"

#include <utility>

namespace hyprconfig::bridge {

MonitorBridge::MonitorBridge(std::string name, State state, QObject *parent)
    : QObject(parent), m_key(std::move(name)), m_state(std::move(state))
{
}

QString MonitorBridge::name() const
{
    return toQString(m_key);
}

bool MonitorBridge::supported() const
{
    return core::schema::isMonitorName(m_key);
}

MonitorBridge::State MonitorBridge::update(State now)
{
    return std::exchange(m_state, std::move(now));
}

void MonitorBridge::tellChanges(const State &before, const State &now)
{
    const core::ConnectedMonitor none;
    const core::ConnectedMonitor old = before.connected.value_or(none);
    const core::ConnectedMonitor geometry = now.connected.value_or(none);
    if (before.connected.has_value() != now.connected.has_value()) {
        emit connectedChanged();
        emit geometryKnownChanged();
    }
    if (before.hasOverrides != now.hasOverrides) {
        emit hasOverridesChanged();
    }
    if (old.x != geometry.x) {
        emit xChanged();
    }
    if (old.y != geometry.y) {
        emit yChanged();
    }
    if (old.width != geometry.width) {
        emit widthChanged();
    }
    if (old.height != geometry.height) {
        emit heightChanged();
    }
}

} // namespace hyprconfig::bridge
