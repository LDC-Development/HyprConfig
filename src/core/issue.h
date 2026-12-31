#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

// The problems the core reports: the issue codes of the ui-bridge contract
// (docs/contracts/ui-bridge.md, §9.1 and §9.4), in std types. The bridge turns an Issue into the
// `issue` the UI sees and adds the translated message; the core never builds user-facing text.
namespace hyprconfig::core {

// Stable codes, in the order and groups of ui-bridge §9.4. The list can grow; a code is never
// renamed or given another meaning. issueCodeName() gives the name used in the contract.
// A new code goes at the end of the enum, and kLastIssueCode must then name it, so that
// kIssueCodeCount and the tests that walk every code include it.
enum class IssueCode : std::uint8_t
{
    // Value checks (schema contract §5)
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

    // Edits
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

    // Target state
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

    // Operations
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

    // Added later: the target state once more
    OldConfigFormat,

    // Added later: trying a change
    NotTried,
    NothingToTry,
    TryFailed,

    // Added later: what the target says about HyprConfig's file
    SetElsewhere,
    RefusedByTarget,

    // Added later: commands that the user chose
    CommandNotConfirmed,
};

// The last code of the enum. Update it whenever a code is added at the end.
inline constexpr IssueCode kLastIssueCode = IssueCode::CommandNotConfirmed;

// The number of codes. Codes are numbered from 0 in declaration order, so tests and the bridge
// can walk the whole list.
inline constexpr std::size_t kIssueCodeCount = static_cast<std::size_t>(kLastIssueCode) + 1;

// The code's name exactly as ui-bridge §9.4 writes it, for example "WrongType".
[[nodiscard]] std::string_view issueCodeName(IssueCode code);

// One step of a path inside an option's value (ui-bridge §6.7): a string is a group field or a
// map key, a number is a list index counted from 0.
using ValuePathStep = std::variant<std::string, std::size_t>;

struct Issue
{
    IssueCode code = IssueCode::WrongType;
    // Where inside the option's value; empty for the whole value, or when the issue is not
    // about a value.
    std::vector<ValuePathStep> path;
    // The option the issue is about, or empty.
    std::string optionId;

    friend bool operator==(const Issue &, const Issue &) = default;
};

} // namespace hyprconfig::core
