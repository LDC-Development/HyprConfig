// The part of TargetBridge that reads and writes the files of the target: saving, applying, undo
// and migrations (docs/contracts/ui-bridge.md §8, §9.3, §10.3 and §11), and what other programs
// change (§10.1 and §10.2).

#include "core/bridge/migrationbridge.h"
#include "core/bridge/optionbridge.h"
#include "core/bridge/qmlvalue.h"
#include "core/bridge/targetbridge.h"
#include "core/bridge/targetfiles.h"
#include "core/filewatch.h"
#include "core/installedprograms.h"
#include "core/outsidevalues.h"
#include "core/targetedit.h"
#include "core/targetstore.h"

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <functional>
#include <optional>
#include <QCoreApplication>
#include <QStringList>
#include <QVariant>
#include <QVariantList>
#include <QVariantMap>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace hyprconfig::bridge {

namespace {

// Whether the files are not what the app last read, as far as the result says.
bool mustReadAgain(const core::StoreResult &result)
{
    const auto unreadable = [](const core::Issue &issue) {
        return issue.code == core::IssueCode::ReadFailed ||
               issue.code == core::IssueCode::ParseFailed ||
               issue.code == core::IssueCode::FileTooLarge;
    };
    return result.outcome == core::StoreOutcome::ChangedOnDisk || result.rollbackFailed ||
           std::ranges::any_of(result.issues, unreadable);
}

// Whether the notice comes from the answer about what is set outside. The next answer decides
// again.
bool isFromAnswer(const IssueValue &notice)
{
    return notice.code == IssueCodes::OwnFileNotLoaded || notice.code == IssueCodes::SetElsewhere ||
           notice.code == IssueCodes::RefusedByTarget;
}

} // namespace

void TargetBridge::openFiles(core::Module &module, const std::filesystem::path &state,
                             core::BackupStore::Clock clock)
{
    Q_ASSERT(m_state.status == Loading && m_files == nullptr);
    Q_ASSERT(module.info().hasOutsideConfig == m_hasOutsideConfig);
    m_files = std::make_unique<TargetFiles>(module, m_loaded->schema, m_loaded->version, state,
                                            std::move(clock));
    connect(&m_files->call, &core::ModuleCall::finished, this, &TargetBridge::finishApplied);
    connect(&m_files->outside, &core::OutsideCall::finished, this, &TargetBridge::finishOutside);
    connect(&m_files->trial, &core::TrialCall::started, this, &TargetBridge::startCounting);
    connect(&m_files->trial, &core::TrialCall::ended, this, &TargetBridge::finishTrial);
    connect(&m_files->countdown, &QTimer::timeout, this, &TargetBridge::countDown);
    connect(&m_files->watch, &core::FileWatch::changed, this, &TargetBridge::readChangedFiles);
    m_files->watch.watch(m_files->store.placesToWatch());
    m_files->store.load();
    m_loaded->values.setReadOnly([this](std::size_t option, std::string_view monitor) {
        return m_files->store.isReadOnly(option, monitor);
    });
    State next = m_state;
    showValues(next);
    showBackups(next);
    become(std::move(next));
    askOutside();
}

void TargetBridge::askOutside()
{
    if (!m_hasOutsideConfig || m_state.status != Ready) {
        return;
    }
    if (m_files->notReloaded) {
        finishOutside({});
        return;
    }
    core::OutsideOptions options =
        core::outsideOptions(m_loaded->schema, m_loaded->values, m_loaded->version);
    m_files->asked = std::move(options.asked);
    m_files->outside.ask(std::move(options.question));
}

void TargetBridge::askOutsideAgain()
{
    if (m_files != nullptr && !m_state.busy) {
        askOutside();
    }
}

