#pragma once

#include "core/issue.h"
#include "core/json.h"
#include "core/optionvalues.h"
#include "core/schemabindings.h"
#include "core/schemaloader.h"

#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

// Reading the JSON files a target owns: which of its options they set, and for which monitors
// (docs/contracts/schema-format.md §7, §9 and §12).
//
// Only reading: nothing here creates, changes or locks a file. Which files there are is up to the
// caller; a file that HyprConfig owns is never read back (§12).
namespace hyprconfig::core {

// What the app accepts of a config file. A real one is far below both. A file past them is not
// read, so it is not written either.
inline constexpr json::Limits configFileLimits{
    .maxBytes = std::size_t{2} * 1024 * 1024,
    .maxDepth = json::maxDepthCeiling,
};

struct TargetFile
{
    // The file as it was read, to notice later that another program changed it (§12, rule 8).
    // Nothing when there is no file.
    std::optional<std::string> bytes;
    json::Value tree; // always an object, empty when there is no file
};

// Reads the file at `path`. That it does not exist is normal: then nothing is set there.
//
// Errors: ReadFailed, also for something that is not a regular file; FileTooLarge; and ParseFailed
// for a file that is not strict JSON (core/json.h), such as one with a repeated key, or that holds
// something other than an object.
[[nodiscard]] std::variant<TargetFile, IssueCode> readTargetFile(const std::filesystem::path &path);

// The monitors of a location that has one file for each (MonitorsIn::Files).
struct MonitorFiles
{
    std::vector<std::string> monitors; // sorted; each passes isMonitorName()
    // Folders whose name is not one (§13, rule 3), sorted: their files are left alone. A name from
    // the disk, so it can hold anything, also bytes that are not UTF-8.
    std::vector<std::string> unsupported;
};

// Finds them in `folder`: every folder in it that holds a `fileName`, a plain file name. Links are
// followed. No folder means no monitors. The error is ReadFailed.
[[nodiscard]] std::variant<MonitorFiles, IssueCode>
findMonitorFiles(const std::filesystem::path &folder, std::string_view fileName);

// What one file sets.
struct FileValues
{
    // In the order of Catalog::options; the monitors of an option in the order of the file. Valid
    // or not, with the colors in HyprConfig's form (core/storedcolor.h).
    std::vector<schema::SavedValue> values;
    // The keys that should name a monitor and are no monitor's name, sorted. Only for a location
    // that keeps its monitors in keys. Like MonitorFiles::unsupported.
    std::vector<std::string> unsupportedMonitors;
};

// Reads the options that `tree` sets. `tree` is the file of the locations whose path root is
// `pathRoot`, and `monitor` the monitor it is for: empty, unless the locations have one file for
// each monitor. Such a file sets only options with the monitor scope; any other key in it is
// ignored, like one the schema does not know.
//
// `locations` are those `schema` was loaded with.
[[nodiscard]] FileValues readValues(const schema::SchemaFile &schema,
                                    const schema::Locations &locations, std::string_view pathRoot,
                                    const json::Value &tree, std::string_view monitor);

} // namespace hyprconfig::core
