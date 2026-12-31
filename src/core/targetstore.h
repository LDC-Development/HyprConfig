#pragma once

#include "core/backupstore.h"
#include "core/issue.h"
#include "core/itemcommands.h"
#include "core/json.h"
#include "core/migrate.h"
#include "core/module.h"
#include "core/optionvalues.h"
#include "core/schemabindings.h"
#include "core/schemaloader.h"
#include "core/schemasyntax.h"
#include "core/targetedit.h"

#include <compare>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

// The files of one target: reading them, saving the user's changes with a backup first, and undo
// (docs/contracts/ui-bridge.md §8 and §10, docs/contracts/module-interface.md §3 to §5).
//
// This is the only code that writes to a target's files. It writes to the paths of the module and
// to the app's own state, and nowhere else.
namespace hyprconfig::core {

struct FileProblem
{
    IssueCode code = IssueCode::ReadFailed; // ReadFailed, ParseFailed or FileTooLarge
    std::filesystem::path file;
};

// A file that only HyprConfig writes, as it is now (ui-bridge §5.7).
struct GeneratedFile
{
    enum class State : std::uint8_t
    {
        Written,    // as the app last wrote it
        Changed,    // something else changed it, or the app does not know it
        Missing,    // it is not there
        Unreadable, // it can't be opened, or it is too large
    };

    std::filesystem::path path;
    State state = State::Missing;
    std::string text; // empty unless it is Written or Changed. It can hold anything
    // Whether the app wrote a value of an option with `x-sensitive` into it.
    bool sensitive = false;

    friend bool operator==(const GeneratedFile &, const GeneratedFile &) = default;
};

struct TargetValues
{
    std::vector<schema::SavedValue> values; // for schema::OptionValues
    // Names of monitors that the app does not use (schema-format.md §13, rule 3), sorted. They come
    // from the disk and can hold anything.
    std::vector<std::string> unsupportedMonitors;
};

// How a save or an undo ended (ui-bridge §9.3). With several files, the last one here counts.
enum class StoreOutcome : std::uint8_t
{
    Done,
    NeedsConfirmation, // see acceptChangedOwnFile()
    ChangedOnDisk,     // another program changed a file: load() again, then the user saves again
    Failed,
};

// An option that a save or an undo changed, in one of the files.
struct ChangedOption
{
    std::size_t option = 0;     // index in Catalog::options
    std::filesystem::path file; // as it is in the report

    friend bool operator==(const ChangedOption &, const ChangedOption &) = default;
};

struct StoreResult
{
    StoreOutcome outcome = StoreOutcome::Failed;
    std::vector<Issue> issues;  // why, for any outcome but Done
    std::filesystem::path file; // the file the issue is about, when it is about one
    std::string backupId;       // the backup that was made; empty when nothing changed
    // Writing failed, and so did putting back what was already written: the files are partly
    // changed, and the user has to know.
    bool rollbackFailed = false;

    // Only with Done:
    SaveReport report; // for ModuleCall. Without files when there was nothing to write
    std::vector<std::size_t> needRestart; // the options that changed and have `"x-apply":
                                          // "restart"`, as indexes in Catalog::options, sorted
    std::vector<ChangedOption> changed;   // by file, for ApplyResult::needRestart
};

// A migration that applies to the files of the target now (ui-bridge §11).
struct PendingMigration
{
    std::size_t schema = 0;    // index in the schemas
    std::size_t migration = 0; // index in SchemaFile::migrations
    // The files it changes, with the one that a Rename leads to.
    std::vector<std::filesystem::path> files;
    // The option that its new key belongs to, as an index in Catalog::options of the target's own
    // schema. None for a Remove, or when that schema has no such option.
    std::optional<std::size_t> option;
    bool conflict = false;       // a Rename that finds values at both keys: the user chooses
    bool deletesCommand = false; // see core::deletesCommand()