void TargetBridge::finishOutside(const core::OutsideAnswer &answer)
{
    core::OutsideReading reading = core::readOutside(m_files->module, m_loaded->schema,
                                                     m_loaded->values, m_files->asked, answer);
    m_loaded->values.setOutside(std::move(reading.values));
    State next = m_state;
    next.outsideConfigKnown = answer.known;
    next.inputDevices.clear();
    for (const core::InputDevice &device : reading.inputDevices) {
        next.inputDevices.append(InputDeviceValue::from(device));
    }
    next.globalShortcuts.clear();
    for (const core::GlobalShortcut &shortcut : reading.globalShortcuts) {
        next.globalShortcuts.append(GlobalShortcutValue::from(shortcut));
    }
    next.notices.removeIf(isFromAnswer);
    if (reading.ownFileNotLoaded) {
        next.notices.append(IssueValue::aboutNotLoaded(answer.userConfig));
    }
    next.notices.append(noticesFor(answer.refused));
    become(std::move(next));
}

QList<IssueValue>
TargetBridge::noticesFor(const std::vector<core::OutsideAnswer::Refused> &refused) const
{
    using Why = core::OutsideAnswer::Refused::Why;
    std::vector<std::size_t> lines(refused.size());
    std::ranges::transform(refused, lines.begin(), &core::OutsideAnswer::Refused::line);
    const auto places = m_files->store.itemsAt(lines);
    QList<IssueValue> notices;
    for (std::size_t i = 0; i < refused.size(); ++i) {
        const Why why = refused[i].why;
        const auto &place = places[i];
        IssueValue notice = IssueValue::about(core::IssueCode::RefusedByTarget);
        if (place.has_value()) {
            notice = optionAt(place->option)
                         ->aboutItem(why == Why::SetElsewhere ? core::IssueCode::SetElsewhere
                                                              : core::IssueCode::RefusedByTarget,
                                     place->item);
        }
        if (!notices.contains(notice)) {
            notices.append(std::move(notice));
        }
    }
    return notices;
}

void TargetBridge::readChangedFiles()
{
    if (m_state.busy) {
        return; // finish() looks again
    }
    const bool wasReady = m_state.status == Ready;
    m_files->watch.watch(m_files->store.placesToWatch());
    const core::OutsideChanges found = m_files->store.readChanged(unsavedChanges());
    State next = m_state;
    showValues(next);
    next.changedOnDisk = !found.waiting.empty();
    QStringList names;
    names.reserve(static_cast<qsizetype>(found.read.size()));
    for (const std::filesystem::path &file : found.read) {
        names.append(displayName(file));
    }
    become(std::move(next), [this, names] {
        if (!names.isEmpty()) {
            emit reloadedFromDisk(names);
        }
    });
    if (!wasReady) {
        askOutside();
    }
}

void TargetBridge::lookAgain()
{
    // The file may have no unsaved changes any more, and then it is read.
    if (m_state.changedOnDisk) {
        m_files->watch.checkSoon();
    }
}

EditResultValue TargetBridge::save()
{
    if (m_files == nullptr || m_state.status != Ready) {
        return EditResultValue::refused(core::IssueCode::TargetNotReady);
    }
    if (const auto code = refuseWhileBusy()) {
        return EditResultValue::refused(*code);
    }
    if (!hasUnsavedChanges()) {
        return EditResultValue::refused(core::IssueCode::NothingToSave);
    }
    if (!m_loaded->values.conflicts().empty()) {
        return EditResultValue::refused(core::IssueCode::UnresolvedConflicts);
    }
    if (hasUntried()) {
        return EditResultValue::refused(core::IssueCode::NotTried);
    }
    if (m_state.versionState == VersionUntested && !m_state.untestedConfirmed) {
        return EditResultValue::refused(core::IssueCode::UntestedVersion);
    }
    if (!commandsToConfirm().isEmpty()) {
        return EditResultValue::refused(core::IssueCode::CommandNotConfirmed);
    }
    start(Operations::Save, [this] { return m_files->store.save(unsavedChanges()); });
    return {};
}

void TargetBridge::setProgramFolders(std::vector<std::filesystem::path> folders)
{
    m_programFolders = std::move(folders);
}

QList<CommandChoiceValue> TargetBridge::readyCommands() const
{
    QList<CommandChoiceValue> commands;
    if (m_files == nullptr) {
        return commands;
    }
    for (const core::ReadyCommand &one : m_files->module.readyCommands()) {
        if (std::ranges::all_of(one.programs, [this](const char *program) {
                return program == nullptr || core::isInstalled(program, m_programFolders);
            })) {
            commands.append({
                .name = QCoreApplication::translate("ReadyCommand", one.name),
                .command = QString::fromUtf8(one.command),
            });
        }
    }
    return commands;
}

