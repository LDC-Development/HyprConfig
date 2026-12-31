#include "core/bridge/targetbridge.h"

#include "core/bridge/conflictbridge.h"
#include "core/bridge/migrationbridge.h"
#include "core/bridge/monitorbridge.h"
#include "core/bridge/optionbridge.h"
#include "core/bridge/pagebridge.h"
#include "core/bridge/qmlvalue.h"
#include "core/bridge/targetfiles.h"
#include "core/issue.h"
#include "core/optionrules.h"
#include "core/outsidevalues.h"
#include "core/scalarcheck.h"
#include "core/schemachoice.h"

#include <algorithm>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace hyprconfig::bridge {

namespace schema = core::schema;
namespace version = core::version;

namespace {

// A problem of the whole target.
IssueValue problem(core::IssueCode code, const QString &message)
{
    IssueValue issue =
        IssueValue::from(core::Issue{.code = code, .path = {}, .optionId = {}}, nullptr);
    issue.message = message;
    return issue;
}

IssueValue whyUnsupported(version::UnsupportedReason reason, const QString &title,
                          const QString &version)
{
    switch (reason) {
    case version::UnsupportedReason::NotInstalled:
        return problem(core::IssueCode::NotInstalled,
                       TargetBridge::tr("%1 is not installed.").arg(title));
    case version::UnsupportedReason::NotDetected:
        return problem(
            core::IssueCode::NotDetected,
            TargetBridge::tr("HyprConfig could not find out the version of %1.").arg(title));
    case version::UnsupportedReason::TooOld:
        return problem(core::IssueCode::TooOld,
                       TargetBridge::tr("%1 %2 is older than the versions that HyprConfig knows.")
                           .arg(title, version));
    case version::UnsupportedReason::OldConfigFormat:
        return problem(
            core::IssueCode::OldConfigFormat,
            TargetBridge::tr("%1 is using the old format of its configuration, hyprland.conf, and "
                             "HyprConfig only works with the new one. Move your configuration to "
                             "hyprland.lua and log in again. Move all of it: once there is a "
                             "hyprland.lua, %1 ignores hyprland.conf.")
                .arg(title));
    default:
        return problem(core::IssueCode::NoSchema,
                       TargetBridge::tr("HyprConfig has no options for %1.").arg(title));
    }
}

} // namespace

TargetBridge::Loaded::Loaded(std::vector<schema::SchemaFile> files, std::size_t chosen,
                             schema::Version installed, schema::Translation texts)
    : schemas(std::move(files)), schema(schemas[chosen]), translation(std::move(texts)),
      search(schema.catalog, translation), version(installed),
      values(schema.catalog, installed, {}), dependents(schema.catalog.options.size())
{
}

TargetBridge::TargetBridge(QString id, QString title, version::ConfirmedVersions *confirmed,
                           QObject *parent)
    : QObject(parent), m_id(std::move(id)), m_confirmed(confirmed)
{
    m_state.title = std::move(title);
}

TargetBridge::TargetBridge(schema::SchemaFile schema, schema::Version version,
                           schema::Translation translation, std::vector<schema::SavedValue> saved,
                           QObject *parent)
    : TargetBridge(toQString(schema.catalog.target), toQString(schema.catalog.title), nullptr,
                   parent)
{
    std::vector<schema::SchemaFile> files;
    files.push_back(std::move(schema));
    setDetected(
        {
            .failure = version::Failure::None,
            .version = version,
            .reported = toQString(version).toStdString(),
            .distributor = {},
        },
        std::move(files), std::move(translation));
    setSaved(std::move(saved));
}

TargetBridge::~TargetBridge() = default;

void TargetBridge::setHasOutsideConfig(bool has)
{
    Q_ASSERT(m_state.status == Detecting);
    m_hasOutsideConfig = has;
    m_state.outsideConfigKnown = !has;
}

