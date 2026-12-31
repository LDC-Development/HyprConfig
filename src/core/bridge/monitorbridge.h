#pragma once

#include "core/monitors.h"

#include <optional>
#include <QObject>
#include <QString>
#include <QStringList>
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
    Q_PROPERTY(QString description READ description NOTIFY descriptionChanged)
    Q_PROPERTY(bool turnedOn READ turnedOn NOTIFY turnedOnChanged)
    Q_PROPERTY(QStringList modes READ modes NOTIFY modesChanged)
    Q_PROPERTY(QString mode READ mode NOTIFY modeChanged)
    Q_PROPERTY(double scale READ scale NOTIFY scaleChanged)
    Q_PROPERTY(int rotation READ rotation NOTIFY rotationChanged)
    Q_PROPERTY(QString mirrorOf READ mirrorOf NOTIFY mirrorOfChanged)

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
    // Hyprland tells where each monitor is that it uses.
    [[nodiscard]] bool geometryKnown() const { return turnedOn(); }
    [[nodiscard]] int x() const { return now().x; }
    [[nodiscard]] int y() const { return now().y; }
    [[nodiscard]] int width() const { return now().width; }
    [[nodiscard]] int height() const { return now().height; }
    [[nodiscard]] QString description() const;
    [[nodiscard]] bool turnedOn() const { return isOn(m_state); }
    [[nodiscard]] QStringList modes() const;
    [[nodiscard]] QString mode() const;
    [[nodiscard]] double scale() const { return now().scale; }
    [[nodiscard]] int rotation() const { return now().rotation; }
    [[nodiscard]] QString mirrorOf() const;

  signals:
    void connectedChanged();
    void hasOverridesChanged();
    void geometryKnownChanged();
    void xChanged();
    void yChanged();
    void widthChanged();
    void heightChanged();
    void descriptionChanged();
    void turnedOnChanged();
    void modesChanged();
    void modeChanged();
    void scaleChanged();
    void rotationChanged();
    void mirrorOfChanged();

  private:
    [[nodiscard]] static bool isOn(const State &state)
    {
        return state.connected.has_value() && state.connected->turnedOn;
    }
    // What Hyprland says of it, or what counts for a monitor that is not connected.
    [[nodiscard]] core::ConnectedMonitor now() const
    {
        return m_state.connected.value_or(core::ConnectedMonitor{});
    }

    std::string m_key;
    State m_state;
};

} // namespace hyprconfig::bridge