    friend bool operator==(const PendingMigration &, const PendingMigration &) = default;
};

struct MigrationAnswer
{
    std::string id; // Migration::id
    MigrationChoice choice = MigrationChoice::Apply;
};

// What another program changed since the app read the files of the target.
struct OutsideChanges
{
    // Read again: values() has what they hold now.
    std::vector<std::filesystem::path> read;
    // Left as they were read, because the user has unsaved changes in them. A save finds out, and
    // writes nothing.
    std::vector<std::filesystem::path> waiting;
};

class TargetStore
{
  public:
    // `module` passed checkModules(), and `schema` is for `version`, the installed one, and was
    // loaded with the module's locations. Both must outlive this object.
    //
    // `state` is the folder of the app's own state. The backups go to `backups/<id>` in it
    // (docs/backups.md), and what the app remembers of its own files to `values/<id>`.
    TargetStore(const Module &module, const schema::SchemaFile &schema, schema::Version version,
                const std::filesystem::path &state, BackupStore::Clock clock = {});

    // Reads every file of the target. The first problem found is also in problem(), and then the
    // values are empty and nothing can be saved until a load() works. An undo still can be done.
    std::optional<FileProblem> load();
    [[nodiscard]] bool isLoaded() const { return m_loaded; }
    [[nodiscard]] const std::optional<FileProblem> &problem() const { return m_problem; }

    // What the files set, as the last load(), readChanged(), save() or restore() left them.
    [[nodiscard]] TargetValues values() const;

    // Whether the file that has the option in this scope can't be written, so no change of it can
    // be saved (ui-bridge §6.4). False for a scope that the option does not have.
    [[nodiscard]] bool isReadOnly(std::size_t option, std::string_view monitor) const;
    // Those files, sorted. The folder stands for the files that monitors do not have yet.
    [[nodiscard]] std::vector<std::filesystem::path> readOnlyFiles() const;
    // The files that HyprConfig owns, read again each time, for the user to look at. Nothing is
    // ever taken from them. Empty before the first load() that worked. placesToWatch() has them
    // too.
    [[nodiscard]] std::vector<GeneratedFile> generatedFiles() const;

    // Looks at the files that the target owns, and reads those that another program changed, but
    // for the ones that `unsaved` has changes for (ui-bridge §10.1 and §10.2). A file that can't be
    // read any more is in problem(), as after a load(), and the next call of this reads every file
    // again, also with changes.
    //
    // A file that HyprConfig owns is never read here, so a change of it is for save() to find.
    [[nodiscard]] OutsideChanges readChanged(std::span<const ValueChange> unsaved);
    // Where another program can change something that readChanged() finds, for FileWatch. Also the
    // files that HyprConfig owns, for whether they can be written.
    [[nodiscard]] std::vector<std::filesystem::path> placesToWatch() const;

    // The option, and the item of its list, that each of these lines of the target's file that
    // HyprConfig owns is for, as the app last wrote that file. The first line is 1. Nothing for any
    // other line. The file is made again for that, so ask about all the lines at once.
    struct ItemPlace
    {
        std::size_t option = 0; // in Catalog::options
        std::size_t item = 0;
    };
    [[nodiscard]] std::vector<std::optional<ItemPlace>>
    itemsAt(std::span<const std::size_t> lines) const;

    // The values for Module::tryValues(), before a save() of the same changes: those of the options
    // with `x-tryFirst`, as the file would have them after it. An option that the changes reset is
    // not among them. Or why save() would refuse one of these changes. Needs a load() that worked,
    // and reads and writes nothing.
    [[nodiscard]] std::variant<std::vector<StoredValue>, std::vector<Issue>>
    valuesToTry(std::span<const ValueChange> changes) const;

    // Writes the changes, each made from what values() has. Before that:
    // 1. checks them (changeValues()). Failed, with the issues. In a file that HyprConfig owns,
    //    that includes a part of the value that was already wrong;
    // 2. checks that no other program changed the files to write since they were read. For one that
    //    the target owns, ChangedOnDisk. For one that HyprConfig owns, NeedsConfirmation with
    //    OwnFileChanged. And that each one can be written, or else FileReadOnly;
    // 3. makes one backup of all of them (BackupFailed).
    // When one of the writes fails, the files already written are put back from the backup
    // (WriteFailed), and then the backup goes away.
    // WriteFailed also comes, before anything is written, when two of the files are the same one
    // through a link, and when the app's own state is a link.
    //
    // TargetNotReady without a load() that worked.
    [[nodiscard]] StoreResult save(std::span<const ValueChange> changes);

