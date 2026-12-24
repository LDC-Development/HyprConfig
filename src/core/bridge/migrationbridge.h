#pragma once

#include "core/migrate.h"
#include "core/schemamigrations.h"
#include "core/schematranslation.h"
#include "core/targetstore.h"

#include <cstdint>
#include <optional>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QtQml/qqmlregistration.h>
#include <QVariant>

Q_MOC_INCLUDE("core/bridge/optionbridge.h")

namespace hyprconfig::bridge {

class OptionBridge;

// `Migration` of the bridge (docs/contracts/ui-bridge.md §11): a key that changed in a new version
// of the target, and that the user's files still have in the old form.
//
// Nothing in it changes. When something of it would, the target makes a new list.
class MigrationBridge : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Migration)
    QML_UNCREATABLE("Made by the core")
    Q_PROPERTY(QString id READ id CONSTANT)
    Q_PROPERTY(Op op READ op CONSTANT)
    Q_PROPERTY(QString inVersion READ inVersion CONSTANT)
    Q_PROPERTY(QString summary READ summary CONSTANT)
    Q_PROPERTY(QString note READ note CONSTANT)
    Q_PROPERTY(hyprconfig::bridge::OptionBridge *option READ option CONSTANT)
    Q_PROPERTY(QStringList files READ files CONSTANT)
    Q_PROPERTY(bool conflict READ conflict CONSTANT)
    Q_PROPERTY(bool deletesCommand READ deletesCommand CONSTANT)
    Q_PROPERTY(bool movesCommand READ movesCommand CONSTANT)

  public:
    // core::schema::Migration::Op for QML: the same names, in the same order.
    enum Op : std::uint8_t
    {
        Rename,
        Remove,
        Retype,
        RenameValue,
    };
    Q_ENUM(Op)

    // core::MigrationChoice for QML: the same names, in the same order.
    enum Choice : std::uint8_t
    {
        Apply,
        KeepNew,
        UseOld,
    };
    Q_ENUM(Choice)

    // `migration` is the one that `pending` is about, and `option` that of
    // PendingMigration::option.
    MigrationBridge(core::PendingMigration pending, const core::schema::Migration &migration,
                    const core::schema::Translation &translation, OptionBridge *option,
                    QObject *parent = nullptr);

    [[nodiscard]] const core::PendingMigration &pending() const { return m_pending; }
    // A choice from QML. Nothing when it is not one, or not one for this migration.
    [[nodiscard]] std::optional<core::MigrationChoice> toChoice(const QVariant &choice) const;

    [[nodiscard]] QString id() const { return m_id; }
    [[nodiscard]] Op op() const { return m_op; }
    [[nodiscard]] QString inVersion() const { return m_inVersion; }
    [[nodiscard]] QString summary() const { return m_summary; }
    [[nodiscard]] QString note() const { return m_note; }
    [[nodiscard]] OptionBridge *option() const { return m_option; }
    [[nodiscard]] QStringList files() const { return m_files; }
    [[nodiscard]] bool conflict() const { return m_pending.conflict; }
    [[nodiscard]] bool deletesCommand() const { return m_pending.deletesCommand; }
    // No migration does in version 1 of the schema format (schema-format.md §11.3).
    [[nodiscard]] static bool movesCommand() { return false; }

  private:
    core::PendingMigration m_pending;
    QString m_id;
    Op m_op;
    QString m_inVersion;
    QString m_summary;
    QString m_note;
    OptionBridge *m_option;
    QStringList m_files; // display names
};

} // namespace hyprconfig::bridge
