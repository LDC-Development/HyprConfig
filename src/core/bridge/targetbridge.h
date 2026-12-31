#pragma once

#include "core/backupstore.h"
#include "core/bridge/chosencommandbridge.h"
#include "core/bridge/commandchoicebridge.h"
#include "core/bridge/generatedfilebridge.h"
#include "core/bridge/issuebridge.h"
#include "core/bridge/offersbridge.h"
#include "core/bridge/operationbridge.h"
#include "core/confirmedversions.h"
#include "core/issue.h"
#include "core/module.h"
#include "core/monitors.h"
#include "core/optionsearch.h"
#include "core/optionvalues.h"
#include "core/schemacatalog.h"
#include "core/schemaloader.h"
#include "core/schemasyntax.h"
#include "core/schematranslation.h"
#include "core/targetedit.h"
#include "core/targetstore.h"
#include "core/versiondetect.h"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QtQml/qqmlregistration.h>
#include <QVariantList>
#include <set>
#include <string>
#include <variant>
#include <vector>

Q_MOC_INCLUDE("core/bridge/conflictbridge.h")
Q_MOC_INCLUDE("core/bridge/migrationbridge.h")
Q_MOC_INCLUDE("core/bridge/monitorbridge.h")
Q_MOC_INCLUDE("core/bridge/optionbridge.h")
Q_MOC_INCLUDE("core/bridge/pagebridge.h")

