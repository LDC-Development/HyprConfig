#include "core/targetstore.h"

#include "core/atomicfile.h"
#include "core/jsonwriter.h"
#include "core/ownstate.h"
#include "core/scalarcheck.h"
#include "core/targetfile.h"
#include "core/valuecheck.h"

#include <algorithm>
#include <cstdint>
#include <set>
#include <string>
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

// Tells what a file holds now from what it holds after another change. `text` is null when there is
// no file, or when it is too large to read.
std::string versionOf(const fs::path &path, const std::string *text)
{
    if (text != nullptr) {
        return textHashOf(*text);
    }
    std::error_code error;
    const std::uintmax_t size = fs::file_size(path, error);
    if (error) {
        return "no file";
    }
    const auto time = fs::last_write_time(path, error).time_since_epoch().count();
    return std::to_string(size) + " bytes, " + std::to_string(time);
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
        std::optional<fs::perms> limit;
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

std::optional<TargetStore::FileId> TargetStore::fileOf(std::size_t option,
                                                       std::string_view monitor) const
{
    const schema::Binding &binding = m_schema.bindings[option];
    const auto &place = monitor.empty() ? binding.global : binding.monitor;
    if (!place.has_value()) {
        return std::nullopt;
    }
    const std::size_t group = m_groupOf[place->location];
    const bool perMonitor = !m_groups[group].file.fileName.empty();
    return FileId{.group = group, .monitor = std::string(perMonitor ? monitor : "")};
}

void TargetStore::findReadOnly()
{
    m_readOnly.clear();
    for (const auto &[id, known] : m_files) {
        if (!canReplaceFile(pathOfFile(id))) {
            m_readOnly.insert(id);
        }
    }
}

bool TargetStore::isReadOnly(std::size_t option, std::string_view monitor) const
{
    const std::optional<FileId> id = fileOf(option, monitor);
    if (!id.has_value()) {
        return false;
    }
    // A monitor without a file: where it would be.
    return m_files.contains(*id) ? m_readOnly.contains(*id) : !canReplaceFile(pathOfFile(*id));
}

std::vector<fs::path> TargetStore::readOnlyFiles() const
{
    std::set<fs::path> files;
    for (const FileId &id : m_readOnly) {
        files.insert(pathOfFile(id));
    }
    for (const Group &group : m_groups) {
        // As for any file in it.
        if (!group.file.fileName.empty() &&
            !canReplaceFile(group.file.path / group.file.fileName)) {
            files.insert(group.file.path);
        }
    }
    return {files.begin(), files.end()};
}

// ---- reading -----------------------------------------------------------------------------------

std::optional<FileProblem> TargetStore::load()
{
    std::map<FileId, Known> files;
    std::vector<std::string> unsupported;
    m_problem.reset();
    for (std::size_t group = 0; group < m_groups.size() && !m_problem.has_value(); ++group) {
        auto found = findFiles(group, unsupported);
        if (auto *problem = std::get_if<FileProblem>(&found)) {
            m_problem = std::move(*problem);
            break;
        }
        for (FileId &id : std::get<std::vector<FileId>>(found)) {
            auto known = read(id);
            if (auto *problem = std::get_if<FileProblem>(&known)) {
                m_problem = std::move(*problem);
                break;
            }
            files.insert_or_assign(std::move(id), std::move(std::get<Known>(known)));
        }
    }
    m_loaded = !m_problem.has_value();
    if (m_loaded) {
        m_files = std::move(files);
        m_unsupported = std::move(unsupported);
        findReadOnly();
    }
    return m_problem;
}

std::variant<std::vector<TargetStore::FileId>, FileProblem>
TargetStore::findFiles(std::size_t group, std::vector<std::string> &unsupported) const
{
    // The values of a file that HyprConfig owns are in its state.
    const LocationFile &source = m_groups[group].state.value_or(m_groups[group].file);
    std::vector<FileId> ids;
    if (source.fileName.empty()) {
        ids.push_back({.group = group, .monitor = {}});
        return ids;
    }
    auto found = findMonitorFiles(source.path, source.fileName);
    if (const auto *code = std::get_if<IssueCode>(&found)) {
        return FileProblem{.code = *code, .file = source.path};
    }
    auto &names = std::get<MonitorFiles>(found);
    ids.reserve(names.monitors.size());
    for (std::string &monitor : names.monitors) {
        ids.push_back({.group = group, .monitor = std::move(monitor)});
    }
    unsupported.insert(unsupported.end(), names.unsupported.begin(), names.unsupported.end());
    return ids;
}

std::variant<TargetStore::Known, FileProblem> TargetStore::read(const FileId &id) const
{
    Known known{.bytes = {}, .textHash = {}, .values = emptyObject()};
    if (m_groups[id.group].state.has_value()) {
        auto state = readOwnState(pathOfState(id));
        if (auto *own = std::get_if<OwnState>(&state)) {
            known.hasState = true;
            known.textHash = std::move(own->textHash);
            known.values = std::move(own->values);
        } else {
            known.hasState = std::get<OwnStateProblem>(state) == OwnStateProblem::Unreadable;
        }
        return known;
    }
    const fs::path path = pathOfFile(id);
    auto file = readTargetFile(path);
    if (const auto *code = std::get_if<IssueCode>(&file)) {
        return FileProblem{.code = *code, .file = path};
    }
    known.bytes = std::move(std::get<TargetFile>(file).bytes);
    known.values = std::move(std::get<TargetFile>(file).tree);
    return known;
}

bool TargetStore::isKnown(const std::map<FileId, Known> &files, const FileId &id,
                          const std::optional<std::string> &bytes)
{
    const auto found = files.find(id);
    return found != files.end() ? found->second.bytes == bytes : !bytes.has_value();
}

OutsideChanges TargetStore::readChanged(std::span<const ValueChange> unsaved)
{
    OutsideChanges found;
    if (!m_loaded) {
        std::map<FileId, Known> before = std::exchange(m_files, {});
        if (load().has_value()) {
            m_files = std::move(before);
            return found;
        }
        for (const auto &[id, known] : m_files) {
            if (!m_groups[id.group].state.has_value() && !isKnown(before, id, known.bytes)) {
                found.read.push_back(pathOfFile(id));
            }
        }
        for (const auto &[id, known] : before) {
            if (known.bytes.has_value() && !m_files.contains(id)) {
                found.read.push_back(pathOfFile(id));
            }
        }
        return found;
    }

    std::set<FileId> edited;
    for (const ValueChange &change : unsaved) {
        if (auto id = fileOf(change.option, change.monitor)) {
            edited.insert(*std::move(id));
        }
    }
    std::map<FileId, Known> changed;
    std::vector<std::string> unsupported;
    for (std::size_t group = 0; group < m_groups.size(); ++group) {
        if (auto problem = readChangedIn(group, edited, changed, unsupported, found)) {
            // Nothing of the others either, so that the next one tells everything that changed.
            m_problem = std::move(problem);
            m_loaded = false;
            return {};
        }
    }
    changed.merge(m_files); // which keeps the new ones
    m_files = std::move(changed);
    m_unsupported = std::move(unsupported);
    findReadOnly();
    return found;
}

std::optional<FileProblem> TargetStore::readChangedIn(std::size_t group,
                                                      const std::set<FileId> &edited,
                                                      std::map<FileId, Known> &changed,
                                                      std::vector<std::string> &unsupported,
                                                      OutsideChanges &found) const
{
    auto there = findFiles(group, unsupported);
    if (auto *problem = std::get_if<FileProblem>(&there)) {
        return std::move(*problem);
    }
    if (m_groups[group].state.has_value()) {
        return std::nullopt;
    }
    const auto &ids = std::get<std::vector<FileId>>(there);
    std::set<FileId> all(ids.begin(), ids.end());
    for (const auto &[id, known] : m_files) {
        if (id.group == group) {
            all.insert(id); // it may be gone
        }
    }
    for (const FileId &id : all) {
        auto now = read(id);
        auto *known = std::get_if<Known>(&now);
        if (known != nullptr && isKnown(m_files, id, known->bytes)) {
            continue;
        }
        if (edited.contains(id)) {
            found.waiting.push_back(pathOfFile(id));
        } else if (known == nullptr) {
            return std::move(std::get<FileProblem>(now));
        } else {
            changed.insert_or_assign(id, std::move(*known));
            found.read.push_back(pathOfFile(id));
        }
    }
    return std::nullopt;
}

std::vector<GeneratedFile> TargetStore::generatedFiles() const
{
    using State = GeneratedFile::State;
    std::vector<GeneratedFile> files;
    for (const auto &[id, known] : m_files) {
        const Group &group = m_groups[id.group];
        if (!group.state.has_value()) {
            continue;
        }
        GeneratedFile file{.path = pathOfFile(id), .state = State::Unreadable, .text = {}};
        auto now = json::readFile(file.path, configFileLimits.maxBytes);
        if (auto *text = std::get_if<std::string>(&now)) {
            const bool same = known.hasState && textHashOf(*text) == known.textHash;
            file.state = same ? State::Written : State::Changed;
            file.text = std::move(*text);
        } else if (std::get<json::ReadError>(now).code == json::ReadErrorCode::NotFound) {
            file.state = State::Missing;
        }
        const FileValues written = readValues(m_schema, m_module.info().locations, group.pathRoot,
                                              known.values, id.monitor);
        file.sensitive =
            std::ranges::any_of(written.values, [this](const schema::SavedValue &value) {
                return m_schema.catalog.options[value.option].sensitive;
            });
        files.push_back(std::move(file));
    }
    return files;
}

std::vector<fs::path> TargetStore::placesToWatch() const
{
    std::vector<fs::path> places;
    for (const Group &group : m_groups) {
        places.push_back(group.file.path);
        if (group.file.fileName.empty()) {
            continue;
        }
        // Also the folder of a monitor that has no file yet.
        std::error_code error;
        for (fs::directory_iterator entry(group.file.path, error);
             !error && entry != fs::directory_iterator(); entry.increment(error)) {
            if (auto file = pathOf(group.file, entry->path().filename().string())) {
                places.push_back(*std::move(file));
            }
        }
    }
    return places;
}

TargetValues TargetStore::values() const
{
    TargetValues result;
    if (!m_loaded) {
        return result;
    }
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

std::vector<schema::SavedValue> TargetStore::valuesIn(const FileId &id) const
{
    const auto known = m_files.find(id);
    if (known == m_files.end()) {
        return {};
    }
    return readValues(m_schema, m_module.info().locations, m_groups[id.group].pathRoot,
                      known->second.values, id.monitor)
        .values;
}

void TargetStore::addChanged(StoreResult &result, const FileId &id,
                             const std::vector<schema::SavedValue> &before) const
{
    for (const std::size_t option : differences(before, valuesIn(id))) {
        result.changed.push_back({.option = option, .file = pathForModule(id)});
    }
}

// ---- saving ------------------------------------------------------------------------------------

TargetStore::Changed TargetStore::change(std::span<const ValueChange> changes) const
{
    Changed result;
    // Each change goes to one file.
    std::map<FileId, std::vector<ValueChange>> byFile;
    for (const ValueChange &change : changes) {
        if (auto id = fileOf(change.option, change.monitor)) {
            byFile[*std::move(id)].push_back(change);
        } else {
            result.issues.push_back({
                .code = IssueCode::NotInScope,
                .path = {},
                .optionId = m_schema.catalog.options[change.option].id,
            });
        }
    }

    for (const auto &[id, own] : byFile) {
        const auto known = m_files.find(id);
        const json::Value none = emptyObject();
        const json::Value &before = known != m_files.end() ? known->second.values : none;
        auto made = changeValues(m_schema, m_module.info().locations, m_groups[id.group].pathRoot,
                                 before, id.monitor, own);
        if (auto *refused = std::get_if<std::vector<Issue>>(&made)) {
            std::ranges::move(*refused, std::back_inserter(result.issues));
            continue;
        }
        auto &after = std::get<json::Value>(made);
        if (after == before) {
            continue;
        }
        if (m_groups[id.group].state.has_value()) {
            addWrongParts(result.issues, m_schema.catalog, own);
        }
        result.files.push_back({.id = id, .values = std::move(after), .limit = {}});
        for (const ValueChange &change : own) {
            result.options.insert(change.option);
        }
    }
    return result;
}

StoreResult TargetStore::save(std::span<const ValueChange> changes)
{
    if (!m_loaded) {
        return failed(IssueCode::TargetNotReady);
    }
    Changed changed = change(changes);
    if (!changed.issues.empty()) {
        StoreResult result;
        result.issues = std::move(changed.issues);
        return result;
    }
    StoreResult result = write(std::move(changed.files), BackupReason::Save);
    if (result.outcome == StoreOutcome::Done) {
        addApply(result, m_schema.catalog, {changed.options.begin(), changed.options.end()});
    }
    return result;
}

std::variant<std::vector<StoredValue>, std::vector<Issue>>
TargetStore::valuesToTry(std::span<const ValueChange> changes) const
{
    const auto isTried = [this](std::size_t option) {
        return m_schema.catalog.options[option].tryFirst;
    };
    std::vector<ValueChange> own;
    std::ranges::copy_if(changes, std::back_inserter(own),
                         [&isTried](const ValueChange &change) { return isTried(change.option); });
    const Changed changed = change(own);
    if (!changed.issues.empty()) {
        return changed.issues;
    }
    std::vector<StoredValue> result;
    for (const NewFile &file : changed.files) {
        RenderedValues made =
            valuesToRender(m_schema, m_module.info().locations, m_version,
                           m_groups[file.id.group].pathRoot, file.values, file.id.monitor);
        for (std::size_t i = 0; i < made.values.size(); ++i) {
            if (isTried(made.options[i])) {
                result.push_back(std::move(made.values[i]));
            }
        }
    }
    return result;
}

std::vector<std::optional<TargetStore::ItemPlace>>
TargetStore::itemsAt(std::span<const std::size_t> lines) const
{
    std::vector<std::optional<ItemPlace>> places(lines.size());
    if (lines.empty()) {
        return places;
    }
    for (const auto &[id, known] : m_files) {
        const Group &group = m_groups[id.group];
        if (!group.state.has_value() || !id.monitor.empty()) {
            continue;
        }
        const RenderedValues made = valuesToRender(m_schema, m_module.info().locations, m_version,
                                                   group.pathRoot, known.values, id.monitor);
        const auto found = m_module.itemsAt(pathForModule(id), made.values, lines);
        for (std::size_t i = 0; i < places.size(); ++i) {
            if (const auto &item = found.at(i)) {
                places[i] = {.option = made.options.at(item->value), .item = item->item};
            }
        }
    }
    return places;
}

// ---- commands ----------------------------------------------------------------------------------

std::vector<WrittenCommand> TargetStore::commandsWith(const FileId &id,
                                                      const json::Value &values) const
{
    const Group &group = m_groups[id.group];
    if (!group.state.has_value()) {
        return {}; // a command is only ever in a file of HyprConfig (schema-format.md §5.3)
    }
    return writtenCommands(m_module, pathForModule(id),
                           valuesToRender(m_schema, m_module.info().locations, m_version,
                                          group.pathRoot, values, id.monitor),
                           m_schema.catalog);
}

std::vector<ChosenCommand> TargetStore::commandsNow(const FileId &id) const
{
    const auto known = m_files.find(id);
    if (known == m_files.end()) {
        return {};
    }
    std::vector<WrittenCommand> commands = commandsWith(id, known->second.values);
    if (commands.empty()) {
        return {};
    }
    const auto now = json::readFile(pathOfFile(id), configFileLimits.maxBytes);
    const auto *text = std::get_if<std::string>(&now);
    const bool isOurs =
        known->second.hasState && text != nullptr && textHashOf(*text) == known->second.textHash;
    return isOurs ? commandsAlsoIn(*text, std::move(commands)) : std::vector<ChosenCommand>();
}

std::vector<ChosenCommand> TargetStore::unconfirmedIn(const FileId &id,
                                                      const json::Value &values) const
{
    std::vector<ChosenCommand> unconfirmed;
    std::vector<WrittenCommand> commands = commandsWith(id, values);
    if (commands.empty()) {
        return unconfirmed;
    }
    std::vector<ChosenCommand> seen = commandsNow(id);
    seen.insert(seen.end(), m_confirmed.begin(), m_confirmed.end());
    for (WrittenCommand &one : commands) {
        if (std::ranges::none_of(
                seen, [&one](const ChosenCommand &other) { return other.covers(one.command); })) {
            seen.push_back(one.command);
            unconfirmed.push_back(std::move(one.command));
        }
    }
    return unconfirmed;
}

std::vector<ChosenCommand>
TargetStore::commandsToConfirm(std::span<const ValueChange> changes) const
{
    std::vector<ChosenCommand> all;
    const auto add = [this, &all](const FileId &id, const json::Value &values) {
        std::ranges::move(unconfirmedIn(id, values), std::back_inserter(all));
    };
    if (changes.empty()) {
        for (const auto &[id, known] : m_files) {
            add(id, known.values);
        }
        return all;
    }
    for (const NewFile &file : change(changes).files) {
        add(file.id, file.values);
    }
    return all;
}

std::optional<std::string> TargetStore::textOf(const FileId &id, const json::Value &values) const
{
    const Group &group = m_groups[id.group];
    if (!group.state.has_value()) {
        return json::write(values, configFileLimits);
    }
    return m_module.render(pathForModule(id),
                           valuesToRender(m_schema, m_module.info().locations, m_version,
                                          group.pathRoot, values, id.monitor)
                               .values);
}

std::optional<StoreResult> TargetStore::refuseWrite(const FileId &id) const
{
    if (isLink(pathOfState(id))) {
        return failed(IssueCode::WriteFailed, pathOfState(id));
    }
    if (!canReplaceFile(pathOfFile(id))) {
        return failed(IssueCode::FileReadOnly, pathOfFile(id));
    }
    return std::nullopt;
}

std::optional<StoreResult> TargetStore::check(const FileId &id, FileChange &change)
{
    const fs::path path = pathOfFile(id);
    const auto found = m_files.find(id);
    const Known none{.bytes = {}, .textHash = {}, .values = {}};
    const Known &known = found != m_files.end() ? found->second : none;

    if (auto refused = refuseWrite(id)) {
        return refused;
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
    if (!same) {
        std::string version = versionOf(path, text);
        const auto accepted = m_accepted.find(id);
        if (accepted == m_accepted.end() || accepted->second != version) {
            m_asked.insert_or_assign(id, std::move(version));
            return ended(StoreOutcome::NeedsConfirmation, IssueCode::OwnFileChanged, path);
        }
    }
    change = missing ? FileChange::Created : FileChange::Replaced;
    return std::nullopt;
}

std::optional<StoreResult> TargetStore::checkAll(Plan &plan)
{
    m_asked.clear();
    std::optional<StoreResult> worst;
    for (WrittenFile &file : plan.files) {
        const FileId id{.group = m_groupOf[file.location], .monitor = file.monitor};
        auto refused = check(id, file.change);
        if (refused.has_value() && (!worst.has_value() || refused->outcome > worst->outcome)) {
            worst = std::move(refused);
        }
    }
    if (worst.has_value() && worst->outcome != StoreOutcome::NeedsConfirmation) {
        m_asked.clear(); // the user is told about something else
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
                .limit = {},
            });
        } else {
            known.bytes = *text;
        }
        plan.outputs.push_back({
            .path = path,
            .bytes = std::move(*text),
            .permissions = {},
            .limit = isThere(path) ? std::nullopt : file.limit,
        });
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
            writeFileAtomically(output.path, output.bytes, output.permissions, output.limit)) {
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

void TargetStore::acceptChangedOwnFile()
{
    // On top of an earlier yes: the last save does not ask again about a file that has one.
    for (const auto &[id, version] : m_asked) {
        m_accepted.insert_or_assign(id, version);
    }
}

StoreResult TargetStore::write(std::vector<NewFile> files, BackupReason reason)
{
    StoreResult result;
    result.outcome = StoreOutcome::Done;
    for (const NewFile &file : files) {
        for (const ChosenCommand &one : unconfirmedIn(file.id, file.values)) {
            result.outcome = StoreOutcome::Failed;
            result.issues.push_back({
                .code = IssueCode::CommandNotConfirmed,
                .path = {one.item},
                .optionId = m_schema.catalog.options[one.option].id,
            });
        }
    }
    if (result.outcome == StoreOutcome::Failed) {
        return result;
    }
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
            const std::vector<schema::SavedValue> before = valuesIn(id);
            const auto file = m_files.insert_or_assign(std::move(id), std::move(known)).first;
            addChanged(result, file->first, before);
        }
        findReadOnly();
        m_asked.clear();
        m_accepted.clear();
        m_confirmed.clear(); // the file has them now
        result.backupId = std::move(backup.id);
        result.report.files = std::move(plan.files);
    }
    result.report.newFolders = m_newFolders;
    return result;
}