void TargetBridge::setDetected(
    const version::Result &detected,
    std::variant<std::vector<schema::SchemaFile>, schema::LoadError> files,
    schema::Translation translation)
{
    Q_ASSERT(m_state.status == Detecting);
    State next = m_state;
    next.detectedVersion = detected.version ? toQString(*detected.version) : QString();
    next.reportedVersion = toQString(detected.reported);

    auto *schemas = std::get_if<std::vector<schema::SchemaFile>>(&files);
    std::vector<schema::VersionRange> ranges;
    if (schemas != nullptr) {
        ranges.reserve(schemas->size());
        for (const schema::SchemaFile &file : *schemas) {
            ranges.push_back(file.catalog.versions);
        }
    }
    const version::SchemaChoice choice = version::chooseSchema(detected, ranges);
    if (schemas != nullptr && choice.index && detected.version) {
        const schema::VersionRange range = ranges[*choice.index];
        load(std::move(*schemas), *choice.index, *detected.version, std::move(translation));
        next.status = Loading;
        next.title = toQString(m_loaded->translation.text(schema::kTargetPlace, "title",
                                                          m_loaded->schema.catalog.title));
        next.schemaMin = toQString(range.min());
        next.schemaMax = range.max() ? toQString(*range.max()) : QString();
        next.versionState =
            choice.state == version::VersionState::Exact ? VersionExact : VersionUntested;
        next.untestedConfirmed = next.versionState == VersionUntested && m_confirmed != nullptr &&
                                 m_confirmed->contains(toText(m_id), m_loaded->version);
    } else if (schemas == nullptr && choice.reason == version::UnsupportedReason::NoSchema) {
        // There are schema files, so what they say about the version stays unknown.
        const QString file = m_id + u'/' + toQString(std::get<schema::LoadError>(files).file);
        const QString message = tr("HyprConfig's own file %1 is not valid.").arg(file);
        next.status = Failed;
        next.problems = {problem(core::IssueCode::SchemaInvalid, message)};
    } else {
        next.status = Unsupported;
        next.versionState = VersionUnsupported;
        next.unsupportedReason = static_cast<UnsupportedReason>(choice.reason);
        next.problems = {whyUnsupported(choice.reason, next.title, next.detectedVersion)};
    }
    become(std::move(next));
}

void TargetBridge::setModuleInvalid()
{
    Q_ASSERT(m_state.status == Detecting);
    State next = m_state;
    next.status = Failed;
    // The code for a mistake in HyprConfig itself: the UI says that it is one.
    const QString message = tr("HyprConfig can't work with the files of %1.").arg(next.title);
    next.problems = {problem(core::IssueCode::SchemaInvalid, message)};
    become(std::move(next));
}

void TargetBridge::setSaved(std::vector<schema::SavedValue> saved)
{
    Q_ASSERT(m_loaded != nullptr);
    m_loaded->values.updateSaved(std::move(saved));
    State next = m_state;
    next.status = Ready;
    next.problems.clear();
    become(std::move(next));
}

void TargetBridge::setUnreadable(const std::vector<UnreadableFile> &files)
{
    Q_ASSERT(m_loaded != nullptr);
    State next = m_state;
    next.status = Failed;
    next.problems.clear();
    for (const auto &[why, name] : files) {
        next.problems.append(IssueValue::about(why, name));
    }
    become(std::move(next));
}

void TargetBridge::setConnectedMonitors(core::ConnectedMonitors monitors)
{
    m_connected = std::move(monitors);
    refresh({});
}

void TargetBridge::load(std::vector<schema::SchemaFile> schemas, std::size_t chosen,
                        schema::Version version, schema::Translation translation)
{
    m_loaded =
        std::make_unique<Loaded>(std::move(schemas), chosen, version, std::move(translation));
    const schema::Catalog &catalog = m_loaded->schema.catalog;
    const schema::Translation &texts = m_loaded->translation;
    m_loaded->options.reserve(catalog.options.size());
    for (const schema::Option &option : catalog.options) {
        const std::size_t index = m_loaded->options.size();
        m_loaded->options.push_back(std::make_unique<OptionBridge>(index, option, texts, this));
        if (option.when) {
            for (const std::size_t other : schema::optionsIn(*option.when)) {
                m_loaded->dependents[other].push_back(m_loaded->options.back().get());
            }
        }
    }
    if (m_hasOutsideConfig) {
        m_loaded->values.setOutside(core::outsideBeforeAnswer(m_loaded->schema));
    }
    for (const schema::Page &page : catalog.pages) {
        m_loaded->pages.push_back(std::make_unique<OptionPageBridge>(page, texts, this));
    }
}

QList<OptionPageBridge *> TargetBridge::pages() const
{
    QList<OptionPageBridge *> pages;
    if (shown() != nullptr) {
        pages.reserve(static_cast<qsizetype>(m_loaded->pages.size()));
        for (const auto &page : m_loaded->pages) {
            pages.append(page.get());
        }
    }
    return pages;
}

