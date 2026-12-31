#pragma once

#include "core/issue.h"
#include "core/json.h"
#include "core/luawriter.h"
#include "core/schemabindings.h"
#include "core/valueschema.h"
#include "core/versiondetect.h"

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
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
    // The options can also be set where HyprConfig does not read, so the module implements
    // askOutside().
    bool hasOutsideConfig = false;
};

// A command that the user can pick instead of typing one (§7). All of it is fixed text in the
// module's own code (CLAUDE.md, "Commands chosen by the user").
struct ReadyCommand
{
    const char *name;    // in English, marked with QT_TRANSLATE_NOOP("ReadyCommand", …)
    const char *command; // as a shell takes it
    // What it needs, or null. It is only offered when all of them are installed.
    std::array<const char *, 3> programs;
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

// Where a line of a file that HyprConfig owns comes from (§4).
struct RenderedItem
{
    std::size_t value = 0; // index in the values that render() got
    std::size_t item = 0;  // index in that value, a list

    friend bool operator==(const RenderedItem &, const RenderedItem &) = default;
};

// How long the answer to an OutsideQuestion may take. Then the core goes on without it, and the
// module stops its programs. Nothing waits for the answer.
inline constexpr std::chrono::seconds kOutsideTimeLimit{30};

// What the core asks about the values that are set outside HyprConfig (§5.3).
struct OutsideQuestion
{
    struct Option
    {
        std::vector<std::string> path; // the keys that lead to the option in the target's config
        // Never null, and only there until askOutside() returns.
        const schema::ValueSchema *schema = nullptr;
        // Its location joins, so nobody can ask whether it is set.
        bool joins = false;
    };

    std::uint64_t number = 0; // a different one for each question
    std::vector<Option> options;
};

// A shortcut that a running program offers, for the format `global-shortcut`.
struct GlobalShortcut
{
    std::string name; // such as `caelestia:launcher`
    std::string description;

    friend bool operator==(const GlobalShortcut &, const GlobalShortcut &) = default;
};

// A connected device that has settings of its own, for the format `input-device`.
struct InputDevice
{
    enum class Kind : std::uint8_t
    {
        Mouse,
        Touchpad,
        Keyboard,
    };

    std::string name; // as the program calls it
    Kind kind = Kind::Mouse;

    friend bool operator==(const InputDevice &, const InputDevice &) = default;
};

// The answer of a module (§5.3).
struct OutsideAnswer
{
    struct Value
    {
        enum class State : std::uint8_t
        {
            Unknown,
            NotSet,
            Set,
            Listed, // only for an option in a location that joins
        };

        State state = State::Unknown;
        // Only with Set and Listed, and then never null. Its colors are in HyprConfig's form. With
        // Listed, all that the program has of these things, HyprConfig's own included: a list of
        // objects with the fields of an item that the program tells.
        std::shared_ptr<const json::Value> value;
    };

    // An error that the program reports for HyprConfig's own file.
    struct Refused
    {
        enum class Why : std::uint8_t
        {
            SetElsewhere, // it already has the same thing from another file, and keeps that one
            Other,
        };

        Why why = Why::Other;
        std::size_t line = 0; // of the file, from 1

        friend bool operator==(const Refused &, const Refused &) = default;
    };

    // The user's file that has to load the one of HyprConfig.
    enum class UserConfig : std::uint8_t
    {
        Own,
        CaelestiaDotfiles,
    };

    std::uint64_t number = 0; // that of the question
    // False when the program did not answer, or may not be using the files as they are now. Then
    // there are no values.
    bool known = false;
    std::vector<Value> values;    // one for each option of the question, in the same order
    std::vector<Refused> refused; // also when `known` is false
    std::vector<InputDevice> inputDevices;
    std::vector<GlobalShortcut> globalShortcuts;
    UserConfig userConfig = UserConfig::Own;
};

// A change to try before any file has it (§5.4).
struct Trial
{
    std::uint64_t number = 0; // a different one for each trial
    // As render() would get them: those of the options with `x-tryFirst`. There may be none.
    std::vector<StoredValue> values;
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

    // Which of these values, and which item of it, each of these lines of that text is for. The
    // first line is 1. Nothing for any other line. It depends only on its arguments. A module
    // without lists does not implement this.
    [[nodiscard]] virtual std::vector<std::optional<RenderedItem>>
    itemsAt(const std::filesystem::path &path, std::span<const StoredValue> values,
            std::span<const std::size_t> lines) const;

    // Whether the program lists this item of HyprConfig's own among its things (§5.3), once it has
    // read the file. `path` is that of the option, one in a location that joins. By default it
    // does.
    [[nodiscard]] virtual bool isListed(std::span<const std::string> path,
                                        const json::Value &item) const;

    // Whether a command that the user chose, in this item of an option, also runs while the screen
    // is locked. Then the user has to know that before it is saved (bridge contract §8.5). By
    // default it does not.
    [[nodiscard]] virtual bool worksOnLockScreen(std::span<const std::string> path,
                                                 const json::Value &item) const;

    // Commands to pick from. By default there are none.
    [[nodiscard]] virtual std::span<const ReadyCommand> readyCommands() const { return {}; }

    // Tells the target what was written, when it needs that. The answer is one applied(), later
    // and never from in here. Only ModuleCall (core/modulecall.h) calls this.
    virtual void apply(const SaveReport &report) = 0;

    // Asks the running program which options are set, and to what. The answer is one
    // outsideAnswered(), later and never from in here. Another question or a call of apply() ends
    // this one, which then gets no answer. Only OutsideCall (core/outsidecall.h) calls this, and
    // only for a module with ModuleInfo::hasOutsideConfig. One without it does not implement this.
    virtual void askOutside(const OutsideQuestion &question);

    // Has the target use these values for a while. The answer is one tried(), and `ok` is false
    // when the target did not take all of them. What it sends is made as in render(), and it
    // writes no file. Only TrialCall (core/trialcall.h) calls this and endTrial(), and never while
    // apply() or askOutside() has no answer. A module whose schemas have no `x-tryFirst` does not
    // implement them.
    virtual void tryValues(const Trial &trial);
    // Has the target go back to what its files say, after a trial that was not saved. The answer
    // is one trialEnded(). Both come later, and never from in here.
    virtual void endTrial(std::uint64_t number);

  signals:
    void applied(const hyprconfig::core::ApplyResult &result);
    void outsideAnswered(const hyprconfig::core::OutsideAnswer &answer);
    void tried(std::uint64_t number, bool ok);
    void trialEnded(std::uint64_t number, bool ok);
};

} // namespace hyprconfig::core