// ---- migrations --------------------------------------------------------------------------------

std::vector<FileTree> TargetStore::trees() const
{
    std::vector<FileTree> trees;
    trees.reserve(m_files.size());
    for (const auto &[id, known] : m_files) {
        trees.push_back({
            .pathRoot = m_groups[id.group].pathRoot,
            .monitor = id.monitor,
            .tree = known.values.clone(),
        });
    }
    return trees;
}

TargetStore::FileId TargetStore::fileOf(std::string_view pathRoot, std::string monitor) const
{
    // Every path root of the module's locations has a group.
    const auto group = std::ranges::find(m_groups, pathRoot, &Group::pathRoot);
    return {
        .group = static_cast<std::size_t>(group - m_groups.begin()),
        .monitor = std::move(monitor),
    };
}

std::optional<std::size_t> TargetStore::optionOf(const schema::Place &place) const
{
    const auto isIn = [this, &place](const std::optional<schema::Place> &bound) {
        if (!bound.has_value() || m_groupOf[bound->location] != m_groupOf[place.location] ||
            bound->path.size() > place.path.size()) {
            return false;
        }
        for (std::size_t i = 0; i < bound->path.size(); ++i) {
            if (bound->monitorAt != i && bound->path[i] != place.path[i]) {
                return false;
            }
        }
        return true;
    };
    for (std::size_t i = 0; i < m_schema.bindings.size(); ++i) {
        if (isIn(m_schema.bindings[i].global) || isIn(m_schema.bindings[i].monitor)) {
            return i;
        }
    }
    return std::nullopt;
}

