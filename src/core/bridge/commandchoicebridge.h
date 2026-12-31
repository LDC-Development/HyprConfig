#pragma once

#include <QObject>
#include <QString>
#include <QtQml/qqmlregistration.h>

namespace hyprconfig::bridge {

// `commandChoice` of the bridge: a command that the user can pick instead of typing one
// (docs/contracts/ui-bridge.md §4.2 and §5.6). The name can come from any program, so the UI shows
// it as plain text, and next to the command.
class CommandChoiceValue
{
    Q_GADGET
    QML_VALUE_TYPE(commandChoice)
    Q_PROPERTY(QString name MEMBER name)
    Q_PROPERTY(QString command MEMBER command)

  public:
    QString name;
    QString command; // all of it

    friend bool operator==(const CommandChoiceValue &, const CommandChoiceValue &) = default;
};

} // namespace hyprconfig::bridge
