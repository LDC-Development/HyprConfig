#include "core/targetstore.h"

#include "core/atomicfile.h"
#include "core/jsonwriter.h"
#include "core/ownstate.h"
#include "core/scalarcheck.h"
#include "core/targetfile.h"
#include "core/valuecheck.h"

#include <algorithm>
#include <set>
#include <system_error>
#include <utility>
#include <variant>

namespace hyprconfig::core {

namespace fs = std::filesystem;

namespace {

// Only the user may read the state: it can hold a sensitive value.
constexpr fs::perms kPrivateFile = fs::perms::owner_read | fs::perms::owner_write;

// The state of a file that each monitor has one of.
constexpr const char *kStateFileName = "values.json";

json::Value emptyObject()
{
    return json::Value::fromMembers({}).value_or(json::Value());
}

StoreResult ended(StoreOutcome outcome, IssueCode code, fs::path file = {})
{
    StoreResult result;
    result.outcome = outcome;
    result.issues.push_back({.code = code, .path = {}, .optionId = {}});
    result.file = std::move(file);
    return result;
}

StoreResult failed(IssueCode code, fs::path file = {})
{
    return ended(StoreOutcome::Failed, code, std::move(file));
}

// Also for a link that leads nowhere.
bool isThere(const fs::path &path)
{
    std::error_code error;
    return fs::symlink_status(path, error).type() != fs::file_type::not_found;
}

// Whether `path` itself is a link. The app makes its own state, so one there is not its own, and
// writing would go through it to a file that the user was never asked about.
bool isLink(const fs::path &path)
{
    std::error_code error;
    return fs::is_symlink(fs::symlink_status(path, error));
}

// The options that are not set to the same in both, in some scope. Sorted.
std::vector<std::size_t> differences(const std::vector<schema::SavedValue> &before,
                                     const std::vector<schema::SavedValue> &after)
{
    std::map<std::pair<std::size_t, std::string_view>, const json::Value *> old;
    for (const schema::SavedValue &value : before) {
        old.emplace(std::pair(value.option, std::string_view(value.monitor)), &value.value);
    }
    std::set<std::size_t> changed;
    for (const schema::SavedValue &value : after) {
        const auto found = old.find(std::pair(value.option, std::string_view(value.monitor)));
        if (found == old.end() || !(*found->second == value.value)) {
            changed.insert(value.option);
        }
        if (found != old.end()) {
            old.erase(found);
        }
    }
    for (const auto &[scope, value] : old) {
        changed.insert(scope.first);
    }
    return {changed.begin(), changed.end()};
}

// What is wrong in the new values, also in a part that the user did not change. In a file of the
// target that stays as it is, but a file of HyprConfig only gets values that are right in full: the
// option would be missing there without a word.
void addWrongParts(std::vector<Issue> &issues, const schema::Catalog &catalog,
                   std::span<const ValueChange> changes)
{
    for (const ValueChange &change : changes) {
        if (change.value == nullptr) {
            continue;
        }
        const schema::Option &option = catalog.options[change.option];
        for (Issue &issue : schema::validateValue(option.value, *change.value)) {
            issue.optionId = option.id;
            issues.push_back(std::move(issue));
        }
    }
}

// What the target has to do about these options.
void addApply(StoreResult &result, const schema::Catalog &catalog,
              const std::vector<std::size_t> &changed)
{
    for (const std::size_t option : changed) {
        const schema::ApplyMode apply = catalog.options[option].apply;
        result.report.needsReload |= apply == schema::ApplyMode::Reload;
        if (apply == schema::ApplyMode::Restart) {
            result.needRestart.push_back(option);
        }
    }
}

} // namespace

// What a save writes, in this order, and what the app knows once it has.
struct TargetStore::Plan
{
    struct Output
    {
        fs::path path;
        std::string bytes;
        std::optional<fs::perms> permissions;
    };
    std::vector<Output> outputs;
    std::vector<fs::path> paths; // of `outputs`
    std::vector<std::pair<FileId, Known>> after;
    std::vector<WrittenFile> files; // for the report
};

TargetStore::TargetStore(const Module &module, const schema::SchemaFile &schema,
                         schema::Version version, const fs::path &state, BackupStore::Clock clock)
    : m_module(module), m_schema(schema), m_version(version),
      m_backups(state.lexically_normal() / "backups" / module.info().id, kDefaultBackupsKept,
                std::move(clock))
{
    const ModuleInfo &info = module.info();
    const fs::path values = state.lexically_normal() / "values" / info.id;
    for (std::size_t i = 0; i < info.files.size(); ++i) {
        const std::string &pathRoot = info.locations.all()[i].pathRoot;
        const auto known = std::ranges::find(m_groups, pathRoot, &Group::pathRoot);
        m_groupOf.push_back(static_cast<std::size_t>(known - m_groups.begin()));
        if (known != m_groups.end()) {
            continue;
        }
        LocationFile file = info.files[i];
        file.path = file.path.lexically_normal();
        Group group{.pathRoot = pathRoot, .location = i, .file = file, .state = {}};
        if (file.owner == FileOwner::HyprConfig) {
            const bool perMonitor = !file.fileName.empty();
            group.state = LocationFile{
                .path = values / (perMonitor ? pathRoot : pathRoot + ".json"),
                .fileName = perMonitor ? kStateFileName : "",
                .owner = FileOwner::HyprConfig,
            };
        }
        m_groups.push_back(std::move(group));
    }
}

// ---- paths -------------------------------------------------------------------------------------

fs::path TargetStore::pathOfFile(const FileId &id) const
{
    return pathOf(m_groups[id.group].file, id.monitor).value_or(fs::path());
}

fs::path TargetStore::pathForModule(const FileId &id) const
{
    const LocationFile &file = m_module.info().files[m_groups[id.group].location];
    return pathOf(file, id.monitor).value_or(fs::path());
}

fs::path TargetStore::pathOfState(const FileId &id) const
{
    const auto &state = m_groups[id.group].state;
    return state.has_value() ? pathOf(*state, id.monitor).value_or(fs::path()) : fs::path();
}

std::optional<TargetStore::FileId> TargetStore::fileAt(const fs::path &path) const
{
    for (std::size_t group = 0; group < m_groups.size(); ++group) {
        const bool perMonitor = !m_groups[group].file.fileName.empty();
        FileId id{
            .group = group,
            .monitor = perMonitor ? path.parent_path().filename().string() : std::string(),
        };
        if (!path.empty() && (pathOfFile(id) == path || pathOfState(id) == path)) {
            return id;
        }
    }
    return std::nullopt;
}

// ---- reading -----------------------------------------------------------------------------------

std::optional<FileProblem> TargetStore::load()
{
    std::map<FileId, Known> files;
    std::vector<std::string> unsupported;
    m_problem.reset();
    for (std::size_t group = 0; group < m_groups.size() && !m_problem.has_value(); ++group) {
        m_problem = read(group, files, unsupported);
    }
    m_loaded = !m_problem.has_value();
    if (!m_loaded) {
        files.clear();
        unsupported.clear();
    }
    m_files = std::move(files);
    m_unsupported = std::move(unsupported);
    return m_problem;
}

std::optional<FileProblem> TargetStore::read(std::size_t group, std::map<FileId, Known> &files,
                                             std::vector<std::string> &unsupported) const
{
    // The values of a file that HyprConfig owns are in its state.
    const LocationFile &source = m_groups[group].state.value_or(m_groups[group].file);
    std::vector<std::string> monitors = {std::string()};
    if (!source.fileName.empty()) {
        auto found = findMonitorFiles(source.path, source.fileName);
        if (const auto *code = std::get_if<IssueCode>(&found)) {
            return FileProblem{.code = *code, .file = source.path};
        }
        auto &names = std::get<MonitorFiles>(found);
        monitors = std::move(names.monitors);
        unsupported.insert(unsupported.end(), names.unsupported.begin(), names.unsupported.end());
    }
    for (std::string &monitor : monitors) {
        FileId id{.group = group, .monitor = std::move(monitor)};
        Known known{.bytes = {}, .textHash = {}, .values = emptyObject()};
        if (m_groups[group].state.has_value()) {
            auto state = readOwnState(pathOfState(id));
            if (auto *own = std::get_if<OwnState>(&state)) {
                known.hasState = true;
                known.textHash = std::move(own->textHash);
                known.values = std::move(own->values);
            } else {
                known.hasState = std::get<OwnStateProblem>(state) == OwnStateProblem::Unreadable;
            }
        } else {
            const fs::path path = pathOfFile(id);
            auto file = readTargetFile(path);
            if (const auto *code = std::get_if<IssueCode>(&file)) {
                return FileProblem{.code = *code, .file = path};
            }
            known.bytes = std::move(std::get<TargetFile>(file).bytes);
            known.values = std::move(std::get<TargetFile>(file).tree);
        }
        files.insert_or_assign(std::move(id), std::move(known));
    }
    return std::nullopt;
}

TargetValues TargetStore::values() const
{
    TargetValues result;
    std::set<std::string> unsupported(m_unsupported.begin(), m_unsupported.end());
    for (const auto &[id, known] : m_files) {
        FileValues read = readValues(m_schema, m_module.info().locations,
                                     m_groups[id.group].pathRoot, known.values, id.monitor);
        std::ranges::move(read.values, std::back_inserter(result.values));
        unsupported.insert(read.unsupportedMonitors.begin(), read.unsupportedMonitors.end());
    }
    result.unsupportedMonitors.assign(unsupported.begin(), unsupported.end());
    return result;
}

// ---- saving ------------------------------------------------------------------------------------

StoreResult TargetStore::save(std::span<const ValueChange> changes)
{
    if (!m_loaded) {
        return failed(IssueCode::TargetNotReady);
    }

    // Each change goes to one file.
    std::map<FileId, std::vector<ValueChange>> byFile;
    std::vector<Issue> issues;
    for (const ValueChange &change : changes) {
        const schema::Binding &binding = m_schema.bindings[change.option];
        const auto &place = change.monitor.empty() ? binding.global : binding.monitor;
        if (!place.has_value()) {
            issues.push_back({
                .code = IssueCode::NotInScope,
                .path = {},
                .optionId = m_schema.catalog.options[change.option].id,
            });
            continue;
        }
        const std::size_t group = m_groupOf[place->location];
        const bool perMonitor = !m_groups[group].file.fileName.empty();
        byFile[{.group = group, .monitor = perMonitor ? change.monitor : std::string()}].push_back(
            change);
    }

    std::vector<NewFile> files;
    std::set<std::size_t> changed;
    for (const auto &[id, own] : byFile) {
        const auto known = m_files.find(id);
        const json::Value none = emptyObject();
        const json::Value &before = known != m_files.end() ? known->second.values : none;
        auto made = changeValues(m_schema, m_module.info().locations, m_groups[id.group].pathRoot,
                                 before, id.monitor, own);
        if (auto *refused = std::get_if<std::vector<Issue>>(&made)) {
            std::ranges::move(*refused, std::back_inserter(issues));
            continue;
        }
        auto &after = std::get<json::Value>(made);
        if (after == before) {
            continue;
        }
        if (m_groups[id.group].state.has_value()) {
            addWrongParts(issues, m_schema.catalog, own);
        }
        files.push_back({.id = id, .values = std::move(after)});
        for (const ValueChange &change : own) {
            changed.insert(change.option);
        }
    }
    if (!issues.empty()) {
        StoreResult result;
        result.issues = std::move(issues);
        return result;
    }

    StoreResult result = write(std::move(files), BackupReason::Save);
    if (result.outcome == StoreOutcome::Done) {
        addApply(result, m_schema.catalog, {changed.begin(), changed.end()});
    }
    return result;
}

std::optional<std::string> TargetStore::textOf(const FileId &id, const json::Value &values) const
{
    const Group &group = m_groups[id.group];
    if (!group.state.has_value()) {
        return json::write(values, configFileLimits);
    }
    return m_module.render(pathForModule(id),
                           valuesToRender(m_schema, m_module.info().locations, m_version,
                                          group.pathRoot, values, id.monitor));
}

std::optional<StoreResult> TargetStore::check(const FileId &id, FileChange &change) const
{
    const fs::path path = pathOfFile(id);
    const auto found = m_files.find(id);
    const Known none{.bytes = {}, .textHash = {}, .values = {}};
    const Known &known = found != m_files.end() ? found->second : none;

    if (isLink(pathOfState(id))) {
        return failed(IssueCode::WriteFailed, pathOfState(id));
    }
    if (!m_groups[id.group].state.has_value()) {
        const auto now = readTargetFile(path);
        if (const auto *code = std::get_if<IssueCode>(&now)) {
            return failed(*code, path);
        }
        const auto &bytes = std::get<TargetFile>(now).bytes;
        if (bytes != known.bytes) {
            return ended(StoreOutcome::ChangedOnDisk, IssueCode::ChangedOnDisk, path);
        }
        change = bytes.has_value() ? FileChange::Replaced : FileChange::Created;
        return std::nullopt;
    }

    const auto now = json::readFile(path, configFileLimits.maxBytes);
    const auto *error = std::get_if<json::ReadError>(&now);
    const bool missing = error != nullptr && error->code == json::ReadErrorCode::NotFound;
    // One that is too large is not the one the app wrote. The backup can still hold it.
    if (error != nullptr && !missing && error->code != json::ReadErrorCode::TooLarge) {
        return failed(IssueCode::ReadFailed, path);
    }
    const auto *text = std::get_if<std::string>(&now);
    const bool same =
        known.hasState ? text != nullptr && textHashOf(*text) == known.textHash : missing;
    if (!same && !m_accepted) {
        return ended(StoreOutcome::NeedsConfirmation, IssueCode::OwnFileChanged, path);
    }
    change = missing ? FileChange::Created : FileChange::Replaced;
    return std::nullopt;
}

std::optional<StoreResult> TargetStore::checkAll(Plan &plan) const
{
    std::optional<StoreResult> worst;
    for (WrittenFile &file : plan.files) {
        const FileId id{.group = m_groupOf[file.location], .monitor = file.monitor};
        auto refused = check(id, file.change);
        if (refused.has_value() && (!worst.has_value() || refused->outcome > worst->outcome)) {
            worst = std::move(refused);
        }
    }
    return worst;
}

std::optional<StoreResult> TargetStore::plan(std::vector<NewFile> files, Plan &plan) const
{
    for (NewFile &file : files) {
        const fs::path path = pathOfFile(file.id);
        auto text = textOf(file.id, file.values);
        if (path.empty() || !text.has_value()) {
            return failed(IssueCode::WriteFailed, path);
        }
        Known known{.bytes = {}, .textHash = {}, .values = std::move(file.values)};
        if (m_groups[file.id.group].state.has_value()) {
            // The state goes first. If the app dies between the two writes, the file is not the one
            // the state remembers, so the next save asks, and no value is lost.
            auto state = ownStateBytes(*text, known.values);
            if (!state.has_value()) {
                return failed(IssueCode::WriteFailed, path);
            }
            known.hasState = true;
            known.textHash = textHashOf(*text);
            plan.outputs.push_back({
                .path = pathOfState(file.id),
                .bytes = std::move(*state),
                .permissions = kPrivateFile,
            });
        } else {
            known.bytes = *text;
        }
        plan.outputs.push_back({.path = path, .bytes = std::move(*text), .permissions = {}});
        plan.files.push_back({
            .path = pathForModule(file.id),
            .location = m_groups[file.id.group].location,
            .monitor = file.id.monitor,
        });
        plan.after.emplace_back(std::move(file.id), std::move(known));
    }
    // Two paths can lead to one file, as when the user links the file of a monitor to that of
    // another. Only the last text would stay, so such a save has to be made in two.
    std::set<fs::path> real;
    plan.paths.reserve(plan.outputs.size());
    for (const Plan::Output &output : plan.outputs) {
        std::error_code error;
        const fs::path target = fs::weakly_canonical(output.path, error);
        if (!error && !real.insert(target).second) {
            return failed(IssueCode::WriteFailed, output.path);
        }
        plan.paths.push_back(output.path);
    }
    return std::nullopt;
}

std::optional<StoreResult> TargetStore::writeAll(const Plan &plan, const std::string &backupId)
{
    for (std::size_t i = 0; i < plan.outputs.size(); ++i) {
        const Plan::Output &output = plan.outputs[i];
        if (createParentFolders(output.path, m_newFolders) &&
            writeFileAtomically(output.path, output.bytes, output.permissions)) {
            continue;
        }
        // A write that failed left its file as it was, and the ones after it were not touched.
        const BackupResult back =
            m_backups.putBack(backupId, plan.paths, std::span(plan.paths).first(i));
        m_newFolders.insert(m_newFolders.end(), back.newFolders.begin(), back.newFolders.end());
        StoreResult result = failed(IssueCode::WriteFailed, output.path);
        result.rollbackFailed = !back.ok();
        if (back.ok()) {
            m_backups.remove(backupId);
        } else {
            result.backupId = backupId; // the user may need it
        }
        return result;
    }
    return std::nullopt;
}

StoreResult TargetStore::write(std::vector<NewFile> files, BackupReason reason)
{
    StoreResult result;
    result.outcome = StoreOutcome::Done;
    if (!files.empty()) {
        Plan plan;
        if (auto refused = this->plan(std::move(files), plan)) {
            return std::move(*refused);
        }
        // As late as possible: another program can change a file at any time.
        if (auto refused = checkAll(plan)) {
            return std::move(*refused);
        }
        BackupResult backup = m_backups.create(plan.paths, reason);
        if (!backup.ok()) {
            return failed(IssueCode::BackupFailed);
        }
        if (auto stopped = writeAll(plan, backup.id)) {
            return std::move(*stopped);
        }
        m_backups.prune();
        for (auto &[id, known] : plan.after) {
            m_files.insert_or_assign(std::move(id), std::move(known));
        }
        m_accepted = false;
        result.backupId = std::move(backup.id);
        result.report.files = std::move(plan.files);
    }
    result.report.newFolders = m_newFolders;
    return result;
}

// ---- backups and undo --------------------------------------------------------------------------

std::vector<BackupInfo> TargetStore::backups() const
{
    std::vector<BackupInfo> all = m_backups.list();
    for (BackupInfo &backup : all) {
        std::erase_if(backup.files, [this](const BackupFile &file) {
            const auto id = fileAt(file.path);
            return id.has_value() && pathOfState(*id) == file.path;
        });
    }
    return all;
}

StoreResult TargetStore::restore(std::string_view id)
{
    const std::vector<BackupInfo> all = m_backups.list();
    const auto backup = std::ranges::find(all, id, &BackupInfo::id);
    if (backup == all.end()) {
        return failed(IssueCode::NoSuchBackup);
    }

    struct Restored
    {
        FileId id;
        bool existed = false;
    };
    std::vector<fs::path> ours; // the store refuses a backup that names anything else
    std::vector<Restored> files;
    std::vector<FileInstead> instead;
    for (const BackupFile &file : backup->files) {
        const auto found = fileAt(file.path);
        if (!found.has_value()) {
            continue;
        }
        if (isLink(pathOfState(*found))) {
            return failed(IssueCode::WriteFailed, pathOfState(*found));
        }
        ours.push_back(file.path);
        if (pathOfState(*found) == file.path) {
            continue;
        }
        files.push_back({.id = *found, .existed = isThere(file.path)});
        if (file.existed || !m_groups[found->group].state.has_value()) {
            continue;
        }
        auto text = textOf(*found, emptyObject());
        auto state = text.has_value() ? ownStateBytes(*text, emptyObject()) : std::nullopt;
        if (!state.has_value()) {
            return failed(IssueCode::WriteFailed, file.path);
        }
        instead.push_back({.path = file.path, .bytes = std::move(*text), .permissions = {}});
        instead.push_back({
            .path = pathOfState(*found),
            .bytes = std::move(*state),
            .permissions = kPrivateFile,
        });
    }

    const TargetValues before = values();
    const BackupResult done = m_backups.restore(id, ours, instead);
    m_newFolders.insert(m_newFolders.end(), done.newFolders.begin(), done.newFolders.end());
    if (!done.ok()) {
        StoreResult result = failed(done.error.value_or(IssueCode::WriteFailed));
        result.backupId = done.id;
        result.rollbackFailed = done.rollbackFailed;
        return result;
    }

    StoreResult result;
    result.outcome = StoreOutcome::Done;
    result.backupId = done.id;
    result.report.newFolders = m_newFolders;
    for (const Restored &file : files) {
        const fs::path path = pathOfFile(file.id);
        const bool exists = isThere(path);
        if (!file.existed && !exists) {
            continue;
        }
        FileChange change = file.existed ? FileChange::Replaced : FileChange::Created;
        if (!exists) {
            change = FileChange::Deleted;
        }
        result.report.files.push_back({
            .path = pathForModule(file.id),
            .location = m_groups[file.id.group].location,
            .monitor = file.id.monitor,
            .change = change,
        });
    }
    m_accepted = false;
    load();
    addApply(result, m_schema.catalog, differences(before.values, values().values));
    return result;
}

} // namespace hyprconfig::core
