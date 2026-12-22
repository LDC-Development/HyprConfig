#pragma once

#include <cstdint>
#include <QObject>
#include <QString>
#include <QtQml/qqmlregistration.h>
#include <QVariantList>

// `Issue` and `issue` of the bridge (docs/contracts/ui-bridge.md §9.1 and §9.4).
namespace hyprconfig::bridge {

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
};
Q_ENUM_NS(Code)
} // namespace IssueCodes

class IssueValue
{
    Q_GADGET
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

    friend bool operator==(const IssueValue &, const IssueValue &) = default;
};

} // namespace hyprconfig::bridge
