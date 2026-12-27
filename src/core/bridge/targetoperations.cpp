// The part of TargetBridge that reads and writes the files of the target: saving, applying and undo
// (docs/contracts/ui-bridge.md §8, §9.3 and §10.3), and what other programs change (§10.1 and
// §10.2).

#include "core/bridge/optionbridge.h"
#include "core/bridge/qmlvalue.h"
#include "core/bridge/targetbridge.h"
#include "core/bridge/targetfiles.h"
#include "core/filewatch.h"
#include "core/outsidevalues.h"
#include "core/targetedit.h"
#include "core/targetstore.h"

#include <algorithm>
#include <filesystem>
#include <QStringList>
#include <string>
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
    QList<IssueValue> notices;
    for (const auto &[why, line] : refused) {
        const auto place = m_files->store.itemAt(line);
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
    start(Operations::Save);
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
    start(Operations::Restore, id);
    return {};
}

bool TargetBridge::canUndo() const
{
    return !m_state.backups.isEmpty() && !m_state.busy && !hasUnsavedChanges();
}

void TargetBridge::start(Operations::Kind kind, const QString &backup)
{
    m_files->result = {};
    m_files->result.operation = kind;
    m_files->outside.cancel(); // finish() asks again
    // From the event loop, so that nothing of it is told before the call that started it returns.
    QMetaObject::invokeMethod(this, [this, id = toText(backup)] { run(id); }, Qt::QueuedConnection);
    State next = m_state;
    next.busy = true;
    become(std::move(next));
}

void TargetBridge::run(const std::string &backup)
{
    core::TargetStore &store = m_files->store;
    OperationResultValue &result = m_files->result;
    core::StoreResult done =
        result.operation == Operations::Save ? store.save(unsavedChanges()) : store.restore(backup);
    result.outcome = static_cast<Operations::Outcome>(done.outcome);
    result.issues = issuesOf(done);
    result.backupId = toQString(done.backupId);

    State next = m_state;
    if (done.outcome == core::StoreOutcome::Done) {
        m_files->kept.clear();
        // All of them are in the files now, whatever form they have there, so none is left to put
        // back on top.
        m_loaded->values.discard();
        next.changedOnDisk = false;
        showValues(next);
        for (const std::size_t index : done.needRestart) {
            if (!next.restartOptions.contains(optionAt(index))) {
                next.restartOptions.append(optionAt(index));
                result.restartNeeded = true;
            }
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
    finish(std::move(next));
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
    next.problems.clear();
    if (const auto &problem = store.problem()) {
        next.status = Failed;
        next.problems.append(IssueValue::about(problem->code, displayName(problem->file)));
    } else {
        next.status = Ready;
        m_loaded->values.updateSaved(store.values().values);
    }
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
