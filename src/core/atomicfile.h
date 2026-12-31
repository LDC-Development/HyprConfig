#pragma once

#include <filesystem>
#include <optional>
#include <string_view>
#include <vector>

// Writing a whole file so that it is never left half-written (ui-bridge §8.1, step 3), and making
// the folder it goes in.
namespace hyprconfig::core {

// Replaces the file at `path` with `bytes`. The bytes go to a temporary file in the same folder,
// are flushed to disk, and the temporary file is then renamed over `path` (QSaveFile). A reader,
// a crash or a full disk sees either the old file or the new one, never a mix.
//
// - A symbolic link at `path` is followed: the file it points to is replaced and the link stays.
// - An existing file keeps its permissions. A new file gets the usual 0666 minus the umask.
// - `permissions`, when given, replaces both: only the nine rwx bits are used.
// - `limit`, when given, takes away from what the file would get every bit that it does not have.
// - The folder must exist: see createParentFolders().
//
// Returns false when anything fails; the file at `path` is then unchanged. Never throws (apart
// from std::bad_alloc).
[[nodiscard]] bool writeFileAtomically(const std::filesystem::path &path, std::string_view bytes,
                                       std::optional<std::filesystem::perms> permissions = {},
                                       std::optional<std::filesystem::perms> limit = {});

// Whether the user may write the file at `path` as writeFileAtomically() does: the file itself, and
// the folder that it is in, both after following links. For a file that does not exist, the folder
// counts where it would be made, or the nearest one above it that exists.
//
// Only about rights: true when something else is wrong, such as a file where the folder should be.
// Writing finds that out. It changes nothing, and the answer can be another one a moment later.
[[nodiscard]] bool canReplaceFile(const std::filesystem::path &path);

// Creates the folder that the file at `path` goes in, and the ones above it that do not exist
// either, with the usual permissions (0777 minus the umask), as Caelestia does.
//
// Each folder it creates is added to `created`, the outermost first, also when a later one fails:
// nothing removes them again. The target may need to know about them, as Caelestia does not watch a
// folder that did not exist when it started.
//
// Returns true when the folder is there afterwards. False when it cannot be created, or something
// that is not a folder is in the way, such as a link that leads nowhere.
[[nodiscard]] bool createParentFolders(const std::filesystem::path &path,
                                       std::vector<std::filesystem::path> &created);

} // namespace hyprconfig::core