QList<ChosenCommandValue> TargetBridge::commandsToConfirm() const
{
    QList<ChosenCommandValue> commands;
    if (m_files == nullptr || m_state.status != Ready) {
        return commands;
    }
    for (const core::ChosenCommand &one : m_files->store.commandsToConfirm(unsavedChanges())) {
        commands.append({
            .command = toQString(one.command),
            .option = optionAt(one.option),
            .item = static_cast<int>(one.item),
            .onLockScreen = one.onLockScreen,
        });
    }
    return commands;
}

EditResultValue TargetBridge::confirmCommands(const QVariantList &commands)
{
    if (m_files == nullptr || m_state.status != Ready) {
        return EditResultValue::refused(core::IssueCode::TargetNotReady);
    }
    if (const auto code = refuseWhileBusy()) {
        return EditResultValue::refused(*code);
    }
    const std::vector<core::ChosenCommand> waiting =
        m_files->store.commandsToConfirm(unsavedChanges());
    std::vector<core::ChosenCommand> confirmed;
    for (const QVariant &entry : commands) {
        const auto shown = entry.value<ChosenCommandValue>();
        const auto found =
            std::ranges::find_if(waiting, [this, &shown](const core::ChosenCommand &one) {
                return optionAt(one.option) == shown.option &&
                       std::cmp_equal(one.item, shown.item) &&
                       toQString(one.command) == shown.command &&
                       one.onLockScreen == shown.onLockScreen;
            });
        if (found == waiting.end()) {
            return EditResultValue::refused(core::IssueCode::CommandNotConfirmed);
        }
        confirmed.push_back(*found);
    }
    for (core::ChosenCommand &one : confirmed) {
        m_files->store.confirm(std::move(one));
    }
    return {};
}

EditResultValue TargetBridge::acceptChangedOwnFile()
{
    if (m_files == nullptr || m_state.status != Ready) {
        return EditResultValue::refused(core::IssueCode::TargetNotReady);
    }
    if (const auto code = refuseWhileBusy()) {
        return EditResultValue::refused(*code);
    }
    m_files->store.acceptChangedOwnFile();
    return {};
}

EditResultValue TargetBridge::undoLastSave()
{
    return restoreBackup(m_state.backups.isEmpty() ? QString()
                                                   : m_state.backups.constFirst()->id());
}

EditResultValue TargetBridge::restoreBackup(const QString &id)
{
    if (m_files == nullptr) {
        return EditResultValue::refused(core::IssueCode::TargetNotReady);
    }
    if (const auto code = refuseWhileBusy()) {
        return EditResultValue::refused(*code);
    }
    if (hasUnsavedChanges()) {
        return EditResultValue::refused(core::IssueCode::UnsavedChanges);
    }
    if (std::ranges::find(m_state.backups, id, &BackupBridge::id) == m_state.backups.end()) {
        return EditResultValue::refused(core::IssueCode::NoSuchBackup);
    }
    start(Operations::Restore,
          [this, backup = toText(id)] { return m_files->store.restore(backup); });
    return {};
}