bool TargetBridge::hasMonitorScope() const
{
    const schema::Catalog *catalog = shown();
    return catalog != nullptr && std::ranges::any_of(catalog->options, &schema::Option::monitor);
}

OptionBridge *TargetBridge::option(const QString &id) const
{
    const schema::Catalog *catalog = shown();
    const schema::Option *option = catalog != nullptr ? catalog->find(id.toStdString()) : nullptr;
    return option != nullptr ? optionAt(static_cast<std::size_t>(option - catalog->options.data()))
                             : nullptr;
}

QList<OptionBridge *> TargetBridge::findOptions(const QString &text) const
{
    QList<OptionBridge *> found;
    if (shown() == nullptr) {
        return found;
    }
    for (const std::size_t index : m_loaded->search.find(toText(text))) {
        OptionBridge *option = optionAt(index);
        if (!option->hidden()) {
            found.append(option);
        }
    }
    return found;
}

EditResultValue TargetBridge::setScopeMonitor(const QString &name)
{
    if (!name.isEmpty() && !hasMonitorScope()) {
        return EditResultValue::refused(core::IssueCode::NoMonitorScope);
    }
    if (!name.isEmpty() && !schema::isMonitorName(toText(name))) {
        return EditResultValue::refused(core::IssueCode::UnsupportedMonitor);
    }
    if (name == m_scopeMonitor) {
        return {};
    }
    if (const auto code = refuseChange()) {
        return EditResultValue::refused(*code);
    }
    m_scopeMonitor = name;
    refresh(allOptions(), [this] { emit scopeMonitorChanged(); });
    return {};
}

EditResultValue TargetBridge::discardChanges()
{
    if (const auto code = refuseWhileBusy()) {
        return EditResultValue::refused(*code);
    }
    if (m_loaded != nullptr) {
        m_loaded->values.discard();
        if (m_files != nullptr) {
            m_files->store.forgetConfirmed();
        }
        refresh(allOptions());
        lookAgain();
        takeBackDropped();
    }
    return {};
}

EditResultValue TargetBridge::confirmUntestedVersion()
{
    if (m_state.versionState != VersionUntested) {
        return EditResultValue::refused(core::IssueCode::NotUntested);
    }
    if (!m_state.untestedConfirmed) {
        if (m_confirmed != nullptr && !m_confirmed->add(toText(m_id), m_loaded->version)) {
            qWarning("HyprConfig: the confirmation of an untested version could not be saved, so "
                     "the app will ask for it again.");
        }
        State next = m_state;
        next.untestedConfirmed = true;
        become(std::move(next));
    }
    return {};
}

std::optional<core::IssueCode> TargetBridge::refuseEdit()
{
    return m_state.status == Ready ? refuseWhileBusy() : core::IssueCode::TargetNotReady;
}

std::optional<core::IssueCode> TargetBridge::refuseWhileBusy()
{
    return m_state.busy ? core::IssueCode::Busy : refuseChange();
}

std::optional<core::IssueCode> TargetBridge::refuseChange()
{
    if (m_changesInARow < kMaxChangesInARow) {
        return std::nullopt;
    }
    if (m_changesInARow == kMaxChangesInARow) { // the first one that is refused
        ++m_changesInARow;
        qWarning(
            "HyprConfig: more than %zu changes in a row in \"%s\". Do two signal handlers undo "
            "each other's changes?",
            kMaxChangesInARow, qUtf8Printable(m_id));
    }
    return core::IssueCode::Busy;
}

void TargetBridge::valueChanged(std::size_t index)
{
    std::vector<OptionBridge *> options{optionAt(index)};
    const std::vector<OptionBridge *> &dependents = m_loaded->dependents[index];
    options.insert(options.end(), dependents.begin(), dependents.end());
    refresh(options);
    lookAgain();
    takeBackDropped();
}

void TargetBridge::become(State next, const std::function<void()> &tellLast)
{
    const State before = std::exchange(m_state, std::move(next));
    const bool firstReady = m_state.status == Ready && !m_wasReady;
    m_wasReady = m_wasReady || firstReady;
    refresh(allOptions(), [this, before, now = m_state, firstReady, tellLast] {
        if (firstReady) {
            emit pagesChanged();
        }
        tellChanges(before, now);
        if (tellLast) {
            tellLast();
        }
        // QML may still use the objects of a list until it knows that the list changed (§3).
        for (BackupBridge *backup : before.backups) {
            if (!now.backups.contains(backup)) {
                backup->deleteLater();
            }
        }
        for (MigrationBridge *migration : before.migrations) {
            if (!now.migrations.contains(migration)) {
                migration->deleteLater();
            }
        }
    });
}

