#include "core/bridge/issuebridge.h"

#include "core/bridge/qmlvalue.h"
#include "core/bridge/valueschemabridge.h"

#include <QLocale>
#include <QVariant>

namespace hyprconfig::bridge {

namespace {

using core::IssueCode;

QString numberText(double number)
{
    // 'g' would write 60000 as 6e+04 in most languages.
    return QLocale().toString(number, 'f', QLocale::FloatingPointShortest);
}

QString numberText(const QVariant &bound)
{
    return bound.isValid() ? numberText(bound.toDouble()) : QString();
}

// What the schema says about the part an issue is about, as the message shows it: a bound, or the
// name of a field. Empty when it says nothing.
QString detailOf(IssueCode code, const ValueSchemaBridge &node)
{
    switch (code) {
    case IssueCode::BelowMinimum:
        return numberText(node.minimum());
    case IssueCode::AboveMaximum:
        return numberText(node.maximum());
    case IssueCode::TooShort:
        // A text of at least one character is one that is not empty.
        return node.minLength() > 1 ? numberText(node.minLength()) : QString();
    case IssueCode::TooLong:
        return numberText(node.maxLength());
    case IssueCode::TooFewItems:
        return numberText(node.minItems());
    case IssueCode::TooManyItems:
        return numberText(node.maxItems());
    case IssueCode::TooFewEntries:
        return numberText(node.minEntries());
    case IssueCode::TooManyEntries:
        return numberText(node.maxEntries());
    case IssueCode::MissingField:
        return node.title().isEmpty() ? node.name() : node.title();
    default:
        return {};
    }
}

} // namespace

IssueValue IssueValue::from(const core::Issue &issue, const ValueSchemaBridge *node)
{
    return {
        .code = static_cast<IssueCodes::Code>(issue.code),
        .message = messageOf(issue.code, node),
        .path = toQml(issue.path),
        .optionId = toQString(issue.optionId),
    };
}

IssueValue IssueValue::about(IssueCode code, const QString &file)
{
    IssueValue issue = from({.code = code, .path = {}, .optionId = {}}, nullptr);
    if (!file.isEmpty()) {
        issue.message = messageOf(code, file);
    }
    return issue;
}

IssueValue IssueValue::aboutHalfWritten(IssueCode code, const QString &file)
{
    IssueValue issue = about(code, file);
    issue.message =
        file.isEmpty()
            ? tr("Only some of the files were written, and they could not be put back. The newest "
                 "backup has them all.")
            : tr("%1 can't be written, and the files written before it could not be put back. The "
                 "newest backup has them all.")
                  .arg(file);
    return issue;
}

IssueValue IssueValue::aboutNotTakenBack()
{
    IssueValue issue = about(IssueCode::TryFailed);
    issue.message =
        tr("The change could not be taken back. It goes away when the program loads its "
           "settings again, at the latest when it starts again.");
    return issue;
}

IssueValue IssueValue::aboutItem(IssueCode code, const QString &item)
{
    IssueValue issue = about(code);
    issue.message =
        code == IssueCode::SetElsewhere
            ? tr("Your own files already have this, so what is saved here does nothing: %1. Take "
                 "one of the two away.")
                  .arg(item)
            : tr("The program does not accept this, so it does nothing: %1.").arg(item);
    return issue;
}

IssueValue IssueValue::aboutNotLoaded(core::OutsideAnswer::UserConfig userConfig)
{
    // Not translated: it is code.
    const auto line = QStringLiteral("require(\"hyprconfig\")");
    IssueValue issue = about(IssueCode::OwnFileNotLoaded);
    issue.message =
        userConfig == core::OutsideAnswer::UserConfig::CaelestiaDotfiles
            ? tr("Hyprland does not load what is saved here yet. Add this line at the end of "
                 "hypr-user.lua, in the folder of Caelestia's configuration: %1. From then on, "
                 "what you save here wins over hypr-vars.lua, and colors saved here stop following "
                 "Caelestia's theme until you reset them.")
                  .arg(line)
            : tr("Hyprland does not load what is saved here yet. Add this line at the end of your "
                 "hyprland.lua: %1")
                  .arg(line);
    return issue;
}

QString IssueValue::messageOf(IssueCode code, const QString &file)
{
    switch (code) {
    case IssueCode::ReadFailed:
        return tr("%1 can't be opened.").arg(file);
    case IssueCode::ParseFailed:
        return tr("%1 has a mistake, so it can't be read.").arg(file);
    case IssueCode::FileTooLarge:
        return tr("%1 is too large to be read.").arg(file);
    case IssueCode::WriteFailed:
        return tr("%1 can't be written, so nothing was changed.").arg(file);
    case IssueCode::FileReadOnly:
        return tr("%1 is read-only, so nothing was changed.").arg(file);
    case IssueCode::ChangedOnDisk:
        return tr("Another program changed %1, so nothing was saved yet. Check your changes and "
                  "save again.")
            .arg(file);
    case IssueCode::OwnFileChanged:
        return tr("%1 was changed outside HyprConfig, and saving replaces it.").arg(file);
    default:
        return messageOf(code, nullptr);
    }
}

// A message never holds a part of the value, which may be sensitive (§9.1): only what the schema
// says. It avoids counted nouns, so it needs no plural forms.
QString IssueValue::messageOf(IssueCode code, const ValueSchemaBridge *node)
{
    const QString detail = node != nullptr ? detailOf(code, *node) : QString();
    const auto text = [&detail](const QString &without, const QString &with) {
        return detail.isEmpty() ? without : with.arg(detail);
    };
    const bool isCommand = node != nullptr && node->format() == ValueSchemaBridge::Command;
    switch (code) {
    case IssueCode::WrongType:
        return tr("This value has the wrong type.");
    case IssueCode::BelowMinimum:
        // Without a bound in the schema, it is that of every whole number.
        return text(tr("This number is too small."), node != nullptr && node->minimumExclusive()
                                                         ? tr("This number must be more than %1.")
                                                         : tr("This number must be at least %1."));
    case IssueCode::AboveMaximum:
        return text(tr("This number is too large."), node != nullptr && node->maximumExclusive()
                                                         ? tr("This number must be less than %1.")
                                                         : tr("This number must be at most %1."));
    case IssueCode::TooShort:
        return text(tr("This text can't be empty."),
                    tr("This text is too short. The minimum length is %1."));
    case IssueCode::TooLong:
        return text(tr("This text is too long."),
                    tr("This text is too long. The maximum length is %1."));
    case IssueCode::NotAllowed:
        return tr("This value is not one of the choices.");
    case IssueCode::BadFormat:
        return isCommand
                   ? tr("A command can't start with \"[\", and there can be no space before or "
                        "after it.")
                   : tr("This text does not have the expected form.");
    case IssueCode::BadCharacter:
        return isCommand ? tr("This command has a character that does not show on the screen, such "
                              "as a line break or a special space.")
                         : tr("This text has a character that is not allowed.");
    case IssueCode::NotFinite:
        return tr("This is not a finite number.");
    case IssueCode::TooFewItems:
        return text(tr("There are too few items."),
                    tr("There are too few items. The minimum is %1."));
    case IssueCode::TooManyItems:
        return text(tr("There are too many items."),
                    tr("There are too many items. The maximum is %1."));
    case IssueCode::DuplicateItem:
        return tr("This item is already in the list.");
    case IssueCode::MissingField:
        return text(tr("A required field is missing."), tr("The field \"%1\" is required."));
    case IssueCode::BadKey:
        return tr("This name is not allowed here.");
    case IssueCode::DuplicateKey:
        return tr("There is already an entry with this name.");
    case IssueCode::TooFewEntries:
        return text(tr("There are too few entries."),
                    tr("There are too few entries. The minimum is %1."));
    case IssueCode::TooManyEntries:
        return text(tr("There are too many entries."),
                    tr("There are too many entries. The maximum is %1."));
    case IssueCode::ReadOnly:
        return tr("This value can't be changed.");
    case IssueCode::Command:
        return tr("This is a command. It can only be changed in the program's own file.");
    case IssueCode::CommandInside:
        return tr("This holds a command, which can only be changed in the program's own file.");
    case IssueCode::FileReadOnly: // that of an operation has the name of the file
        return tr("The file that this option goes in is read-only.");
    case IssueCode::NewFileAtRisk:
        return tr("Restart the program before you change anything in it. It does not know the file "
                  "that HyprConfig made, and would write over it.");
    case IssueCode::NotInScope:
        return tr("This option can't be set here.");
    case IssueCode::NotAvailable:
        return tr("The installed version does not have this option.");
    case IssueCode::NotOrdered:
        return tr("The order of this list can't be changed.");
    case IssueCode::BadPath:
        return tr("This value has no such part.");
    case IssueCode::NoMonitorScope:
        return tr("These settings can't be set for one monitor.");
    case IssueCode::UnsupportedMonitor:
        return tr("The name of this monitor is not supported.");
    case IssueCode::TargetNotReady:
        return tr("These settings can't be changed until they can be read.");
    case IssueCode::Busy:
        return tr("Another change is still running. Try again in a moment.");
    case IssueCode::NotUntested:
        return tr("There is no untested version to accept.");
    case IssueCode::NothingToSave:
        return tr("There are no changes to save.");
    case IssueCode::UnsavedChanges:
        return tr("There are changes that are not saved. Save or discard them first.");
    case IssueCode::UnresolvedConflicts:
        return tr("Another program changed some of the same settings. Choose which values to keep "
                  "first.");
    case IssueCode::NoSuchConflict:
        return tr("There is nothing to choose here any more.");
    case IssueCode::UntestedVersion:
        return tr("HyprConfig was not tested with the installed version. Confirm that you want to "
                  "go on first.");
    case IssueCode::NotTried:
        return tr("Try this change first, so that you can go back if it does not work.");
    case IssueCode::NothingToTry:
        return tr("There is no change to try.");
    case IssueCode::TryFailed:
        return tr("The program did not take this change, so it was taken back.");
    case IssueCode::SetElsewhere:
        return tr("Your own files already have something that is saved here. Take one of the two "
                  "away.");
    case IssueCode::RefusedByTarget:
        return tr("The program does not accept a part of what is saved here.");
    case IssueCode::CommandNotConfirmed:
        return tr("There is a command that you have not confirmed, so nothing was changed. Check "
                  "it first.");
    case IssueCode::BackupFailed:
        return tr("The backup could not be made, so nothing was changed.");
    case IssueCode::ReadFailed: // that of a file has its name
        return tr("This backup can't be read, so nothing was changed.");
    case IssueCode::WriteFailed:
        return tr("The files can't be written, so nothing was changed.");
    case IssueCode::ReloadFailed:
        return tr("The files are saved, but the program did not load them. It will when it starts "
                  "again.");
    case IssueCode::NoSuchBackup:
        return tr("This backup is not there any more.");
    case IssueCode::NoSuchMigration:
        return tr("This update of your files is not there any more.");
    case IssueCode::BadChoice:
        return tr("This is not one of the choices for this update of your files.");
    default: // nothing reports the other codes yet
        return tr("Something went wrong.");
    }
}

} // namespace hyprconfig::bridge
