#pragma once

#include "core/bridge/issuebridge.h"
#include "core/optionvalues.h"

#include <cstddef>
#include <QObject>
#include <QString>
#include <QtQml/qqmlregistration.h>
#include <QVariant>

Q_MOC_INCLUDE("core/bridge/optionbridge.h")

namespace hyprconfig::bridge {

class OptionBridge;
class TargetBridge;

// `Conflict` of the bridge (docs/contracts/ui-bridge.md §10.2): an option that the user and another
// program both changed, in one scope.
//
// Both values can change while it is in the list: the user can go on editing the option, and the
// file can change again. As in OptionBridge, a State says what QML last read.
class ConflictBridge : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Conflict)
    QML_UNCREATABLE("Made by the core")
    Q_PROPERTY(hyprconfig::bridge::OptionBridge *option READ option CONSTANT)
    Q_PROPERTY(QString scopeMonitor READ scopeMonitor CONSTANT)
    Q_PROPERTY(QVariant mine READ mine NOTIFY mineChanged)
    Q_PROPERTY(bool mineSet READ mineSet NOTIFY mineSetChanged)
    Q_PROPERTY(QVariant theirs READ theirs NOTIFY theirsChanged)
    Q_PROPERTY(bool theirsSet READ theirsSet NOTIFY theirsSetChanged)

  public:
    struct State
    {
        core::schema::SharedValue mine;   // null when the user's edit was a reset
        core::schema::SharedValue theirs; // null when the other program removed it
    };

    // `conflict` is one of the values of `target`, its parent.
    ConflictBridge(core::schema::ValueConflict conflict, TargetBridge *target);

    [[nodiscard]] bool isAbout(const core::schema::ValueConflict &conflict) const;
    // For the target, as OptionBridge::update() and tellChanges().
    State update(); // returns the state it had
    [[nodiscard]] const State &state() const { return m_state; }
    void tellChanges(const State &before, const State &now);

    [[nodiscard]] OptionBridge *option() const;
    [[nodiscard]] QString scopeMonitor() const;
    [[nodiscard]] QVariant mine() const;
    [[nodiscard]] bool mineSet() const { return m_state.mine != nullptr; }
    [[nodiscard]] QVariant theirs() const;
    [[nodiscard]] bool theirsSet() const { return m_state.theirs != nullptr; }

    // Keeps the user's value as a change that is not saved, or drops it for the one in the file.
    // Then the conflict is over and leaves the list.
    Q_INVOKABLE hyprconfig::bridge::EditResultValue resolve(bool keepMine);

  signals:
    void mineChanged();
    void mineSetChanged();
    void theirsChanged();
    void theirsSetChanged();

  private:
    core::schema::ValueConflict m_conflict;
    TargetBridge *m_target;
    State m_state;
};

} // namespace hyprconfig::bridge