void TargetBridge::tellChanges(const State &before, const State &now)
{
    const auto tell = [this, &before, &now](auto State::*field, void (TargetBridge::*signal)()) {
        if (before.*field != now.*field) {
            emit(this->*signal)();
        }
    };
    tell(&State::title, &TargetBridge::titleChanged);
    tell(&State::versionState, &TargetBridge::versionStateChanged);
    tell(&State::detectedVersion, &TargetBridge::detectedVersionChanged);
    tell(&State::reportedVersion, &TargetBridge::reportedVersionChanged);
    tell(&State::unsupportedReason, &TargetBridge::unsupportedReasonChanged);
    tell(&State::schemaMin, &TargetBridge::schemaMinChanged);
    tell(&State::schemaMax, &TargetBridge::schemaMaxChanged);
    tell(&State::untestedConfirmed, &TargetBridge::untestedConfirmedChanged);
    tell(&State::problems, &TargetBridge::problemsChanged);
    tell(&State::notices, &TargetBridge::noticesChanged);
    tell(&State::outsideConfigKnown, &TargetBridge::outsideConfigKnownChanged);
    tell(&State::changedOnDisk, &TargetBridge::changedOnDiskChanged);
    tell(&State::readOnlyFiles, &TargetBridge::readOnlyFilesChanged);
    tell(&State::generatedFiles, &TargetBridge::generatedFilesChanged);
    tell(&State::backups, &TargetBridge::backupsChanged);
    tell(&State::migrations, &TargetBridge::migrationsChanged);
    tell(&State::restartOptions, &TargetBridge::restartOptionsChanged);
    if (before.restartOptions.isEmpty() != now.restartOptions.isEmpty()) {
        emit restartNeededChanged();
    }
    tell(&State::inputDevices, &TargetBridge::inputDevicesChanged);
    tell(&State::globalShortcuts, &TargetBridge::globalShortcutsChanged);
    tell(&State::trying, &TargetBridge::tryingChanged);
    tell(&State::trySecondsLeft, &TargetBridge::trySecondsLeftChanged);
    tell(&State::busy, &TargetBridge::busyChanged);
    tell(&State::status, &TargetBridge::statusChanged);
}

void TargetBridge::refresh(const std::vector<OptionBridge *> &options,
                           const std::function<void()> &tellMore)
{
    struct Change
    {
        OptionBridge *option;
        OptionBridge::State before;
        OptionBridge::State now;
    };
    std::vector<Change> changes;
    changes.reserve(options.size());
    for (OptionBridge *option : options) {
        OptionBridge::State before = option->update();
        changes.push_back({
            .option = option,
            .before = std::move(before),
            .now = option->state(),
        });
    }
    const QList<OptionBridge *> modifiedBefore = std::exchange(m_modifiedOptions, {});
    if (m_loaded != nullptr) {
        for (const std::size_t option : m_loaded->values.modifiedOptions()) {
            m_modifiedOptions.append(optionAt(option));
        }
    }

    const std::function<void()> tellConflicts = updateConflicts();
    const std::function<void()> tellMonitors = updateMonitors();
    const bool undo = canUndo();
    const bool undoChanged = undo != std::exchange(m_couldUndo, undo);

    tell([this, changes = std::move(changes), modifiedBefore, modified = m_modifiedOptions,
          undoChanged, tellConflicts, tellMonitors, tellMore] {
        // First, so that Core has told its own before a handler of an option makes another change.
        if (modified.isEmpty() != modifiedBefore.isEmpty()) {
            emit hasUnsavedChangesChanged();
        }
        if (modified != modifiedBefore) {
            emit modifiedOptionsChanged();
        }
        tellConflicts();
        tellMonitors();
        if (undoChanged) {
            emit canUndoChanged();
        }
        for (const Change &change : changes) {
            change.option->tellChanges(change.before, change.now);
        }
        if (tellMore) {
            tellMore();
        }
    });
}