    // The migrations that apply to what the files hold, as values() has it, in the order they run
    // in. None without a load() that worked. `schemas` are all the files of the target, from
    // loadSchemas(), with the one of this object among them.
    [[nodiscard]] std::vector<PendingMigration>
    migrations(std::span<const schema::SchemaFile> schemas) const;

    // The commands that a save of these changes would put into a file of HyprConfig, and that the
    // user has not confirmed (ui-bridge §8.5). Each of them once. Without changes, those of the
    // files as they are, which a migration writes again.
    //
    // What the file already runs needs no new yes, as long as the file is still the one that the
    // app wrote. The app's own state does not count: it is a file like any other, and a command
    // that is only there is one that the user never saw.
    [[nodiscard]] std::vector<ChosenCommand>
    commandsToConfirm(std::span<const ValueChange> changes) const;
    // The user has seen the whole command and wants it. It holds until something was written, or
    // until forgetConfirmed().
    void confirm(ChosenCommand command) { m_confirmed.push_back(std::move(command)); }
    void forgetConfirmed() { m_confirmed.clear(); }

    // Runs the chosen migrations, and leaves the others alone (applyMigrations()). A file that this
    // creates can be read by nobody who could not read all the files that the migrations change,
    // because a value may come from any of them. The files are
    // checked, backed up and written as in a save(), from its step 2 on.
    //
    // NoSuchMigration, BadChoice and TargetNotReady come before anything is written.
    [[nodiscard]] StoreResult migrate(std::span<const schema::SchemaFile> schemas,
                                      std::span<const MigrationAnswer> answers);

    // Lets a save or a migration replace the files of HyprConfig that the last one ended with
    // NeedsConfirmation for. It holds until a save, a migration or an undo has written, and only
    // while each of them is still what the user was asked about: one that changed again is asked
    // about again.
    void acceptChangedOwnFile();

    // The backups, newest first. The app's own state is not among their files.
    [[nodiscard]] std::vector<BackupInfo> backups() const;

    // Puts the files of a backup back, after making a backup of how they are now, and reads
    // everything again: see problem(). The errors are those of BackupStore::restore().
    //
    // A file that HyprConfig owns never goes away, because the user's own config loads it. Where
    // the backup has none, it gets the text for no values.
    [[nodiscard]] StoreResult restore(std::string_view id);

  private:
    // The locations with one path root: one file, or one for each monitor.
    struct Group
    {
        std::string pathRoot;
        std::size_t location = 0;          // the first of them
        LocationFile file;                 // its path in normal form, as a backup has it
        std::optional<LocationFile> state; // set exactly for a file that HyprConfig owns
    };
    struct FileId
    {
        std::size_t group = 0;
        std::string monitor; // set exactly when each monitor has a file

        friend auto operator<=>(const FileId &, const FileId &) = default;
    };
    // What a file held when it was read or written. By default, that of no file.
    struct Known
    {
        std::optional<std::string> bytes; // of a file the target owns; nothing without a file
        bool hasState = false;            // of a file HyprConfig owns, also when it is not readable
        std::string textHash;             // of a file HyprConfig owns
        json::Value values;               // always an object
    };
    // A file to write, and the values it will hold.
    struct NewFile
    {
        FileId id;
        json::Value values;
        std::optional<std::filesystem::perms> limit; // of the permissions, when it is a new file
    };
    // What a save changes, or why it can't.
    struct Changed
    {
        std::vector<NewFile> files; // only those that become different
        std::set<std::size_t> options;
        std::vector<Issue> issues;
    };
    struct Plan;

    [[nodiscard]] std::filesystem::path pathOfFile(const FileId &id) const;
    // The same file, as the module wrote its path. For the module, which can compare it.
    [[nodiscard]] std::filesystem::path pathForModule(const FileId &id) const;
    [[nodiscard]] std::filesystem::path pathOfState(const FileId &id) const;
    // The file at `path`, one of the target's or the state of one.
    [[nodiscard]] std::optional<FileId> fileAt(const std::filesystem::path &path) const;

    // The file that has the option in a scope. Nothing when it can't be set in that scope.
    [[nodiscard]] std::optional<FileId> fileOf(std::size_t option, std::string_view monitor) const;
    // Finds out again which files can't be written.
    void findReadOnly();

