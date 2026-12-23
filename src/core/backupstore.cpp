#include "core/backupstore.h"

#include "core/atomicfile.h"
#include "core/json.h"

#include <algorithm>
#include <charconv>
#include <QByteArray>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QString>
#include <QtEnvironmentVariables>
#include <QUtf8StringView>
#include <set>
#include <system_error>
#include <utility>
#include <variant>

namespace hyprconfig::core {

namespace fs = std::filesystem;
using std::chrono::system_clock;

namespace {

constexpr std::string_view kManifestName = "manifest.json";
constexpr std::string_view kTempPrefix = ".tmp-";
constexpr std::int64_t kManifestFormat = 1;
constexpr json::Limits kManifestLimits{.maxBytes = std::size_t{1024} * 1024, .maxDepth = 8};
constexpr fs::perms kPrivateDir = fs::perms::owner_all;
constexpr fs::perms kPrivateFile = fs::perms::owner_read | fs::perms::owner_write;
constexpr fs::perms kModeBits =
    fs::perms::mask & ~(fs::perms::set_uid | fs::perms::set_gid | fs::perms::sticky_bit);

// ---- ids ---------------------------------------------------------------------------------------

// An id is the UTC time of the backup, "YYYYMMDDTHHMMSS.mmmZ", and "-N" (N >= 2) when an earlier
// backup already had that time. Ids sort in the order the backups were made (nextId()).
constexpr std::size_t kIdBaseLength = 20;
constexpr unsigned kMaxIdSuffix = 999'999'999; // nine digits

struct IdKey
{
    std::string base;
    unsigned suffix = 1; // 1: no suffix

