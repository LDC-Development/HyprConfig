#pragma once

#include "core/issue.h"
#include "core/luawriter.h"
#include "core/schemabindings.h"
#include "core/versiondetect.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <QObject>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// What a module tells the core about its target, and what the core asks of it: the module interface
// contract (docs/contracts/module-interface.md), interface version 1. A "§" below is a section of
// it.
//
// The core reads and writes every file, makes the backups and starts the version check. A module
// describes its target, makes the text of the files that HyprConfig owns, and tells the target
// about a save. What it must never do is in §6.
namespace hyprconfig::core {

// Who else writes a file (§3.1).
enum class FileOwner : std::uint8_t
{
    Target,     // the target's own file, which other programs and the user change too
    HyprConfig, // only HyprConfig, such as `hyprconfig.lua`
};

// The file of a location, or its files when each monitor has one (§3.1). checkModules()
// (core/modulecheck.h) has the rules.
struct LocationFile
{
    // Absolute. With MonitorsIn::Files, the folder that has one folder for each monitor.
    std::filesystem::path path;
    std::string fileName; // only with MonitorsIn::Files: the file inside each monitor's folder
    FileOwner owner = FileOwner::Target;
};

// The path of the file, for `monitor` when each one has a file of its own (§3.2). Then it is
// nothing for a name that does not pass isMonitorName(). Any other file is the same whatever
// `monitor` is.
[[nodiscard]] std::optional<std::filesystem::path> pathOf(const LocationFile &file,
                                                          std::string_view monitor);

// How the core finds the installed version: the arguments of a version::Detector.
struct VersionCheck
{
    version::Kind kind = version::Kind::Hyprland;
    std::filesystem::path program;     // absolute
    std::filesystem::path versionFile; // absolute, or empty for a target without one
};

// What a module says about itself (§2).
struct ModuleInfo
{
    std::string id;   // also the name of its folder in `schemas/`, and of its backups
    std::string name; // shown before the schema is loaded
    VersionCheck versionCheck;
    schema::Locations locations;
    std::vector<LocationFile> files; // one for each of `locations`, in the same order
};

enum class FileChange : std::uint8_t
{
    Created,
    Replaced,
    Deleted,
};

struct WrittenFile
{
    std::filesystem::path path;
    std::size_t location = 0; // index in ModuleInfo::locations; the first of those with this file
    std::string monitor;      // set only when each monitor has a file of its own
    FileChange change = FileChange::Replaced;
};

// What a save, an undo or a migration wrote (§5.1). It holds no value of an option.
struct SaveReport
{
    std::uint64_t number = 0; // a different one for each call
    std::vector<WrittenFile> files;
    // Every folder that the core has created since the app started, also for an earlier save or one
    // that failed.
    std::vector<std::filesystem::path> newFolders;
    bool needsReload = false; // an option that changed has `"x-apply": "reload"`
};

enum class ReloadResult : std::uint8_t
{
    NotNeeded,
    Done,
    Failed,
};

// The answer of a module to a report (§5.2).
struct ApplyResult
{
    std::uint64_t number = 0; // that of the report
    ReloadResult reload = ReloadResult::NotNeeded;
    // The files of the report that the target only reads after it restarts. For a need that comes
    // from the files: the core knows the options with `"x-apply": "restart"` by itself.
    std::vector<std::filesystem::path> needRestart;
    std::vector<IssueCode> notices; // they replace those of the answer before
};

// A module lives in the GUI thread, like the bridge, so none of these functions waits for a program
// or takes long. None throws.
class Module : public QObject
{
    Q_OBJECT

  public:
    using QObject::QObject;
    Module(const Module &) = delete;
    Module &operator=(const Module &) = delete;
    Module(Module &&) = delete;
    Module &operator=(Module &&) = delete;
    ~Module() override;

    // Always the same while the module exists.
    [[nodiscard]] virtual const ModuleInfo &info() const = 0;

    // The whole text of the file at `path`, one that HyprConfig owns, with these values (§4). It
    // depends only on its arguments, and without values it is a file that the target can load.
    // Text that comes from the values goes through the core's writers (core/luawriter.h).
    //
    // Nothing when there is no such text, and then the core writes nothing. The core has checked
    // the values, so that is a mistake in the app. A module without such files does not implement
    // this.
    [[nodiscard]] virtual std::optional<std::string>
    render(const std::filesystem::path &path, std::span<const StoredValue> values) const;

    // Tells the target what was written, when it needs that. The answer is one applied(), later
    // and never from in here. Only ModuleCall (core/modulecall.h) calls this.
    virtual void apply(const SaveReport &report) = 0;

  signals:
    void applied(const hyprconfig::core::ApplyResult &result);
};

} // namespace hyprconfig::core
