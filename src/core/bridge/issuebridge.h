#pragma once

#include "core/issue.h"
#include "core/module.h"

#include <cstdint>
#include <QCoreApplication>
#include <QList>
#include <QObject>
#include <QString>
#include <QtQml/qqmlregistration.h>
#include <QVariantList>

// `Issue`, `issue` and `editResult` of the bridge (docs/contracts/ui-bridge.md §9.1, §9.2 and
// §9.4).
namespace hyprconfig::bridge {

class ValueSchemaBridge;

namespace IssueCodes {
Q_NAMESPACE
QML_NAMED_ELEMENT(Issue)

// core::IssueCode for QML: the same names, in the same order.
enum Code : std::uint8_t
{
    WrongType,
    BelowMinimum,
    AboveMaximum,
    TooShort,
    TooLong,
    NotAllowed,
    BadFormat,
    BadCharacter,
    NotFinite,
    TooFewItems,
    TooManyItems,
    DuplicateItem,
    MissingField,
    BadKey,
    DuplicateKey,
    TooFewEntries,
    TooManyEntries,
    ReadOnly,
    Command,
    CommandInside,
    NotInScope,
    NotAvailable,
    NotOrdered,
    BadPath,
    NoSuchOption,
    NoMonitorScope,
    UnsupportedMonitor,
    TargetNotReady,
    Busy,
    NotUntested,
    NotInstalled,
    NotDetected,
    TooOld,
    NoSchema,
    SchemaInvalid,
    ReadFailed,
    ParseFailed,
    FileTooLarge,
    OwnFileNotLoaded,
    NewFileAtRisk,
    FileReadOnly,
    NothingToSave,
    UnsavedChanges,
    UnresolvedConflicts,
    UntestedVersion,
    OwnFileChanged,
    ChangedOnDisk,
    BackupFailed,
    WriteFailed,
    ReloadFailed,
    NoSuchBackup,
    NoSuchMigration,
    NoSuchConflict,
    BadChoice,
    OldConfigFormat,
    NotTried,
    NothingToTry,
    TryFailed,
    SetElsewhere,
    RefusedByTarget,
    CommandNotConfirmed,
};
Q_ENUM_NS(Code)
} // namespace IssueCodes

class IssueValue
{
    Q_GADGET
    Q_DECLARE_TR_FUNCTIONS(Issue)
    QML_VALUE_TYPE(issue)
    Q_PROPERTY(hyprconfig::bridge::IssueCodes::Code code MEMBER code)
    Q_PROPERTY(QString message MEMBER message)
    Q_PROPERTY(QVariantList path MEMBER path)
    Q_PROPERTY(QString optionId MEMBER optionId)

  public:
    IssueCodes::Code code = IssueCodes::WrongType;
    QString message; // never holds the value of a sensitive option
    QVariantList path;
    QString optionId;

    // `issue` for QML, with its message in the language of the app's translator. `node` is the
    // schema of the part at the issue's path, for its bounds; null when there is none.
    [[nodiscard]] static IssueValue from(const core::Issue &issue, const ValueSchemaBridge *node);

    // An issue that is about no value. `file` is the display name of the file it is about, empty
    // when it is about none.
    [[nodiscard]] static IssueValue about(core::IssueCode code, const QString &file = {});
    // A write failed, and so did putting back what was already written.
    [[nodiscard]] static IssueValue aboutHalfWritten(core::IssueCode code, const QString &file);
    // The target may go on using a change that was only tried (TryFailed).
    [[nodiscard]] static IssueValue aboutNotTakenBack();
    // The target reported an error for an item of a list (SetElsewhere or RefusedByTarget), which
    // `item` names for the user.
    [[nodiscard]] static IssueValue aboutItem(core::IssueCode code, const QString &item);
    // The user's config does not load HyprConfig's file (OwnFileNotLoaded), with the line to add.
    [[nodiscard]] static IssueValue aboutNotLoaded(core::OutsideAnswer::UserConfig userConfig);

    friend bool operator==(const IssueValue &, const IssueValue &) = default;

  private:
    [[nodiscard]] static QString messageOf(core::IssueCode code, const ValueSchemaBridge *node);
    [[nodiscard]] static QString messageOf(core::IssueCode code, const QString &file);
};

class EditResultValue
{
    Q_GADGET
    QML_VALUE_TYPE(editResult)
    Q_PROPERTY(bool ok READ ok)
    Q_PROPERTY(QList<hyprconfig::bridge::IssueValue> issues MEMBER issues)

  public:
    QList<IssueValue> issues; // why the call was refused

    [[nodiscard]] bool ok() const { return issues.isEmpty(); }

    // A call that was refused, for a reason that is about no value.
    [[nodiscard]] static EditResultValue refused(core::IssueCode code)
    {
        return {.issues = {IssueValue::about(code)}};
    }
};

} // namespace hyprconfig::bridge