std::vector<PendingMigration>
TargetStore::migrations(std::span<const schema::SchemaFile> schemas) const
{
    std::vector<PendingMigration> pending;
    // Most targets have none, and then there is nothing to look for in the files.
    const auto hasSome = [](const schema::SchemaFile &one) { return !one.migrations.empty(); };
    if (!m_loaded || std::ranges::none_of(schemas, hasSome)) {
        return pending;
    }
    const schema::Locations &locations = m_module.info().locations;
    const std::vector<FileTree> files = trees();
    for (const FoundMigration &found : findMigrations(schemas, locations, m_version, files)) {
        const schema::Migration &migration = schemas[found.schema].migrations[found.migration];
        std::set<fs::path> paths;
        for (const std::size_t file : found.files) {
            paths.insert(pathOfFile(fileOf(files[file].pathRoot, files[file].monitor)));
            if (migration.to.has_value()) {
                paths.insert(pathOfFile({
                    .group = m_groupOf[migration.to->location],
                    .monitor = files[file].monitor,
                }));
            }
        }
        const bool removes = migration.op == schema::Migration::Op::Remove;
        pending.push_back({
            .schema = found.schema,
            .migration = found.migration,
            .files = {paths.begin(), paths.end()},
            .option = removes ? std::nullopt : optionOf(migration.to.value_or(migration.from)),
            .conflict = !found.conflicts.empty(),
            .deletesCommand = deletesCommand(schemas, locations, files, found),
        });
    }
    return pending;
}