    friend auto operator<=>(const IdKey &, const IdKey &) = default;
};

bool isDigit(char c)
{
    return c >= '0' && c <= '9';
}

std::optional<IdKey> parseId(std::string_view id)
{
    if (id.size() < kIdBaseLength) {
        return std::nullopt;
    }
    for (std::size_t i = 0; i < kIdBaseLength; ++i) {
        bool ok = false;
        switch (i) {
        case 8:
            ok = id[i] == 'T';
            break;
        case 15:
            ok = id[i] == '.';
            break;
        case 19:
            ok = id[i] == 'Z';
            break;
        default:
            ok = isDigit(id[i]);
        }
        if (!ok) {
            return std::nullopt;
        }
    }
    IdKey key{.base = std::string(id.substr(0, kIdBaseLength)), .suffix = 1};
    if (id.size() == kIdBaseLength) {
        return key;
    }
    const std::string_view rest = id.substr(kIdBaseLength);
    const std::string_view digits = rest.substr(1);
    if (rest.front() != '-' || digits.empty() || digits.size() > 9 || digits.front() == '0' ||
        !std::ranges::all_of(digits, isDigit)) {
        return std::nullopt;
    }
    unsigned suffix = 0;
    std::from_chars(digits.data(), digits.data() + digits.size(), suffix);
    if (suffix < 2) {
        return std::nullopt;
    }
    key.suffix = suffix;
    return key;
}

std::string formatId(const IdKey &key)
{
    return key.suffix == 1 ? key.base : key.base + '-' + std::to_string(key.suffix);
}

std::string twoDigits(unsigned value)
{
    return {static_cast<char>('0' + ((value / 10) % 10)), static_cast<char>('0' + (value % 10))};
}

std::string idBase(system_clock::time_point time)
{
    using namespace std::chrono;
    const auto ms = floor<milliseconds>(time);
    const auto day = floor<days>(ms);
    const year_month_day date{day};
    const hh_mm_ss clock{ms - day};

    const int year = std::clamp(static_cast<int>(date.year()), 0, 9999);
    std::string text = std::to_string(year);
    text.insert(0, 4 - text.size(), '0');
    text += twoDigits(static_cast<unsigned>(date.month()));
    text += twoDigits(static_cast<unsigned>(date.day()));
    text += 'T';
    text += twoDigits(static_cast<unsigned>(clock.hours().count()));
    text += twoDigits(static_cast<unsigned>(clock.minutes().count()));
    text += twoDigits(static_cast<unsigned>(clock.seconds().count()));
    text += '.';
    const auto millis = static_cast<unsigned>(clock.subseconds().count());
    text += static_cast<char>('0' + (millis / 100));
    text += twoDigits(millis % 100);
    text += 'Z';
    return text;
}

// ---- manifest ----------------------------------------------------------------------------------

std::string_view reasonName(BackupReason reason)
{
    switch (reason) {
    case BackupReason::Save:
        return "Save";
    case BackupReason::Restore:
        return "Restore";
    case BackupReason::Migrate:
        return "Migrate";
    }
    return "Save";
}

std::optional<BackupReason> parseReason(std::string_view name)
{
    for (auto reason : {BackupReason::Save, BackupReason::Restore, BackupReason::Migrate}) {
        if (reasonName(reason) == name) {
            return reason;
        }
    }
    return std::nullopt;
}

// The name of the i-th copy inside a backup folder: the index keeps names unique, the file name
// keeps them readable for a person looking into the folder.
std::string copyName(std::size_t index, const fs::path &original)
{
    return std::to_string(index) + '-' + original.filename().string();
}

QString toQString(std::string_view utf8)
{
    return QString::fromUtf8(utf8.data(), static_cast<qsizetype>(utf8.size()));
}

std::string manifestText(system_clock::time_point time, BackupReason reason,
                         const std::vector<BackupFile> &files)
{
    QJsonArray list;
    for (const auto &file : files) {
        list.append(QJsonObject{
            {"path", toQString(file.path.native())},
            {"existed", file.existed},
        });
    }
    const auto ms = std::chrono::floor<std::chrono::milliseconds>(time).time_since_epoch().count();
    const QJsonObject root{
        {"format", static_cast<qint64>(kManifestFormat)},
        {"time", static_cast<qint64>(ms)},
        {"reason", toQString(reasonName(reason))},
        {"files", list},
    };
    return QJsonDocument(root).toJson(QJsonDocument::Indented).toStdString();
}

// A path a backup may name: absolute, already in normal form, valid UTF-8, not a folder name.
bool isGoodFilePath(const fs::path &path)
{
    const std::string &text = path.native();
    return path.is_absolute() && path == path.lexically_normal() && path.has_filename() &&
           QUtf8StringView(text.data(), static_cast<qsizetype>(text.size())).isValidUtf8();
}

std::optional<BackupInfo> readManifest(const fs::path &backupDir, std::string id)
{
    auto read = json::readFile(backupDir / kManifestName, kManifestLimits.maxBytes);
    const auto *text = std::get_if<std::string>(&read);
    if (text == nullptr) {
        return std::nullopt;
    }
    auto parsed = json::parse(*text, kManifestLimits);
    const auto *root = std::get_if<json::Value>(&parsed);
    if (root == nullptr || root->kind() != json::Kind::Object) {
        return std::nullopt;
    }
    const auto *format = root->find("format");
    const auto *time = root->find("time");
    const auto *reason = root->find("reason");
    const auto *files = root->find("files");
    if (format == nullptr || format->integer() != kManifestFormat || time == nullptr ||
        !time->integer() || reason == nullptr || files == nullptr ||
        files->kind() != json::Kind::Array || files->items().empty()) {
        return std::nullopt;
    }
    const auto parsedReason = parseReason(reason->string());
    const auto ms = time->integer();
    if (!parsedReason || !ms) {
        return std::nullopt;
    }

    BackupInfo info{
        .id = std::move(id),
        .time = system_clock::time_point(std::chrono::milliseconds(*ms)),
        .reason = *parsedReason,
        .files = {},
    };
    for (const auto &item : files->items()) {
        const auto *path = item.find("path");
        const auto *existed = item.find("existed");
        if (path == nullptr || path->kind() != json::Kind::String || existed == nullptr ||
            existed->kind() != json::Kind::Boolean) {
            return std::nullopt;
        }
        fs::path filePath{std::string(path->string())};
        if (!isGoodFilePath(filePath) ||
            std::ranges::any_of(info.files,
                                [&](const BackupFile &seen) { return seen.path == filePath; })) {
            return std::nullopt;
        }
        info.files.push_back({.path = std::move(filePath), .existed = existed->boolean()});
    }
    return info;
}

// ---- file system helpers -----------------------------------------------------------------------

bool makePrivateDir(const fs::path &dir)
{
    std::error_code error;
    fs::create_directories(dir, error);
    if (error || !fs::is_directory(fs::symlink_status(dir, error))) {
        return false;
    }
    fs::permissions(dir, kPrivateDir, fs::perm_options::replace, error);
    return !error;
}

// Removes a file found where a backup recorded no file. Only a regular file or a symbolic link
// (the link itself) is removed; anything else is an error.
bool removeFile(const fs::path &path)
{
    std::error_code error;
    const auto status = fs::symlink_status(path, error);
    if (status.type() == fs::file_type::not_found) {
        return true;
    }
    if (error || (!fs::is_regular_file(status) && !fs::is_symlink(status))) {
        return false;
    }
    return fs::remove(path, error) && !error;
}

BackupResult failure(IssueCode error)
{
    return {.id = {}, .error = error, .newFolders = {}};
}

} // namespace

// ---- BackupStore -------------------------------------------------------------------------------

struct BackupStore::Loaded
{
    struct Entry
    {
        BackupFile file;
        std::string bytes;
        std::optional<fs::perms> permissions; // set when the file existed
    };
    std::vector<Entry> entries;
};

std::optional<fs::path> defaultBackupDir(std::string_view target)
{
    const auto goodChar = [](char c) {
        return (c >= 'a' && c <= 'z') || isDigit(c) || c == '_' || c == '-';
    };
    if (target.empty() || target.size() > 32 || target.front() == '_' || target.front() == '-' ||
        !std::ranges::all_of(target, goodChar)) {
        return std::nullopt;
    }

    // The XDG spec says to ignore a relative XDG_STATE_HOME.
    fs::path state{qEnvironmentVariable("XDG_STATE_HOME").toStdString()};
    if (!state.is_absolute()) {
        const fs::path home{qEnvironmentVariable("HOME").toStdString()};
        if (!home.is_absolute()) {
            return std::nullopt;
        }
        state = home / ".local" / "state";
    }
    return (state / "hyprconfig" / "backups" / std::string(target)).lexically_normal();
}

BackupStore::BackupStore(fs::path dir, std::size_t keep, Clock clock)
    : dir_(std::move(dir)), keep_(std::max<std::size_t>(keep, 1)), clock_(std::move(clock))
{
    if (!clock_) {
        clock_ = [] { return system_clock::now(); };
    }
}

std::optional<std::string> BackupStore::nextId(system_clock::time_point time) const
{
    IdKey key{.base = idBase(time), .suffix = 1};
    // Never sort before an existing backup, even when the clock went back: the newest backup is
    // always the one made last.
    std::error_code error;
    for (fs::directory_iterator it(dir_, error), end; !error && it != end; it.increment(error)) {
        const auto existing = parseId(it->path().filename().native());
        if (existing && *existing >= key) {
            if (existing->suffix >= kMaxIdSuffix) {
                return std::nullopt; // only a folder made by hand gets here
            }
            key = {.base = existing->base, .suffix = existing->suffix + 1};
        }
    }
    return formatId(key);
}

BackupResult BackupStore::create(std::span<const fs::path> files, BackupReason reason)
{
    const auto failed = [] { return failure(IssueCode::BackupFailed); };
    if (files.empty()) {
        return failed();
    }

    // Read everything first: a file that cannot be read stops the backup before anything is
    // written.
    Loaded loaded;
    for (const auto &given : files) {
        const fs::path path = given.lexically_normal();
        if (!isGoodFilePath(path)) {
            return failed();
        }
        if (std::ranges::any_of(loaded.entries,
                                [&](const auto &entry) { return entry.file.path == path; })) {
            continue;
        }
        std::error_code error;
        const auto linkStatus = fs::symlink_status(path, error);
        if (linkStatus.type() == fs::file_type::not_found) {
            loaded.entries.push_back(
                {.file = {.path = path, .existed = false}, .bytes = {}, .permissions = {}});
            continue;
        }
        const auto status = fs::status(path, error); // follows a symbolic link
        if (error || !fs::is_regular_file(status)) {
            return failed(); // a folder, a device, a broken link, ...
        }
        auto read = json::readFile(path, kMaxBackupFileBytes);
        auto *bytes = std::get_if<std::string>(&read);
        if (bytes == nullptr) {
            return failed();
        }
        loaded.entries.push_back({
            .file = {.path = path, .existed = true},
            .bytes = std::move(*bytes),
            .permissions = status.permissions() & kModeBits,
        });
    }

    if (!makePrivateDir(dir_)) {
        return failed();
    }
    const auto time = clock_();
    const auto nextName = nextId(time);
    if (!nextName) {
        return failed();
    }
    const std::string &id = *nextName;
    const fs::path temp = dir_ / (std::string(kTempPrefix) + id);
    const auto discard = [&temp] {
        std::error_code ignored;
        fs::remove_all(temp, ignored);
    };
    discard(); // a leftover of a crash with the same name
    std::error_code error;
    if (!fs::create_directory(temp, error) || error) {
        return failed();
    }
    fs::permissions(temp, kPrivateDir, fs::perm_options::replace, error);

    std::vector<BackupFile> recorded;
    for (std::size_t i = 0; i < loaded.entries.size(); ++i) {
        const auto &entry = loaded.entries[i];
        recorded.push_back(entry.file);
        if (entry.file.existed && !writeFileAtomically(temp / copyName(i, entry.file.path),
                                                       entry.bytes, entry.permissions)) {
            discard();
            return failed();
        }
    }
    if (error || !writeFileAtomically(temp / kManifestName, manifestText(time, reason, recorded),
                                      kPrivateFile)) {
        discard();
        return failed();
    }
    fs::rename(temp, dir_ / id, error);
    if (error) {
        discard();
        return failed();
    }

    prune();
    return {.id = id, .error = std::nullopt, .newFolders = {}};
}

std::vector<BackupInfo> BackupStore::list() const
{
    std::vector<std::pair<IdKey, BackupInfo>> found;
    std::error_code error;
    for (fs::directory_iterator it(dir_, error), end; !error && it != end; it.increment(error)) {
        const std::string name = it->path().filename().native();
        const auto key = parseId(name);
        std::error_code statusError;
        if (!key || !fs::is_directory(fs::symlink_status(it->path(), statusError))) {
            continue;
        }
        if (auto info = readManifest(it->path(), name)) {
            found.emplace_back(*key, std::move(*info));
        }
    }
    std::ranges::sort(found,
                      [](const auto &lhs, const auto &rhs) { return lhs.first > rhs.first; });

    std::vector<BackupInfo> result;
    result.reserve(found.size());
    for (auto &entry : found) {
        result.push_back(std::move(entry.second));
    }
    return result;
}

void BackupStore::prune() const
{
    const auto backups = list(); // newest first
    // Past the newest keep_, from the oldest on: keep a backup that has a path no older backup
    // has. It holds that file as it was before HyprConfig first wrote it.
    std::set<fs::path> seen;
    for (std::size_t i = backups.size(); i > keep_; --i) {
        const BackupInfo &backup = backups[i - 1];
        bool holdsAnOriginal = false;
        for (const auto &file : backup.files) {
            if (seen.insert(file.path).second) {
                holdsAnOriginal = true;
            }
        }
        if (!holdsAnOriginal) {
            std::error_code ignored;
            fs::remove_all(dir_ / backup.id, ignored);
        }
    }
}

std::optional<IssueCode> BackupStore::load(std::string_view id,
                                           std::span<const fs::path> targetFiles, Loaded &out) const
{
    // Check the id before building a path from it: it comes from the UI.
    if (!parseId(id)) {
        return IssueCode::NoSuchBackup;
    }
    const fs::path backupDir = dir_ / std::string(id);
    std::error_code error;
    if (!fs::is_directory(fs::symlink_status(backupDir, error))) {
        return IssueCode::NoSuchBackup;
    }
    auto info = readManifest(backupDir, std::string(id));
    if (!info) {
        return IssueCode::NoSuchBackup;
    }
    for (const auto &file : info->files) {
        const bool owned = std::ranges::any_of(
            targetFiles, [&](const auto &p) { return p.lexically_normal() == file.path; });
        if (!owned) {
            return IssueCode::NoSuchBackup;
        }
    }

    out.entries.clear();
    for (std::size_t i = 0; i < info->files.size(); ++i) {
        const auto &file = info->files[i];
        Loaded::Entry entry{.file = file, .bytes = {}, .permissions = {}};
        if (file.existed) {
            const fs::path copy = backupDir / copyName(i, file.path);
            const auto status = fs::symlink_status(copy, error);
            if (error || !fs::is_regular_file(status)) {
                return IssueCode::ReadFailed;
            }
            auto read = json::readFile(copy, kMaxBackupFileBytes);
            auto *bytes = std::get_if<std::string>(&read);
            if (bytes == nullptr) {
                return IssueCode::ReadFailed;
            }
            entry.bytes = std::move(*bytes);
            entry.permissions = status.permissions() & kModeBits;
        }
        out.entries.push_back(std::move(entry));
    }
    return std::nullopt;
}

namespace {

struct Applied
{
    bool ok = true;
    // The paths that were written or removed.
    std::vector<fs::path> changed;
    std::vector<fs::path> newFolders;
};

// Writes the files of a loaded backup back, and removes those it recorded as missing. Goes on
// after a failure, so as many files as possible end up as in the backup. A file that is there
// keeps its current permissions; one that has to be made again gets those from the backup.
// With `only`, just the files at those paths.
Applied applyEntries(const auto &entries,
                     std::optional<std::span<const fs::path>> only = std::nullopt)
{
    Applied result;
    for (const auto &entry : entries) {
        const fs::path &path = entry.file.path;
        if (only.has_value() && std::ranges::find(*only, path) == only->end()) {
            continue;
        }
        bool done = false;
        if (entry.file.existed) {
            std::error_code error;
            const bool there = fs::symlink_status(path, error).type() != fs::file_type::not_found;
            done = (there || createParentFolders(path, result.newFolders)) &&
                   writeFileAtomically(path, entry.bytes, there ? std::nullopt : entry.permissions);
        } else {
            done = removeFile(path);
        }
        if (done) {
            result.changed.push_back(path);
        } else {
            result.ok = false;
        }
    }
    return result;
}

} // namespace

BackupResult BackupStore::putBack(std::string_view id, std::span<const fs::path> targetFiles,
                                  std::span<const fs::path> written)
{
    Loaded loaded;
    if (const auto error = load(id, targetFiles, loaded)) {
        return failure(*error);
    }
    Applied applied = applyEntries(loaded.entries, written);
    BackupResult result{.id = {}, .error = {}, .newFolders = std::move(applied.newFolders)};
    if (!applied.ok) {
        result.error = IssueCode::WriteFailed;
    }
    return result;
}

void BackupStore::remove(std::string_view id) const
{
    if (parseId(id)) {
        std::error_code ignored;
        fs::remove_all(dir_ / std::string(id), ignored);
    }
}

BackupResult BackupStore::restore(std::string_view id, std::span<const fs::path> targetFiles,
                                  std::span<const FileInstead> instead)
{
    Loaded loaded;
    if (const auto error = load(id, targetFiles, loaded)) {
        return failure(*error);
    }

    std::vector<fs::path> paths;
    paths.reserve(loaded.entries.size());
    for (const auto &entry : loaded.entries) {
        paths.push_back(entry.file.path);
    }
    for (auto &entry : loaded.entries) {
        const auto other = std::ranges::find_if(instead, [&entry](const FileInstead &file) {
            return file.path.lexically_normal() == entry.file.path;
        });
        if (other != instead.end()) {
            entry.file.existed = true;
            entry.bytes = other->bytes;
            entry.permissions = other->permissions;
        }
    }
    // The backup's bytes are in memory now, so pruning inside create() cannot take them away.
    auto made = create(paths, BackupReason::Restore);
    if (!made.ok()) {
        return made;
    }
    Applied applied = applyEntries(loaded.entries);
    made.newFolders = std::move(applied.newFolders);
    if (!applied.ok) {
        // Put back the files this restore changed, from the backup it just made.
        Loaded before;
        const bool rolledBack =
            !load(made.id, targetFiles, before) && applyEntries(before.entries, applied.changed).ok;
        made.error = IssueCode::WriteFailed;
        made.rollbackFailed = !rolledBack;
        if (rolledBack) {
            remove(made.id);
            made.id.clear();
        }
    }
    return made;
}

} // namespace hyprconfig::core