EditResultValue TargetBridge::applyMigrations(const QVariantList &choices)
{
    if (m_files == nullptr || m_state.status != Ready) {
        return EditResultValue::refused(core::IssueCode::TargetNotReady);
    }
    if (const auto code = refuseWhileBusy()) {
        return EditResultValue::refused(*code);
    }
    if (hasUnsavedChanges()) {
        return EditResultValue::refused(core::IssueCode::UnsavedChanges);
    }
    // It writes, so as with a save.
    if (m_state.versionState == VersionUntested && !m_state.untestedConfirmed) {
        return EditResultValue::refused(core::IssueCode::UntestedVersion);
    }
    if (!commandsToConfirm().isEmpty()) {
        return EditResultValue::refused(core::IssueCode::CommandNotConfirmed);
    }
    std::vector<core::MigrationAnswer> answers;
    std::set<QString> ids;
    for (const QVariant &entry : choices) {
        const QVariantMap choice = fromQml(entry).toMap();
        const QString id = choice.value(QStringLiteral("id")).toString();
        const auto migration = std::ranges::find(m_state.migrations, id, &MigrationBridge::id);
        if (migration == m_state.migrations.end()) {
            return EditResultValue::refused(core::IssueCode::NoSuchMigration);
        }
        const auto answer = (*migration)->toChoice(choice.value(QStringLiteral("choice")));
        if (!answer.has_value() || !ids.insert(id).second) {
            return EditResultValue::refused(core::IssueCode::BadChoice);
        }
        answers.push_back({.id = toText(id), .choice = *answer});
    }
    start(Operations::Migrate, [this, answers = std::move(answers)] {
        return m_files->store.migrate(m_loaded->schemas, answers);
    });
    return {};
}

bool TargetBridge::canUndo() const
{
    return !m_state.backups.isEmpty() && !m_state.busy && !hasUnsavedChanges();
}

void TargetBridge::start(Operations::Kind kind, std::function<core::StoreResult()> write)
{
    m_files->result = {};
    m_files->result.operation = kind;
    m_files->outside.cancel(); // finish() asks again
    // From the event loop, so that nothing of it is told before the call that started it returns.
    QMetaObject::invokeMethod(
        this, [this, write = std::move(write)] { run(write); }, Qt::QueuedConnection);
    State next = m_state;
    next.busy = true;
    become(std::move(next));
}

void TargetBridge::run(const std::function<core::StoreResult()> &write)
{
    core::TargetStore &store = m_files->store;
    OperationResultValue &result = m_files->result;
    core::StoreResult done = write();
    result.outcome = static_cast<Operations::Outcome>(done.outcome);
    result.issues = issuesOf(done);
    result.backupId = toQString(done.backupId);
    m_files->changed = std::move(done.changed);

    State next = m_state;
    if (done.outcome == core::StoreOutcome::Done) {
        m_files->kept.clear();
        // All of them are in the files now, whatever form they have there, so none is left to put
        // back on top.
        m_loaded->values.discard();
        next.changedOnDisk = false;
        showValues(next);
        for (const std::size_t index : done.needRestart) {
            addRestart(next, index);
        }
    } else {
        if (mustReadAgain(done)) {
            store.load();
            next.changedOnDisk = false;
        }
        showValues(next);
        if (next.status == Failed && result.outcome != Operations::Failed) {
            result.outcome = Operations::Failed;
            result.issues = next.problems;
        }
    }
    showBackups(next);
    if (done.outcome != core::StoreOutcome::Done || done.report.files.empty()) {
        finish(std::move(next));
        return;
    }
    become(std::move(next));
    m_files->call.start(std::move(done.report));
}

void TargetBridge::finishApplied(const core::ApplyResult &answer)
{
    OperationResultValue &result = m_files->result;
    result.reload = static_cast<Operations::Reload>(answer.reload);
    m_files->notReloaded = answer.reload == core::ReloadResult::Failed;
    State next = m_state;
    // The one from finishOutside() stays until the next answer there.
    next.notices.removeIf(
        [this](const IssueValue &notice) { return !m_hasOutsideConfig || !isFromAnswer(notice); });
    if (answer.reload == core::ReloadResult::Failed) {
        next.notices.append(IssueValue::about(core::IssueCode::ReloadFailed));
        result.issues.append(next.notices.constLast());
    }
    for (const core::IssueCode notice : answer.notices) {
        next.notices.append(IssueValue::about(notice));
    }
    // What changed in a file that the target only reads after a restart.
    for (const core::ChangedOption &changed : m_files->changed) {
        if (std::ranges::find(answer.needRestart, changed.file) != answer.needRestart.end()) {
            addRestart(next, changed.option);
        }
    }
    finish(std::move(next));
}

void TargetBridge::addRestart(State &next, std::size_t option)
{
    OptionBridge *changed = optionAt(option);
    if (!next.restartOptions.contains(changed)) {
        next.restartOptions.append(changed);
        m_files->result.restartNeeded = true;
    }
}