    // What the files hold, for the migrations.
    [[nodiscard]] std::vector<FileTree> trees() const;
    // The file that a migration means, which may not be there.
    [[nodiscard]] FileId fileOf(std::string_view pathRoot, std::string monitor) const;
    // The option of the target's schema that the key at `place` belongs to.
    [[nodiscard]] std::optional<std::size_t> optionOf(const schema::Place &place) const;

    // The files of a group: the one it has, or that of each monitor that has one.
    [[nodiscard]] std::variant<std::vector<FileId>, FileProblem>
    findFiles(std::size_t group, std::vector<std::string> &unsupported) const;
    // What the app knows of a file once it has read it.
    [[nodiscard]] std::variant<Known, FileProblem> read(const FileId &id) const;
    // Whether the app knows the file, one that the target owns, as holding this.
    [[nodiscard]] static bool isKnown(const std::map<FileId, Known> &files, const FileId &id,
                                      const std::optional<std::string> &bytes);
    // readChanged() for one group. What it reads goes to `changed`.
    [[nodiscard]] std::optional<FileProblem> readChangedIn(std::size_t group,
                                                           const std::set<FileId> &edited,
                                                           std::map<FileId, Known> &changed,
                                                           std::vector<std::string> &unsupported,
                                                           OutsideChanges &found) const;
    [[nodiscard]] std::optional<std::string> textOf(const FileId &id,
                                                    const json::Value &values) const;
    // What one file sets, as values() has it.
    [[nodiscard]] std::vector<schema::SavedValue> valuesIn(const FileId &id) const;
    // Adds the options that the file sets to something else than `before`.
    void addChanged(StoreResult &result, const FileId &id,
                    const std::vector<schema::SavedValue> &before) const;

    // Checks the changes, and puts them in the values of their files.
    [[nodiscard]] Changed change(std::span<const ValueChange> changes) const;
    // The commands that the file has with these values, and those that it runs now.
    [[nodiscard]] std::vector<WrittenCommand> commandsWith(const FileId &id,
                                                           const json::Value &values) const;
    [[nodiscard]] std::vector<ChosenCommand> commandsNow(const FileId &id) const;
    // commandsToConfirm() for one file that will hold these values.
    [[nodiscard]] std::vector<ChosenCommand> unconfirmedIn(const FileId &id,
                                                           const json::Value &values) const;
    // The steps of a save. Each says why it stops, and then nothing was written, or it was put
    // back.
    [[nodiscard]] StoreResult write(std::vector<NewFile> files, BackupReason reason);
    [[nodiscard]] std::optional<StoreResult> plan(std::vector<NewFile> files, Plan &plan) const;
    // Why the file may not be written at all, or nothing.
    [[nodiscard]] std::optional<StoreResult> refuseWrite(const FileId &id) const;
    // Whether the file is still as the app knows it. Sets how it is about to change.
    [[nodiscard]] std::optional<StoreResult> check(const FileId &id, FileChange &change);
    [[nodiscard]] std::optional<StoreResult> checkAll(Plan &plan);
    [[nodiscard]] std::optional<StoreResult> writeAll(const Plan &plan,
                                                      const std::string &backupId);

    const Module &m_module;
    const schema::SchemaFile &m_schema;
    schema::Version m_version;
    std::vector<Group> m_groups;
    std::vector<std::size_t> m_groupOf; // by location
    BackupStore m_backups;

    std::map<FileId, Known> m_files; // as last read, also while a problem() keeps them from it
    std::vector<std::string> m_unsupported; // the folders that name no monitor
    std::set<FileId> m_readOnly;            // those of m_files that can't be written
    std::optional<FileProblem> m_problem;
    bool m_loaded = false;
    // For each file of HyprConfig that something else changed, which version of it (versionOf()).
    std::map<FileId, std::string> m_asked;           // the user was asked about, by the last save
    std::map<FileId, std::string> m_accepted;        // the user agreed to replace
    std::vector<ChosenCommand> m_confirmed;          // by the user, and not written yet
    std::vector<std::filesystem::path> m_newFolders; // since the app started
};

} // namespace hyprconfig::core
