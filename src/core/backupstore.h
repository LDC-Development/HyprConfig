#pragma once

#include "core/issue.h"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// Timestamped backups of the files a target writes, and undo (ui-bridge §8.3). The design and the
// reasons behind it are in docs/backups.md.
//
// One BackupStore holds the backups of one target, in one folder:
//
//   $XDG_STATE_HOME/hyprconfig/backups/<target>/      (0700)
//     20261219T183005.123Z/                           (0700) one backup; the name is its id
//       manifest.json                                 when, why, and which files
//       0-shell.json                                  copy of the first file, same permissions
//       1-shell.json                                  ...
//
// A backup is built in a hidden folder and renamed into place only when complete, so a crash
// never leaves half a backup in the list.
namespace hyprconfig::core {

// The operation that made a backup (ui-bridge §8.3, Backup.reason).
enum class BackupReason : std::uint8_t
{
    Save,
    Restore,
    Migrate,
};

struct BackupFile
{
    // The absolute path the file had when it was backed up.
    std::filesystem::path path;
    // False when there was no file at `path`: restoring the backup removes the file again.
    bool existed = false;
};

struct BackupInfo
{
    std::string id;
    std::chrono::system_clock::time_point time;
    BackupReason reason = BackupReason::Save;
    std::vector<BackupFile> files;
};

struct BackupResult
{
    // The backup made by the call. Empty when none was made.
    std::string id;
    std::optional<IssueCode> error;
    // restore() only: a write failed (WriteFailed), and putting back the files it had already
    // changed failed too, so they are partly restored. The bridge has to say so.
    bool rollbackFailed = false;
    // restore() and putBack() only: the folders they had to create, the outermost first. They stay,
    // also after an error.
    std::vector<std::filesystem::path> newFolders;

    [[nodiscard]] bool ok() const { return !error.has_value(); }
};

// What restore() writes to a file in place of what the backup has.
struct FileInstead
{
    std::filesystem::path path;
    std::string bytes;
    // For a file that is not there; empty for the usual ones of a new file.
    std::optional<std::filesystem::perms> permissions;
};

// How many of the newest backups a store keeps. On top of these it always keeps, for each file,
// the first backup that has it: the file as it was before HyprConfig first wrote it.
inline constexpr std::size_t kDefaultBackupsKept = 50;

// The largest file a backup copies. Config files are far smaller.
inline constexpr std::size_t kMaxBackupFileBytes = std::size_t{16} * 1024 * 1024;

// The backup folder of a target: $XDG_STATE_HOME/hyprconfig/backups/<target>, or
// $HOME/.local/state/hyprconfig/backups/<target> when XDG_STATE_HOME is unset or not absolute.
// `target` is a fixed module name such as "caelestia": 1 to 32 characters from [a-z0-9_-],
// starting with a letter or digit. Nothing when the name is not one, or HOME is not absolute.
[[nodiscard]] std::optional<std::filesystem::path> defaultBackupDir(std::string_view target);

class BackupStore
{
  public:
    using Clock = std::function<std::chrono::system_clock::time_point()>;

    // `dir` is the target's backup folder, created on the first backup. `keep` is at least 1.
    // `clock` gives the time of each backup; empty means the system clock. Tests pass their own.
    explicit BackupStore(std::filesystem::path dir, std::size_t keep = kDefaultBackupsKept,
                         Clock clock = {});

    [[nodiscard]] const std::filesystem::path &dir() const { return dir_; }

    // Backs up `files`, the absolute paths a save is about to write. A path with no file is
    // recorded as missing. Symbolic links are followed. Older backups all stay: once the files are
    // written, prune() removes those that are too many. Error: BackupFailed (a path that is not
    // absolute or not UTF-8, a file that cannot be read, is not a regular file or is larger than
    // kMaxBackupFileBytes, or the backup cannot be written). On error nothing is left behind.
    [[nodiscard]] BackupResult create(std::span<const std::filesystem::path> files,
                                      BackupReason reason);

    // Removes the backups beyond the newest ones to keep, but for the first one of each file. Call
    // it only after the save that made the last backup worked. A failed one may not cost the user a
    // backup.
    void prune() const;

    // Every complete backup, newest first. Anything else in the folder is ignored.
    [[nodiscard]] std::vector<BackupInfo> list() const;

    // Undo (ui-bridge §8.3): first backs up the files as they are now (reason Restore), then
    // writes the backup's files back and removes the files that did not exist. `targetFiles`
    // are the paths the target owns; a backup that names any other path is refused, so a
    // changed manifest can never make HyprConfig write elsewhere.
    // The result's id is the Restore backup; restoring it undoes this restore. When everything
    // worked, it ends with prune(), which can remove the backup that was restored.
    // Errors: NoSuchBackup (unknown or broken id, or a path outside targetFiles), ReadFailed (a
    // copy cannot be read), BackupFailed (the Restore backup failed; nothing written),
    // WriteFailed (a file could not be written; the files already changed are put back from the
    // Restore backup, which is then removed, and the result has no id. rollbackFailed says if that
    // failed too; then the backup stays).
    // A file that is there keeps its current permissions; one made again gets the backup's. When
    // its folder is gone, createParentFolders() makes it again.
    //
    // A file in `instead` gets those bytes, whatever the backup has for it. This is for a file that
    // must not go away (docs/contracts/module-interface.md §4): it is replaced in one step, and
    // never missing in between. One that the backup does not name is left alone.
    [[nodiscard]] BackupResult restore(std::string_view id,
                                       std::span<const std::filesystem::path> targetFiles,
                                       std::span<const FileInstead> instead = {});

    // Puts the files of a backup back without making a new backup: for a save whose write
    // failed (ui-bridge §8.1, step 3). Only those at the paths in `written`, which the save had
    // already changed: another program can have changed the others since. Same checks and errors as
    // restore(), minus BackupFailed. The result has no id.
    [[nodiscard]] BackupResult putBack(std::string_view id,
                                       std::span<const std::filesystem::path> targetFiles,
                                       std::span<const std::filesystem::path> written);

    // Removes a backup that nobody needs: that of a failed save or undo whose files were all put
    // back. As the newest one, it would make the next undo change nothing.
    void remove(std::string_view id) const;

  private:
    struct Loaded;

    [[nodiscard]] std::optional<std::string>
    nextId(std::chrono::system_clock::time_point time) const;
    [[nodiscard]] std::optional<IssueCode> load(std::string_view id,
                                                std::span<const std::filesystem::path> targetFiles,
                                                Loaded &out) const;

    std::filesystem::path dir_;
    std::size_t keep_;
    Clock clock_;
};

} // namespace hyprconfig::core