void TargetBridge::finish(State next)
{
    next.busy = false;
    become(std::move(next), [this, result = m_files->result] { emit operationFinished(result); });
    // What changed meanwhile, and new folders to watch.
    m_files->watch.checkSoon();
    if (!m_state.busy) { // or a handler has started another operation
        askOutside();
    }
}

void TargetBridge::showValues(State &next)
{
    const core::TargetStore &store = m_files->store;
    next.generatedFiles.clear();
    for (const core::GeneratedFile &file : store.generatedFiles()) {
        next.generatedFiles.append(GeneratedFileValue::from(file));
    }
    next.problems.clear();
    if (const auto &problem = store.problem()) {
        next.status = Failed;
        next.problems.append(IssueValue::about(problem->code, displayName(problem->file)));
    } else {
        next.status = Ready;
        core::TargetValues values = store.values();
        m_loaded->values.updateSaved(std::move(values.values));
        m_unsupportedMonitors = std::move(values.unsupportedMonitors);
        next.readOnlyFiles.clear();
        for (const std::filesystem::path &file : store.readOnlyFiles()) {
            next.readOnlyFiles.append(displayName(file));
        }
    }
    showMigrations(next);
}

void TargetBridge::showBackups(State &next)
{
    const std::vector<core::BackupInfo> backups = m_files->store.backups();
    const auto isShown = [](const core::BackupInfo &backup, const BackupBridge *shown) {
        return toQString(backup.id) == shown->id();
    };
    if (std::ranges::equal(backups, next.backups, isShown)) {
        return;
    }
    next.backups.clear();
    next.backups.reserve(static_cast<qsizetype>(backups.size()));
    for (const core::BackupInfo &backup : backups) {
        // NOLINTNEXTLINE(cppcoreguidelines-owning-memory): this object is its parent.
        next.backups.append(new BackupBridge(backup, this));
    }
}

void TargetBridge::showMigrations(State &next)
{
    std::vector<core::PendingMigration> pending = m_files->store.migrations(m_loaded->schemas);
    if (std::ranges::equal(pending, next.migrations, {}, {}, &MigrationBridge::pending)) {
        return;
    }
    next.migrations.clear();
    next.migrations.reserve(static_cast<qsizetype>(pending.size()));
    for (core::PendingMigration &one : pending) {
        const core::schema::Migration &migration =
            m_loaded->schemas[one.schema].migrations[one.migration];
        OptionBridge *option = one.option.has_value() ? optionAt(*one.option) : nullptr;
        // NOLINTBEGIN(cppcoreguidelines-owning-memory): this object is its parent.
        next.migrations.append(
            new MigrationBridge(std::move(one), migration, m_loaded->translation, option, this));
        // NOLINTEND(cppcoreguidelines-owning-memory)
    }
}

std::vector<core::ValueChange> TargetBridge::unsavedChanges() const
{
    const core::schema::OptionValues &values = m_loaded->values;
    std::vector<core::ValueChange> changes;
    for (const std::size_t option : values.modifiedOptions()) {
        for (std::string &monitor : values.modifiedScopes(option)) {
            core::schema::SharedValue value = values.value(option, monitor);
            changes.push_back({
                .option = option,
                .monitor = std::move(monitor),
                .value = std::move(value),
            });
        }
    }
    return changes;
}

QList<IssueValue> TargetBridge::issuesOf(const core::StoreResult &result) const
{
    const QString file = result.file.empty() ? QString() : displayName(result.file);
    QList<IssueValue> issues;
    issues.reserve(static_cast<qsizetype>(result.issues.size()));
    for (const core::Issue &issue : result.issues) {
        if (OptionBridge *about = option(toQString(issue.optionId))) {
            issues.append(about->forQml(issue));
        } else if (result.rollbackFailed) {
            issues.append(IssueValue::aboutHalfWritten(issue.code, file));
        } else {
            issues.append(IssueValue::about(issue.code, file));
        }
    }
    return issues;
}

} // namespace hyprconfig::bridge