namespace hyprconfig::bridge {

class ConflictBridge;
class MigrationBridge;
class MonitorBridge;
class OptionBridge;
class OptionPageBridge;
struct TargetFiles;

// `Target` of the bridge (docs/contracts/ui-bridge.md §5): one program that HyprConfig configures.
//
// It starts as Detecting, and shows what the core finds out in the three steps below:
// setDetected(), and then openFiles(), from which on it reads and writes the files by itself.
class TargetBridge : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Target)
    QML_UNCREATABLE("Made by the core")

  public:
    enum Status : std::uint8_t
    {
        Detecting,
        Loading,
        Ready,
        Unsupported,
        Failed,
    };
    Q_ENUM(Status)

    enum VersionState : std::uint8_t
    {
        VersionUnknown,
        VersionExact,
        VersionUntested,
        VersionUnsupported,
    };
    Q_ENUM(VersionState)

    // core::version::UnsupportedReason for QML: the same names, in the same order.
    enum UnsupportedReason : std::uint8_t
    {
        None,
        NotInstalled,
        NotDetected,
        TooOld,
        NoSchema,
        OldConfigFormat,
    };
    Q_ENUM(UnsupportedReason)

    // A file of the user that can't be read safely.
    struct UnreadableFile
    {
        core::IssueCode why = core::IssueCode::ReadFailed; // or ParseFailed or FileTooLarge
        QString name;                                      // for display
    };

    // How many changes signal handlers can make in answer to one, that one included. More than the
    // options of any target, so that a handler can change them all.
    static constexpr std::size_t kMaxChangesInARow = 1000;

  private:
    Q_PROPERTY(QString id READ id CONSTANT)
    Q_PROPERTY(QString title READ title NOTIFY titleChanged)
    Q_PROPERTY(Status status READ status NOTIFY statusChanged)
    Q_PROPERTY(QList<hyprconfig::bridge::IssueValue> problems READ problems NOTIFY problemsChanged)
    Q_PROPERTY(QList<hyprconfig::bridge::IssueValue> notices READ notices NOTIFY noticesChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(bool hasOutsideConfig READ hasOutsideConfig CONSTANT)
    Q_PROPERTY(bool outsideConfigKnown READ outsideConfigKnown NOTIFY outsideConfigKnownChanged)
    Q_PROPERTY(VersionState versionState READ versionState NOTIFY versionStateChanged)
    Q_PROPERTY(QString detectedVersion READ detectedVersion NOTIFY detectedVersionChanged)
    Q_PROPERTY(QString reportedVersion READ reportedVersion NOTIFY reportedVersionChanged)
    Q_PROPERTY(
        UnsupportedReason unsupportedReason READ unsupportedReason NOTIFY unsupportedReasonChanged)
    Q_PROPERTY(QString schemaMin READ schemaMin NOTIFY schemaMinChanged)
    Q_PROPERTY(QString schemaMax READ schemaMax NOTIFY schemaMaxChanged)
    Q_PROPERTY(bool untestedConfirmed READ untestedConfirmed NOTIFY untestedConfirmedChanged)
    Q_PROPERTY(QList<hyprconfig::bridge::OptionPageBridge *> pages READ pages NOTIFY pagesChanged)
    Q_PROPERTY(bool hasMonitorScope READ hasMonitorScope NOTIFY pagesChanged)
    Q_PROPERTY(QString scopeMonitor READ scopeMonitor NOTIFY scopeMonitorChanged)
    Q_PROPERTY(
        QList<hyprconfig::bridge::MonitorBridge *> monitors READ monitors NOTIFY monitorsChanged)
    Q_PROPERTY(bool hasUnsavedChanges READ hasUnsavedChanges NOTIFY hasUnsavedChangesChanged)
    Q_PROPERTY(QList<hyprconfig::bridge::OptionBridge *> modifiedOptions READ modifiedOptions NOTIFY
                   modifiedOptionsChanged)
    Q_PROPERTY(bool changedOnDisk READ changedOnDisk NOTIFY changedOnDiskChanged)
    Q_PROPERTY(QList<hyprconfig::bridge::GeneratedFileValue> generatedFiles READ generatedFiles
                   NOTIFY generatedFilesChanged)
    Q_PROPERTY(QList<hyprconfig::bridge::ConflictBridge *> conflicts READ conflicts NOTIFY
                   conflictsChanged)
    Q_PROPERTY(bool restartNeeded READ restartNeeded NOTIFY restartNeededChanged)
    Q_PROPERTY(QList<hyprconfig::bridge::OptionBridge *> restartOptions READ restartOptions NOTIFY
                   restartOptionsChanged)
    Q_PROPERTY(QStringList readOnlyFiles READ readOnlyFiles NOTIFY readOnlyFilesChanged)
    Q_PROPERTY(QList<hyprconfig::bridge::BackupBridge *> backups READ backups NOTIFY backupsChanged)
    Q_PROPERTY(QList<hyprconfig::bridge::MigrationBridge *> migrations READ migrations NOTIFY
                   migrationsChanged)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY canUndoChanged)
    Q_PROPERTY(QList<hyprconfig::bridge::InputDeviceValue> inputDevices READ inputDevices NOTIFY
                   inputDevicesChanged)
    Q_PROPERTY(QList<hyprconfig::bridge::GlobalShortcutValue> globalShortcuts READ globalShortcuts
                   NOTIFY globalShortcutsChanged)
    Q_PROPERTY(bool trying READ trying NOTIFY tryingChanged)
    Q_PROPERTY(int trySecondsLeft READ trySecondsLeft NOTIFY trySecondsLeftChanged)

  public:
    // `id` and `title` are the target's own names in its module. The untested versions that the
    // user confirms go to `confirmed`, which must outlive this object. Without it, a version is
    // confirmed only until the app quits.
    TargetBridge(QString id, QString title, core::version::ConfirmedVersions *confirmed = nullptr,
                 QObject *parent = nullptr);
    // A target that is Ready at once, as tests need it. The arguments are those of the steps below.
    TargetBridge(core::schema::SchemaFile schema, core::schema::Version version,
                 core::schema::Translation translation = {},
                 std::vector<core::schema::SavedValue> saved = {}, QObject *parent = nullptr);
    ~TargetBridge() override;
    TargetBridge(const TargetBridge &) = delete;
    TargetBridge &operator=(const TargetBridge &) = delete;
    TargetBridge(TargetBridge &&) = delete;
    TargetBridge &operator=(TargetBridge &&) = delete;

    // Whether its module has ModuleInfo::hasOutsideConfig. Before QML sees the target, and before
    // the steps below.
    void setHasOutsideConfig(bool has);

    // What the core finds out about the target. Each step tells QML what changed.

    // First, once: the installed version, and the schema files of the target or why they can't be
    // used. The target is then Loading with the file that describes the version, or Unsupported or
    // Failed without one. Every text is in the language of `translation`, or in English where it
    // has none.
    void
    setDetected(const core::version::Result &detected,
                std::variant<std::vector<core::schema::SchemaFile>, core::schema::LoadError> files,
                core::schema::Translation translation = {});
    // Or, in place of this and all that follows: the target's module breaks a rule
    // (core::checkModules()), a mistake in the app. The target is Failed, and nothing of it is read
    // or written.
    void setModuleInvalid();
    // Then, once, while it is Loading: reads the user's files. From here on it reads them again
    // when another program changes them, writes them, and nothing else calls the two steps below.
    // `module` is that of this target and outlives this object. For `state` and `clock`, see
    // core::TargetStore.
    void openFiles(core::Module &module, const std::filesystem::path &state,
                   core::BackupStore::Clock clock = {});
    // Or, without the files themselves, each time that they are read: what they set. The target is
    // Ready. Changes that are not saved stay, on top of the new values
    // (OptionValues::updateSaved()).
    void setSaved(std::vector<core::schema::SavedValue> saved);
    // Or why they can't be read. The target is Failed, and its options keep their values.
    void setUnreadable(const std::vector<UnreadableFile> &files);
    // At any time: the monitors that Hyprland has now.
    void setConnectedMonitors(core::ConnectedMonitors monitors);

    // The user may have changed their own files: asks again what is set outside HyprConfig (§6.8).
    // While an operation runs there is no need, because it asks at its end.
    void askOutsideAgain();

    [[nodiscard]] QString id() const { return m_id; }
    [[nodiscard]] QString title() const { return m_state.title; }
    [[nodiscard]] Status status() const { return m_state.status; }
    [[nodiscard]] QList<IssueValue> problems() const { return m_state.problems; }
    [[nodiscard]] QList<IssueValue> notices() const { return m_state.notices; }
    [[nodiscard]] bool busy() const { return m_state.busy; }
    [[nodiscard]] bool hasOutsideConfig() const { return m_hasOutsideConfig; }
    [[nodiscard]] bool outsideConfigKnown() const { return m_state.outsideConfigKnown; }
    [[nodiscard]] VersionState versionState() const { return m_state.versionState; }
    [[nodiscard]] QString detectedVersion() const { return m_state.detectedVersion; }
    [[nodiscard]] QString reportedVersion() const { return m_state.reportedVersion; }
    [[nodiscard]] UnsupportedReason unsupportedReason() const { return m_state.unsupportedReason; }
    [[nodiscard]] QString schemaMin() const { return m_state.schemaMin; }
    [[nodiscard]] QString schemaMax() const { return m_state.schemaMax; }
    [[nodiscard]] bool untestedConfirmed() const { return m_state.untestedConfirmed; }
    [[nodiscard]] QList<OptionPageBridge *> pages() const;
    [[nodiscard]] bool hasMonitorScope() const;
    [[nodiscard]] QString scopeMonitor() const { return m_scopeMonitor; }
    // The connected ones as Hyprland orders them, then the others by name.
    [[nodiscard]] QList<MonitorBridge *> monitors() const { return m_monitors; }
    [[nodiscard]] bool hasUnsavedChanges() const { return !m_modifiedOptions.isEmpty(); }
    [[nodiscard]] QList<OptionBridge *> modifiedOptions() const { return m_modifiedOptions; }
    [[nodiscard]] bool changedOnDisk() const { return m_state.changedOnDisk; }
    [[nodiscard]] QList<GeneratedFileValue> generatedFiles() const
    {
        return m_state.generatedFiles;
    }
    [[nodiscard]] QList<ConflictBridge *> conflicts() const { return m_conflicts; }
    [[nodiscard]] bool restartNeeded() const { return !m_state.restartOptions.isEmpty(); }
    [[nodiscard]] QList<OptionBridge *> restartOptions() const { return m_state.restartOptions; }
    // Names for display. A folder stands for the files that monitors do not have yet.
    [[nodiscard]] QStringList readOnlyFiles() const { return m_state.readOnlyFiles; }
    [[nodiscard]] QList<BackupBridge *> backups() const { return m_state.backups; }
    [[nodiscard]] QList<MigrationBridge *> migrations() const { return m_state.migrations; }
    [[nodiscard]] bool canUndo() const;
    [[nodiscard]] QList<InputDeviceValue> inputDevices() const { return m_state.inputDevices; }
    [[nodiscard]] QList<GlobalShortcutValue> globalShortcuts() const
    {
        return m_state.globalShortcuts;
    }
    [[nodiscard]] bool trying() const { return m_state.trying; }
    [[nodiscard]] int trySecondsLeft() const { return m_state.trySecondsLeft; }

    // The option called `id`, or null.
    Q_INVOKABLE [[nodiscard]] hyprconfig::bridge::OptionBridge *option(const QString &id) const;
    // The options that match `text`, without the hidden ones.
    Q_INVOKABLE [[nodiscard]] QList<hyprconfig::bridge::OptionBridge *>
    findOptions(const QString &text) const;
    Q_INVOKABLE hyprconfig::bridge::EditResultValue setScopeMonitor(const QString &name);
    Q_INVOKABLE hyprconfig::bridge::EditResultValue discardChanges();
    Q_INVOKABLE hyprconfig::bridge::EditResultValue confirmUntestedVersion();

    // The operations (§8). Each one runs later, from the event loop, and ends with one
    // operationFinished(). The target is busy meanwhile. All but restoring a backup need a target
    // that is Ready, and all need openFiles(): TargetNotReady without it.
    Q_INVOKABLE hyprconfig::bridge::EditResultValue save();
    Q_INVOKABLE hyprconfig::bridge::EditResultValue undoLastSave();
    Q_INVOKABLE hyprconfig::bridge::EditResultValue restoreBackup(const QString &id);
    // `choices` has an object for each migration to run, with its `id` and a Migration.Choice.
    Q_INVOKABLE hyprconfig::bridge::EditResultValue applyMigrations(const QVariantList &choices);
    // These two are no operations: they are done at once.
    Q_INVOKABLE hyprconfig::bridge::EditResultValue acceptChangedOwnFile();
    // The user saw each of these commands whole, and wants them saved (§8.5). Each entry has to be
    // one that commandsToConfirm() has now, or none of them counts.
    Q_INVOKABLE hyprconfig::bridge::EditResultValue confirmCommands(const QVariantList &commands);
    // The commands that keep a save or a migration from starting, each of them once.
    Q_INVOKABLE [[nodiscard]] QList<hyprconfig::bridge::ChosenCommandValue>
    commandsToConfirm() const;

    // The ready-made commands of the module whose programs are installed (§5.6).
    Q_INVOKABLE [[nodiscard]] QList<hyprconfig::bridge::CommandChoiceValue> readyCommands() const;
    // Where to look for those programs. The Core that has this target calls it.
    void setProgramFolders(std::vector<std::filesystem::path> folders);

    // Trying the unsaved changes of the options with Option.tryFirst before they are saved (§8.4),
    // in targettrial.cpp. The target is busy until tryEnded().
    Q_INVOKABLE hyprconfig::bridge::EditResultValue tryChanges();
    Q_INVOKABLE hyprconfig::bridge::EditResultValue keepTried();
    Q_INVOKABLE hyprconfig::bridge::EditResultValue stopTrying();
    // How long the user has to keep them, once the target uses them. Set another one before
    // tryChanges(). For tests.
    static constexpr std::chrono::milliseconds kTryTime{15000};
    void setTryTime(std::chrono::milliseconds time) { m_tryTime = time; }

    // For the objects below the target, which are there once a schema is loaded. An index is one of
    // Catalog::options.
    [[nodiscard]] core::schema::Version version() const { return m_loaded->version; }
    [[nodiscard]] OptionBridge *optionAt(std::size_t index) const
    {
        return m_loaded->options[index].get();
    }
    [[nodiscard]] const core::schema::Binding &bindingAt(std::size_t index) const
    {
        return m_loaded->schema.bindings[index];
    }
    [[nodiscard]] core::schema::OptionValues &values() { return m_loaded->values; }
    // Asked before any edit: why the target takes none now, or nothing when it does.
    [[nodiscard]] std::optional<core::IssueCode> refuseEdit();
    // Tells QML what follows from a new value of the option.
    void valueChanged(std::size_t index);

  signals:
    void titleChanged();
    void statusChanged();
    void problemsChanged();
    void noticesChanged();
    void busyChanged();
    void outsideConfigKnownChanged();
    void versionStateChanged();
    void detectedVersionChanged();
    void reportedVersionChanged();
    void unsupportedReasonChanged();
    void schemaMinChanged();
    void schemaMaxChanged();
    void untestedConfirmedChanged();
    void pagesChanged();
    void scopeMonitorChanged();
    void monitorsChanged();
    void hasUnsavedChangesChanged();
    void modifiedOptionsChanged();
    void changedOnDiskChanged();
    void generatedFilesChanged();
    void conflictsChanged();
    void restartNeededChanged();
    void restartOptionsChanged();
    void readOnlyFilesChanged();
    void backupsChanged();
    void migrationsChanged();
    void canUndoChanged();
    void inputDevicesChanged();
    void globalShortcutsChanged();
    void tryingChanged();
    void trySecondsLeftChanged();
    // The changes that were tried are no longer on trial: the user keeps them, and a save of them
    // has started, or the target is back to what its files say. After the signals of what that
    // changed.
    void tryEnded(bool kept, const QList<hyprconfig::bridge::IssueValue> &issues);
    // After the signals of everything that the operation changed, `busy` included.
    void operationFinished(const hyprconfig::bridge::OperationResultValue &result);
    // Another program changed these files, and the target shows what they hold now. After the
    // signals of what that changed. Not for those that a save found (Operation.ChangedOnDisk).
    void reloadedFromDisk(const QStringList &files);

  private:
    // What the properties of §5.1 and §5.2 say, and those that only an operation changes.
    struct State
    {
        Status status = Detecting;
        QString title;
        QList<IssueValue> problems;
        VersionState versionState = VersionUnknown;
        QString detectedVersion;
        QString reportedVersion;
        UnsupportedReason unsupportedReason = None;
        QString schemaMin;
        QString schemaMax;
        bool untestedConfirmed = false;
        bool busy = false;
        bool outsideConfigKnown = true;
        bool changedOnDisk = false;
        bool trying = false;
        int trySecondsLeft = 0;
        QList<InputDeviceValue> inputDevices;
        QList<GlobalShortcutValue> globalShortcuts;
        QList<GeneratedFileValue> generatedFiles;
        QList<IssueValue> notices;
        QList<OptionBridge *> restartOptions; // in the order in which they were saved
        QStringList readOnlyFiles;
        QList<BackupBridge *> backups;       // children of this object, newest first
        QList<MigrationBridge *> migrations; // children of this object, in the order they run in
    };

    // The schema that was chosen, and all that is made from it.
    struct Loaded
    {
        // `chosen` is the index of the one for `installed`.
        Loaded(std::vector<core::schema::SchemaFile> files, std::size_t chosen,
               core::schema::Version installed, core::schema::Translation texts);

        // First, so the objects that read from them are gone before they are.
        const std::vector<core::schema::SchemaFile> schemas; // all of the target, for migrations
        const core::schema::SchemaFile &schema;              // the chosen one
        core::schema::Translation translation;
        core::schema::OptionSearch search;
        core::schema::Version version; // the installed one
        core::schema::OptionValues values;
        std::vector<std::unique_ptr<OptionBridge>> options; // as in Catalog::options
        // For each option, the ones whose `x-when` refers to it.
        std::vector<std::vector<OptionBridge *>> dependents;
        std::vector<std::unique_ptr<OptionPageBridge>> pages;
    };

    void load(std::vector<core::schema::SchemaFile> schemas, std::size_t chosen,
              core::schema::Version version, core::schema::Translation translation);
    // Takes the new state, updates every option, and then tells QML what changed. `tellLast` emits
    // what comes after that.
    void become(State next, const std::function<void()> &tellLast = {});
    void tellChanges(const State &before, const State &now);
    // Updates these options, and then tells QML what changed, theirs and the target's. `tellMore`
    // emits what else is new.
    void refresh(const std::vector<OptionBridge *> &options,
                 const std::function<void()> &tellMore = {});
    // Updates the list of conflicts. What it returns tells QML about it.
    [[nodiscard]] std::function<void()> updateConflicts();
    // The same for the list of monitors.
    [[nodiscard]] std::function<void()> updateMonitors();
    // Those that have values of their own, in the files or in the unsaved changes.
    [[nodiscard]] std::set<std::string> monitorsWithValues() const;
    // Runs `emitSignals`, for those of one change. A handler that makes another change has it at
    // once, but its signals wait: so each change is told in full, in order, and none for nothing.
    // Handlers can only make so many changes (refuseChange()), so this ends.
    void tell(std::function<void()> emitSignals);
    // As refuseEdit(), for a change that a target takes in any state.
    [[nodiscard]] std::optional<core::IssueCode> refuseChange();
    // As refuseChange(), for one that cannot happen during an operation either.
    [[nodiscard]] std::optional<core::IssueCode> refuseWhileBusy();
    // The catalog of the options that QML can see: none until the target is Ready for the first
    // time.
    [[nodiscard]] const core::schema::Catalog *shown() const;
    [[nodiscard]] std::vector<OptionBridge *> allOptions() const;

    // The steps of an operation, in targetoperations.cpp. start() makes the target busy, run()
    // writes, finishApplied() has the answer of the module, and finish() ends it.
    void start(Operations::Kind kind, std::function<core::StoreResult()> write);
    void run(const std::function<core::StoreResult()> &write);
    void finishApplied(const core::ApplyResult &answer);
    void finish(State next);
    // Asks the module for the values that are set outside HyprConfig, when it has any and the
    // target is Ready. The options show them once finishOutside() has the answer.
    void askOutside();
    void finishOutside(const core::OutsideAnswer &answer);
    // The notices for the errors that the target reported for HyprConfig's file.
    [[nodiscard]] QList<IssueValue>
    noticesFor(const std::vector<core::OutsideAnswer::Refused> &refused) const;
    // The steps of a trial, in targettrial.cpp. The module answers runTrial() with startCounting(),
    // and TrialCall::end() with finishTrial().
    void runTrial();
    void startCounting(bool ok);
    void countDown();
    void finishTrial(bool ok);
    void endTrial(const QList<IssueValue> &issues);
    // Whether an option with `x-tryFirst` has a change that the user did not keep from a trial.
    [[nodiscard]] bool hasUntried() const;
    // After a change of the user: takes a kept one that is gone back from the target.
    void takeBackDropped();
    // Reads the files that another program changed, but for those with unsaved changes. Later, when
    // an operation is running.
    void readChangedFiles();
    // After a change of the user, when some files wait with unsaved changes in them.
    void lookAgain();
    // The option has a saved value that the target only uses after a restart.
    void addRestart(State &next, std::size_t option);
    // Puts in `next` and in the options what the store has: values or a problem, and the files that
    // HyprConfig writes.
    void showValues(State &next);
    void showBackups(State &next);
    void showMigrations(State &next);
    [[nodiscard]] std::vector<core::ValueChange> unsavedChanges() const;
    [[nodiscard]] QList<IssueValue> issuesOf(const core::StoreResult &result) const;

    QString m_id;
    core::version::ConfirmedVersions *m_confirmed;
    State m_state;
    std::unique_ptr<Loaded> m_loaded;     // null until setDetected() finds a schema
    std::unique_ptr<TargetFiles> m_files; // null until openFiles(). It reads from m_loaded
    std::vector<std::filesystem::path> m_programFolders;
    bool m_wasReady = false;
    bool m_hasOutsideConfig = false;
    QString m_scopeMonitor;
    QList<OptionBridge *> m_modifiedOptions;
    QList<ConflictBridge *> m_conflicts; // children of this object
    QList<MonitorBridge *> m_monitors;   // children of this object
    core::ConnectedMonitors m_connected;
    std::vector<std::string> m_unsupportedMonitors; // TargetValues::unsupportedMonitors
    bool m_couldUndo = false;                       // when canUndo was last told
    std::deque<std::function<void()>> m_untold;     // the first one is being told
    std::size_t m_changesInARow = 0;                // since m_untold was empty, with refused ones
    std::chrono::milliseconds m_tryTime = kTryTime;
};

} // namespace hyprconfig::bridge
