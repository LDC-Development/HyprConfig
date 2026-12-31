#pragma once

#include <QObject>
#include <QString>
#include <QtQml/qqmlregistration.h>

Q_MOC_INCLUDE("core/bridge/optionbridge.h")

namespace hyprconfig::bridge {

class OptionBridge;

// `chosenCommand` of the bridge: a command that a save would write and that the user has not
// confirmed (docs/contracts/ui-bridge.md §8.5).
class ChosenCommandValue
{
    Q_GADGET
    QML_VALUE_TYPE(chosenCommand)
    Q_PROPERTY(QString command MEMBER command)
    Q_PROPERTY(hyprconfig::bridge::OptionBridge *option MEMBER option)
    Q_PROPERTY(int item MEMBER item)
    Q_PROPERTY(bool onLockScreen MEMBER onLockScreen)

  public:
    QString command; // all of it
    OptionBridge *option = nullptr;
    int item = 0; // index in the list of the option
    bool onLockScreen = false;

    friend bool operator==(const ChosenCommandValue &, const ChosenCommandValue &) = default;
};

} // namespace hyprconfig::bridge