std::function<void()> TargetBridge::updateConflicts()
{
    struct Change
    {
        ConflictBridge *conflict;
        ConflictBridge::State before;
        ConflictBridge::State now;
    };
    std::vector<Change> changes;
    const QList<ConflictBridge *> listed = std::exchange(m_conflicts, {});
    if (m_loaded != nullptr) {
        for (schema::ValueConflict &found : m_loaded->values.conflicts()) {
            const auto same =
                std::ranges::find_if(listed, [&found](const ConflictBridge *conflict) {
                    return conflict->isAbout(found);
                });
            if (same == listed.end()) {
                // NOLINTNEXTLINE(cppcoreguidelines-owning-memory): this object is its parent.
                m_conflicts.append(new ConflictBridge(std::move(found), this));
                continue;
            }
            m_conflicts.append(*same);
            ConflictBridge::State before = (*same)->update();
            changes.push_back(
                {.conflict = *same, .before = std::move(before), .now = (*same)->state()});
        }
    }
    return [this, changes = std::move(changes), listed, now = m_conflicts] {
        for (const Change &change : changes) {
            change.conflict->tellChanges(change.before, change.now);
        }
        if (now == listed) {
            return;
        }
        emit conflictsChanged();
        // As in become().
        for (ConflictBridge *conflict : listed) {
            if (!now.contains(conflict)) {
                conflict->deleteLater();
            }
        }
    };
}

std::set<std::string> TargetBridge::monitorsWithValues() const
{
    std::set<std::string> names(m_unsupportedMonitors.begin(), m_unsupportedMonitors.end());
    if (m_loaded == nullptr) {
        return names;
    }
    const std::vector<schema::Option> &options = m_loaded->schema.catalog.options;
    for (std::size_t i = 0; i < options.size(); ++i) {
        if (!options[i].monitor) {
            continue;
        }
        for (std::string &name : m_loaded->values.monitorsWithValue(i)) {
            names.insert(std::move(name));
        }
        // A value that the user removed is in the files until the save.
        for (std::string &name : m_loaded->values.modifiedScopes(i)) {
            names.insert(std::move(name));
        }
    }
    names.erase(std::string()); // the global scope
    return names;
}

std::function<void()> TargetBridge::updateMonitors()
{
    struct Change
    {
        MonitorBridge *monitor;
        MonitorBridge::State before;
        MonitorBridge::State now;
    };
    std::vector<Change> changes;
    const QList<MonitorBridge *> listed = std::exchange(m_monitors, {});
    const auto add = [&](const std::string &name, MonitorBridge::State state) {
        const auto same = std::ranges::find(listed, name, &MonitorBridge::key);
        if (same == listed.end()) {
            // NOLINTNEXTLINE(cppcoreguidelines-owning-memory): this object is its parent.
            m_monitors.append(new MonitorBridge(name, std::move(state), this));
            return;
        }
        m_monitors.append(*same);
        MonitorBridge::State before = (*same)->update(std::move(state));
        changes.push_back({.monitor = *same, .before = std::move(before), .now = (*same)->state()});
    };
    std::set<std::string> withValues = monitorsWithValues();
    if (m_connected.has_value()) {
        for (const core::ConnectedMonitor &monitor : *m_connected) {
            const bool hasValues = withValues.erase(monitor.name) != 0;
            add(monitor.name, {.connected = monitor, .hasOverrides = hasValues});
        }
    }
    for (const std::string &name : withValues) {
        add(name, {.connected = std::nullopt, .hasOverrides = true});
    }
    return [changes = std::move(changes), listed, now = m_monitors, this] {
        for (const Change &change : changes) {
            change.monitor->tellChanges(change.before, change.now);
        }
        if (now == listed) {
            return;
        }
        emit monitorsChanged();
        // As in become().
        for (MonitorBridge *monitor : listed) {
            if (!now.contains(monitor)) {
                monitor->deleteLater();
            }
        }
    };
}

void TargetBridge::tell(std::function<void()> emitSignals)
{
    m_untold.push_back(std::move(emitSignals));
    ++m_changesInARow;
    if (m_untold.size() > 1) {
        return;
    }
    while (!m_untold.empty()) {
        m_untold.front()();
        m_untold.pop_front();
    }
    m_changesInARow = 0;
}

const schema::Catalog *TargetBridge::shown() const
{
    return m_wasReady ? &m_loaded->schema.catalog : nullptr;
}

std::vector<OptionBridge *> TargetBridge::allOptions() const
{
    std::vector<OptionBridge *> options;
    if (m_loaded != nullptr) {
        options.reserve(m_loaded->options.size());
        for (const auto &option : m_loaded->options) {
            options.push_back(option.get());
        }
    }
    return options;
}

} // namespace hyprconfig::bridge
