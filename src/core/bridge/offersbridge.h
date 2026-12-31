#pragma once

#include "core/bridge/qmlvalue.h"
#include "core/module.h"

#include <QObject>
#include <QString>
#include <QtQml/qqmlregistration.h>
#include <utility>

// What the running target offers for the pickers of some formats (docs/contracts/ui-bridge.md
// §5.6). The texts come from other programs, so the UI shows them as plain text.
namespace hyprconfig::bridge {

// `inputDevice` of the bridge, for the format `input-device`.
class InputDeviceValue
{
    Q_GADGET
    QML_VALUE_TYPE(inputDevice)
    Q_PROPERTY(QString name MEMBER name)
    Q_PROPERTY(QString kind MEMBER kind)

  public:
    QString name;
    QString kind; // `mouse`, `touchpad` or `keyboard`

    [[nodiscard]] static InputDeviceValue from(const core::InputDevice &device)
    {
        using Kind = core::InputDevice::Kind;
        QString kind = QStringLiteral("mouse");
        if (device.kind == Kind::Touchpad) {
            kind = QStringLiteral("touchpad");
        } else if (device.kind == Kind::Keyboard) {
            kind = QStringLiteral("keyboard");
        }
        return {.name = toQString(device.name), .kind = std::move(kind)};
    }

    friend bool operator==(const InputDeviceValue &, const InputDeviceValue &) = default;
};

// `globalShortcut` of the bridge, for the format `global-shortcut`.
class GlobalShortcutValue
{
    Q_GADGET
    QML_VALUE_TYPE(globalShortcut)
    Q_PROPERTY(QString name MEMBER name)
    Q_PROPERTY(QString description MEMBER description)

  public:
    QString name;
    QString description; // may be empty

    [[nodiscard]] static GlobalShortcutValue from(const core::GlobalShortcut &shortcut)
    {
        return {.name = toQString(shortcut.name), .description = toQString(shortcut.description)};
    }

    friend bool operator==(const GlobalShortcutValue &, const GlobalShortcutValue &) = default;
};

} // namespace hyprconfig::bridge