StoreResult TargetStore::migrate(std::span<const schema::SchemaFile> schemas,
                                 std::span<const MigrationAnswer> answers)
{
    if (!m_loaded) {
        return failed(IssueCode::TargetNotReady);
    }
    const schema::Locations &locations = m_module.info().locations;
    const std::vector<FileTree> before = trees();
    const std::vector<FoundMigration> found = findMigrations(schemas, locations, m_version, before);
    std::vector<ChosenMigration> chosen;
    for (const MigrationAnswer &answer : answers) {
        const auto one = std::ranges::find_if(found, [&](const FoundMigration &migration) {
            return schemas[migration.schema].migrations[migration.migration].id == answer.id;
        });
        if (one == found.end()) {
            return failed(IssueCode::NoSuchMigration);
        }
        chosen.push_back({
            .found = static_cast<std::size_t>(one - found.begin()),
            .choice = answer.choice,
        });
    }
    auto changed = applyMigrations(schemas, locations, m_version, before, chosen);
    if (const auto *code = std::get_if<IssueCode>(&changed)) {
        return failed(*code);
    }

    std::vector<NewFile> files;
    fs::perms shared = fs::perms::all;
    for (FileTree &file : std::get<std::vector<FileTree>>(changed)) {
        files.push_back({
            .id = fileOf(file.pathRoot, std::move(file.monitor)),
            .values = std::move(file.tree),
            .limit = {},
        });
        std::error_code error;
        const fs::file_status status = fs::status(pathOfFile(files.back().id), error);
        if (fs::exists(status)) {
            shared &= status.permissions();
        }
    }
    for (NewFile &file : files) {
        file.limit = shared | kPrivateFile;
    }
    const TargetValues old = values();
    StoreResult result = write(std::move(files), BackupReason::Migrate);
    if (result.outcome == StoreOutcome::Done) {
        addApply(result, m_schema.catalog, differences(old.values, values().values));
    }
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
        std::vector<schema::SavedValue> before;
    };
    std::vector<fs::path> ours; // the store refuses a backup that names anything else
    std::vector<Restored> files;
    std::vector<FileInstead> instead;
    for (const BackupFile &file : backup->files) {
        const auto found = fileAt(file.path);
        if (!found.has_value()) {
            continue;
        }
        if (auto refused = refuseWrite(*found)) {
            return std::move(*refused);
        }
        ours.push_back(file.path);
        if (pathOfState(*found) == file.path) {
            continue;
        }
        files.push_back({.id = *found, .existed = isThere(file.path), .before = valuesIn(*found)});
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
    m_asked.clear();
    m_accepted.clear();
    m_confirmed.clear();
    load();
    addApply(result, m_schema.catalog, differences(before.values, values().values));
    for (const Restored &file : files) {
        addChanged(result, file.id, file.before);
    }
    return result;
}

} // namespace hyprconfig::core
