#pragma once

#include <filesystem>
#include <optional>
#include <string_view>

// Writing a whole file so that it is never left half-written (ui-bridge §8.1, step 3).
namespace hyprconfig::core {

// Replaces the file at `path` with `bytes`. The bytes go to a temporary file in the same folder,
// are flushed to disk, and the temporary file is then renamed over `path` (QSaveFile). A reader,
// a crash or a full disk sees either the old file or the new one, never a mix.
//
// - A symbolic link at `path` is followed: the file it points to is replaced and the link stays.
// - An existing file keeps its permissions. A new file gets the usual 0666 minus the umask.
// - `permissions`, when given, replaces both: only the nine rwx bits are used.
// - The folder must exist; it is never created here.
//
// Returns false when anything fails; the file at `path` is then unchanged. Never throws (apart
// from std::bad_alloc).
[[nodiscard]] bool writeFileAtomically(const std::filesystem::path &path, std::string_view bytes,
                                       std::optional<std::filesystem::perms> permissions = {});

} // namespace hyprconfig::core
