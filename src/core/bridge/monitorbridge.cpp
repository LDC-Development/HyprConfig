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

QString MonitorBridge::description() const
{
    return toQString(now().description);
}

QStringList MonitorBridge::modes() const
{
    return toQStringList(now().modes);
}

QString MonitorBridge::mode() const
{
    return toQString(now().mode);
}

QString MonitorBridge::mirrorOf() const
{
    return toQString(now().mirrorOf);
}

MonitorBridge::State MonitorBridge::update(State now)
{
    return std::exchange(m_state, std::move(now));
}

void MonitorBridge::tellChanges(const State &before, const State &now)
{
    using Monitor = core::ConnectedMonitor;
    const Monitor none;
    const Monitor old = before.connected.value_or(none);
    const Monitor current = now.connected.value_or(none);
    const auto tell = [this](bool changed, void (MonitorBridge::*signal)()) {
        if (changed) {
            emit(this->*signal)();
        }
    };
    tell(before.connected.has_value() != now.connected.has_value(),
         &MonitorBridge::connectedChanged);
    tell(isOn(before) != isOn(now), &MonitorBridge::turnedOnChanged);
    tell(isOn(before) != isOn(now), &MonitorBridge::geometryKnownChanged);
    tell(before.hasOverrides != now.hasOverrides, &MonitorBridge::hasOverridesChanged);
    tell(old.x != current.x, &MonitorBridge::xChanged);
    tell(old.y != current.y, &MonitorBridge::yChanged);
    tell(old.width != current.width, &MonitorBridge::widthChanged);
    tell(old.height != current.height, &MonitorBridge::heightChanged);
    tell(old.description != current.description, &MonitorBridge::descriptionChanged);
    tell(old.modes != current.modes, &MonitorBridge::modesChanged);
    tell(old.mode != current.mode, &MonitorBridge::modeChanged);
    tell(old.scale != current.scale, &MonitorBridge::scaleChanged);
    tell(old.rotation != current.rotation, &MonitorBridge::rotationChanged);
    tell(old.mirrorOf != current.mirrorOf, &MonitorBridge::mirrorOfChanged);
}

} // namespace hyprconfig::bridge
