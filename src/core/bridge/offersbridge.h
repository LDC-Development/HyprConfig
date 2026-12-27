#pragma once

#include "core/bridge/qmlvalue.h"
#include "core/module.h"

#include <QObject>
#include <QString>
#include <QtQml/qqmlregistration.h>

// What the running target offers for the pickers of some formats (docs/contracts/ui-bridge.md
// §5.6). The texts come from other programs, so the UI shows them as plain text.
namespace hyprconfig::bridge {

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
