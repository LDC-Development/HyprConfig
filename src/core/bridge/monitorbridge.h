#pragma once

#include "core/monitors.h"

#include <optional>
#include <QObject>
#include <QString>
#include <QtQml/qqmlregistration.h>
#include <string>

namespace hyprconfig::bridge {

// `Monitor` of the bridge (docs/contracts/ui-bridge.md §5.4): one that is connected, or that has
// values of its own in the target.
//
// As in OptionBridge, a State says what QML last read.
class MonitorBridge : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Monitor)
    QML_UNCREATABLE("Made by the core")
    Q_PROPERTY(QString name READ name CONSTANT)
    Q_PROPERTY(bool supported READ supported CONSTANT)
    Q_PROPERTY(bool connected READ connected NOTIFY connectedChanged)
    Q_PROPERTY(bool hasOverrides READ hasOverrides NOTIFY hasOverridesChanged)
    Q_PROPERTY(bool geometryKnown READ geometryKnown NOTIFY geometryKnownChanged)
    Q_PROPERTY(int x READ x NOTIFY xChanged)
    Q_PROPERTY(int y READ y NOTIFY yChanged)
    Q_PROPERTY(int width READ width NOTIFY widthChanged)
    Q_PROPERTY(int height READ height NOTIFY heightChanged)

  public:
    struct State
    {
        std::optional<core::ConnectedMonitor> connected; // nothing when it is not
        bool hasOverrides = false;
    };

    // `name` can come from the disk and hold anything.
    MonitorBridge(std::string name, State state, QObject *parent = nullptr);

    // The name as the core has it. Two that are not UTF-8 can look the same in name().
    [[nodiscard]] const std::string &key() const { return m_key; }
    // For the target, as OptionBridge::update() and tellChanges().
    State update(State now); // returns the state it had
    [[nodiscard]] const State &state() const { return m_state; }
    void tellChanges(const State &before, const State &now);

    [[nodiscard]] QString name() const;
    [[nodiscard]] bool supported() const;
    [[nodiscard]] bool connected() const { return m_state.connected.has_value(); }
    [[nodiscard]] bool hasOverrides() const { return m_state.hasOverrides; }
    // Hyprland tells where each connected monitor is.
    [[nodiscard]] bool geometryKnown() const { return connected(); }
    [[nodiscard]] int x() const { return geometry().x; }
    [[nodiscard]] int y() const { return geometry().y; }
    [[nodiscard]] int width() const { return geometry().width; }
    [[nodiscard]] int height() const { return geometry().height; }

  signals:
    void connectedChanged();
    void hasOverridesChanged();
    void geometryKnownChanged();
    void xChanged();
    void yChanged();
    void widthChanged();
    void heightChanged();

  private:
    [[nodiscard]] core::ConnectedMonitor geometry() const
    {
        return m_state.connected.value_or(core::ConnectedMonitor{});
    }

    std::string m_key;
    State m_state;
};

} // namespace hyprconfig::bridge
