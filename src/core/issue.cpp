#include "core/issue.h"

namespace hyprconfig::core {

std::string_view issueCodeName(IssueCode code)
{
    // No default case: with -Wall the compiler warns about any code missing here.
    switch (code) {
    case IssueCode::WrongType:
        return "WrongType";
    case IssueCode::BelowMinimum:
        return "BelowMinimum";
    case IssueCode::AboveMaximum:
        return "AboveMaximum";
    case IssueCode::TooShort:
        return "TooShort";
    case IssueCode::TooLong:
        return "TooLong";
    case IssueCode::NotAllowed:
        return "NotAllowed";
    case IssueCode::BadFormat:
        return "BadFormat";
    case IssueCode::BadCharacter:
        return "BadCharacter";
    case IssueCode::NotFinite:
        return "NotFinite";
    case IssueCode::TooFewItems:
        return "TooFewItems";
    case IssueCode::TooManyItems:
        return "TooManyItems";
    case IssueCode::DuplicateItem:
        return "DuplicateItem";
    case IssueCode::MissingField:
        return "MissingField";
    case IssueCode::BadKey:
        return "BadKey";
    case IssueCode::DuplicateKey:
        return "DuplicateKey";
    case IssueCode::TooFewEntries:
        return "TooFewEntries";
    case IssueCode::TooManyEntries:
        return "TooManyEntries";
    case IssueCode::ReadOnly:
        return "ReadOnly";
    case IssueCode::Command:
        return "Command";
    case IssueCode::CommandInside:
        return "CommandInside";
    case IssueCode::NotInScope:
        return "NotInScope";
    case IssueCode::NotAvailable:
        return "NotAvailable";
    case IssueCode::NotOrdered:
        return "NotOrdered";
    case IssueCode::BadPath:
        return "BadPath";
    case IssueCode::NoSuchOption:
        return "NoSuchOption";
    case IssueCode::NoMonitorScope:
        return "NoMonitorScope";
    case IssueCode::UnsupportedMonitor:
        return "UnsupportedMonitor";
    case IssueCode::TargetNotReady:
        return "TargetNotReady";
    case IssueCode::Busy:
        return "Busy";
    case IssueCode::NotUntested:
        return "NotUntested";
    case IssueCode::NotInstalled:
        return "NotInstalled";
    case IssueCode::NotDetected:
        return "NotDetected";
    case IssueCode::TooOld:
        return "TooOld";
    case IssueCode::NoSchema:
        return "NoSchema";
    case IssueCode::SchemaInvalid:
        return "SchemaInvalid";
    case IssueCode::ReadFailed:
        return "ReadFailed";
    case IssueCode::ParseFailed:
        return "ParseFailed";
    case IssueCode::FileTooLarge:
        return "FileTooLarge";
    case IssueCode::OwnFileNotLoaded:
        return "OwnFileNotLoaded";
    case IssueCode::NothingToSave:
        return "NothingToSave";
    case IssueCode::UnsavedChanges:
        return "UnsavedChanges";
    case IssueCode::UnresolvedConflicts:
        return "UnresolvedConflicts";
    case IssueCode::UntestedVersion:
        return "UntestedVersion";
    case IssueCode::OwnFileChanged:
        return "OwnFileChanged";
    case IssueCode::ChangedOnDisk:
        return "ChangedOnDisk";
    case IssueCode::BackupFailed:
        return "BackupFailed";
    case IssueCode::WriteFailed:
        return "WriteFailed";
    case IssueCode::ReloadFailed:
        return "ReloadFailed";
    case IssueCode::NoSuchBackup:
        return "NoSuchBackup";
    case IssueCode::NoSuchMigration:
        return "NoSuchMigration";
    case IssueCode::NoSuchConflict:
        return "NoSuchConflict";
    case IssueCode::BadChoice:
        return "BadChoice";
    case IssueCode::OldConfigFormat:
        return "OldConfigFormat";
    case IssueCode::NotTried:
        return "NotTried";
    case IssueCode::NothingToTry:
        return "NothingToTry";
    case IssueCode::TryFailed:
        return "TryFailed";
    }
    return {}; // Only reached for a value outside the enum.
}

} // namespace hyprconfig::core
