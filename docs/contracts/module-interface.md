# Contract: module interface (core ↔ modules)

| | |
|---|---|
| **Status** | Approved, interface version 1. Both maintainers (Nullzeiger, Cmos) approved it in [PR #127](https://github.com/LDC-Development/HyprConfig/pull/127). |
| **Amendments** | 1. Wording after the first code (§2, §3.3, §6, §8). Nothing changes for a module. 2. How the UI shows `needRestart`, and when a module adds `NewFileAtRisk` (§5.2). 3. Values set outside HyprConfig (§2, §5.3, §6, §7, §8; issue [#75](https://github.com/LDC-Development/HyprConfig/issues/75)). A module without them changes nothing, so the interface version stays 1. 4. Lists such as monitors and shortcuts: locations that join, what the program has of them, errors that it reports for HyprConfig's file, and trying a change (§2, §4, §5.3, §5.4, §6, §7; issue [#188](https://github.com/LDC-Development/HyprConfig/issues/188)). A module without them changes nothing, so the interface version stays 1. 5. `itemsAt()` takes all the lines at once, in the place of `itemAt()` (§4, §5.3). 6. Commands that the user chose (§4, §7; issues [#198](https://github.com/LDC-Development/HyprConfig/issues/198) and [#199](https://github.com/LDC-Development/HyprConfig/issues/199)). A module without them changes nothing, so the interface version stays 1. 7. Ready-made commands (§4, §7; issues [#198](https://github.com/LDC-Development/HyprConfig/issues/198) and [#199](https://github.com/LDC-Development/HyprConfig/issues/199)). A module without them changes nothing, so the interface version stays 1. |
| **Interface version** | 1 |
| **Connects** | Core (`src/core/`, owner Nullzeiger) ↔ modules (`src/modules/hyprland/`, owner Nullzeiger; `src/modules/caelestia/`, owner Cmos) |
| **Depends on** | [`schema-format.md`](schema-format.md), format version 1, with amendment 12; [`ui-bridge.md`](ui-bridge.md), bridge version 1, with amendment 8 |

A **module** is the part of HyprConfig that knows one target: Hyprland, or a shell such as
Caelestia. This contract says what a module tells the core, what the core does for it, and what
a module never does.

"Schema contract §N" and "bridge contract §N" mean section N of those files. The words **MUST**,
**MUST NOT**, **SHOULD** and **MAY** are used as in RFC 2119.

---

## 1. Who does what

**The core does everything that is the same for every target. The module describes its target.**

| Work | Who |
|---|---|
| Finding the installed version and choosing the schema | Core. The module says which check to use (§2). |
| Knowing which files hold the options | Module (§3). |
| Reading files, and checking and converting values | Core |
| Listing the monitors that have values of their own | Core, from the files the module names (§3.2) |
| Noticing changes made by other programs, and merging them | Core |
| Backups, undo and migrations | Core |
| Changing a file of the target and keeping what the app does not know | Core |
| Making the text of a file that HyprConfig owns | Module (§4) |
| Writing any file | **Core, always** |
| Telling the target about a save, or saying that it has to restart | Module (§5) |

Schema contract §9.1 and §12 say that the module reads and writes the target's files. With this
contract the core does that work for every module. The rules there stay the same.

---

## 2. What a module says about itself

All of this is constant while the app runs.

| Member | Meaning |
|---|---|
| `id` | The target id (schema contract §3), such as `caelestia`. Also the name of its folder in `schemas/` and of its backups, so it has at most 32 characters: a lowercase letter, then lowercase letters, digits and `_`. |
| `name` | The name to show before the schema is loaded (bridge contract §5.1). |
| `versionCheck` | Which of the core's version checks to use, and the absolute paths it needs: a program to run, a file to read, or both. Caelestia needs both: newer versions have a file with the version, and older ones a program ([#76](https://github.com/LDC-Development/HyprConfig/issues/76)). The checks live in the core (`src/core/versiondetect.h`), and a new target adds one there. That of Hyprland also finds out which configuration format is in use (bridge contract §5.2). |
| `locations` | The locations of schema contract §9.1: id, format, scope, path root, `files` or `keys` for the monitor scope, and whether it joins. |
| `files` | The file of each location (§3). |
| `hasOutsideConfig` | The target's options can also be set in places HyprConfig does not read (bridge contract §6.8). The module then answers the question of §5.3. `true` for Hyprland, `false` for Caelestia, and `false` when a module says nothing. |

`main()` makes every module, and gives it the user's config folder and the fixed paths it needs,
such as that of `hyprctl`. A module MUST NOT read them from the environment, a setting, a schema or
a data file. Tests make the same module with temporary folders and fake programs.

---

## 3. Files

### 3.1 The file of a location

| Member | Meaning |
|---|---|
| `path` | Absolute. The file itself. For a location that keeps its monitors in `files`, the folder that has one folder for each monitor. |
| `fileName` | Only for `files`: the name of the file inside each monitor's folder. |
| `owner` | `Target`: the target's own file, which other programs and the user change too. `HyprConfig`: a file that only HyprConfig writes, such as `hyprconfig.lua`. |

Rules:

- Locations with the same path root MUST have the same `path`, `fileName` and `owner`.
- Two locations with different path roots MUST NOT share a file, and neither may two modules. So
  the paths of a schema always start at the top of the file, or, in a file HyprConfig owns, where
  the module decides.
- A file owned by the target MUST be `json`. One owned by HyprConfig MAY be `json` or `lua`.
- `path` and `fileName` are built only from what `main()` gave the module and from fixed text in
  its code. `fileName` is one name, without `/`, and is not `.` or `..`.
- `path` MUST be inside the user's config folder, and have no `.` or `..` in it. `main()` gives
  that folder to the core too, so the core can check this. It compares the text of the paths and
  does not follow links.
- A file HyprConfig owns MUST be called `hyprconfig.lua` or `hyprconfig.json`, so a module can
  never claim a file of the user, such as `hyprland.lua`.

The core checks these rules, and the one for `id`, before it uses a module. Breaking one is a bug
in the module: the target is then `Failed` with no `backups`, and nothing of it is read or
written, not even by an undo.

### 3.2 Files for each monitor

The file of a monitor is `<path>/<monitor>/<fileName>`. The core builds this path, never the
module, and only for a name that passes the check of schema contract §13, rule 3.

The core finds the monitors that have values of their own by looking at the folders in `path`.
One counts when it holds a file called `fileName`. A folder whose name fails the check is shown
as an unsupported monitor, and its file is left alone.

### 3.3 Folders and files that do not exist yet

- A missing file is normal. It means that nothing is set there. The exception is a file HyprConfig
  owns that has a state: the user deleted it, and the next save asks first (§4).
- When a save, an undo or a migration needs a folder that does not exist, the core creates it,
  and the ones above it.
- The core never deletes a folder.
- When the last value in a target's file is reset, the file stays, with an empty object. Only an
  undo deletes a target's file, when the file did not exist before the save it undoes.

---

## 4. Files HyprConfig owns

The core keeps the saved values of such a file in its own state and never reads them back from
the file (schema contract §12). The backup of a save holds both the file and that state, and an
undo brings back both. Otherwise the next save would write again what the user undid.

When the core saves, it asks the module for the whole text of the file: `render(path, values)`
returns the bytes to write. The state also remembers that text, or a hash of it.

Before a save or a migration, the file counts as changed outside the app (`OwnFileChanged`, bridge
contract §10.3) in three cases:

- its content is not the text that the state remembers. This is also true after an undo: when it
  brings back a file that the user had edited by hand, it brings back the state from before that
  edit too, so the next save still asks first;
- it does not exist, but its state does: the user deleted it;
- it exists, and the core has no state for it or cannot read that state. This happens, for
  example, when the user copies `~/.config` to a new PC. Without this rule, the save would replace
  the file with only the new change.

After the user agrees, `acceptChangedOwnFile()` allows the next save or migration.

What `render` gets and gives:

- Each value has its location, its path inside it, and the value itself. The name of the monitor
  is already in place of `{monitor}`, and the value says which key of the path it is.
- The core has checked each value against the schema and converted its colors to the target's
  encoding. A saved value that does not pass the check, or whose option the installed version
  does not have, is not in `values`. It stays in the state, and is written again when it fits: for
  example, after going back to an older Hyprland and then updating it.
- `render` MUST depend only on its arguments: the same values always give the same bytes. It
  MUST NOT read a file, the time or anything else.
- In Lua, only the keys of a path that come from the schema are written as bare names. The name of
  a monitor and every key inside a value MUST be written as a string key (`["DP-1"] = …`). These
  keys and every string MUST go through the core's escaping function (schema contract §9.2 and
  §13, rule 5; `CLAUDE.md`, security rule 2).
- That includes the field names of a group, although schema contract §5.5 says that the writer
  never quotes them. This is on purpose: `render` cannot tell a group from a map, and Lua reads
  `size = 1` and `["size"] = 1` the same way.
- A comment MUST have only fixed text, and nothing from `path` or `values`.
- With no values, it MUST give a file that the target can load.
- **In a location that joins,** the values are ready to use (schema contract §12, rule 9): each item
  has the defaults of the fields that count, and none of the fields that do not. The module turns
  each item into a call of its own. The function and the names of its fields are fixed text in the
  module, picked by the names in the item. No name from a value is ever written. An item that can't
  be written, such as an action without the value it needs, is left out.

- **A command that the user chose** (`format: command`, schema contract §5.3) goes only into a call that
  runs it, as one escaped string, in one of the fixed forms of `CLAUDE.md`, "Commands chosen by the
  user". The module never changes it, never joins it with anything and never runs it.
  - `StoredValue::commandField` names the field that has it. The core asks the user about that field and
    about nothing else (bridge contract §8.5), so the module MUST NOT take a command from any other
    place, whatever the schema calls it.
  - A module whose schemas have one MUST implement `itemsAt`, and `worksOnLockScreen(path, item)`:
    whether the command in this item also runs while the screen is locked. The core says that to the
    user before it is written.
- **Ready-made commands** (`readyCommands()`) are the ones that the user can pick instead of typing one.
  Each is fixed text in the module's code, never from a file or a schema, with the programs that it
  needs. The core offers it only when they are all installed. A PR that changes one has the label
  `security` (`CLAUDE.md`, "Commands chosen by the user").

`itemsAt(path, values, lines)` says, for each of these lines of the text, which of the values it comes
from, and which item of it, or nothing. Like `render`, it MUST depend only on its arguments. The
core uses it to tell the user what the program refused (§5.3).

The core never leaves the target without such a file once it has written one, because the user's
own config loads it by name. When an undo would delete it, the core writes `render(path, {})` in
its place, with a state that has no values and remembers that text. The file is never missing in
between.

A module without files of its own does not implement `render`.

---

## 5. After a save

After the core has written the files of a save, an undo or a migration, it calls
`apply(report)`. The module tells the target about the change, when the target needs that, and
answers once.

### 5.1 The report

| Member | Meaning |
|---|---|
| `number` | A different one for each call. |
| `files` | Every file that was written: its path, its location, its monitor (empty for the global scope), and whether it was `Created`, `Replaced` or `Deleted`. |
| `newFolders` | Every folder that the core has created since the app started: for this save, for one before it, or for one that failed. |
| `needsReload` | Some option that changed has `"x-apply": "reload"`. |

The report has no option values.

### 5.2 The answer

| Member | Meaning |
|---|---|
| `number` | The one of the report it answers. |
| `reload` | `NotNeeded`, `Done` or `Failed` (bridge contract §8.2). |
| `needRestart` | The files of the report that the target only reads after it restarts. Usually empty. |
| `notices` | Issue codes of the bridge contract (§9.4) that the user should see while the target is `Ready`, such as `NewFileAtRisk`. They replace those of the answer before. `OwnFileNotLoaded` is not one of them: the core adds it (§5.3). A new code is a change to the bridge contract. |

- `needRestart` is for a need that comes from the files and not from an option. Caelestia does
  not watch a folder that did not exist when it started (`docs/caelestia-module.md` §6). Options
  with `"x-apply": "restart"` do not go here: the core already knows them. The core adds the
  options that changed in these files to `restartOptions` (bridge contract §8.2).
- A module MUST add the notice `NewFileAtRisk` (bridge contract §5.1) when the target would write
  over a file that it has not read. For Caelestia, that is a report that leaves a `shell.json` in
  `<config>/caelestia` while that folder is in `newFolders`. The files of a monitor do not need it:
  Caelestia never writes them.
- The answer comes later, never from inside `apply()`, and exactly once for each call.
- The core does not call `apply()` again before the answer. After 5 seconds without one it goes
  on as if `reload` were `Failed`. It ignores an answer whose `number` is not that of the call it
  waits for, so a late answer is never taken for the next one.
- A failed reload does not undo the save.

### 5.3 Values set outside HyprConfig

Only for a module with `hasOutsideConfig`. The core asks at the moments bridge contract §6.8 lists,
with `askOutside(question)`. The module asks the running program and answers with the signal
`outsideAnswered(answer)`.

| Question | Meaning |
|---|---|
| `number` | A different one for each question. |
| `options` | The options to ask about: every one that the installed version has. For each one, the path of its global binding (schema contract §9.2), its value schema, and whether its location joins. The schema is there only until `askOutside()` returns, so the module keeps no pointer to it. |

| Answer | Meaning |
|---|---|
| `number` | The one of the question it answers. |
| `known` | `false` when the program did not answer, or may not be using the current files, for example because its configuration has errors. Then there are no `values`, and `outsideConfigKnown` is `false`. |
| `values` | One for each option of the question, in the same order: not set, set to a value, unknown or, only for one in a location that joins, a list of what the program has. |
| `refused` | The errors that the program reports for HyprConfig's own file (below). Also when `known` is `false`. |
| `inputDevices`, `globalShortcuts` | What the program offers for the formats `input-device` and `global-shortcut` (bridge contract §5.6). Empty for a program without them. |
| `userConfig` | Which file of the user the line that loads HyprConfig's file goes in: `Own` (`hyprland.lua`) or `CaelestiaDotfiles` (`hypr-user.lua`, issue [#38](https://github.com/LDC-Development/HyprConfig/issues/38)). It only chooses the text of a notice (below). The module finds it out by checking whether a file exists, and never opens one. |

- **The module reads what the program printed, and the core checks it.** The module turns the text
  into a JSON value of the kind that the value schema asks for. A color is a text in HyprConfig's
  own form, `#RRGGBBAA`. The core validates that value like one from a file. One that is not valid
  is unknown.
- **Options that HyprConfig's own file sets.** The program cannot tell whose value it reports, so
  the core never shows it (`OutsideUnknown`). It only looks at whether they are set. When `known`
  is `true`, at least one of them is not set and none is set, the user's config does not load the
  file. The core then adds the notice `OwnFileNotLoaded` (bridge contract §5.1). Each answer
  decides again, and with `known` `false` there is no notice. A saved value that is not in the file
  (§4) does not count: whether its option is set says nothing about the file.
- **When another program changes that file** after the question, the answer can be about the file
  from before or the one from after. So an option that either of them sets is unknown, and only
  those that both set count for the notice.
- The module says "unknown" for anything it does not expect: another option's name, a member too
  many or too few, a type that does not fit, or text that is not strict JSON. It never guesses, and
  one unknown option does not change the others.
- **Lists.** Nobody can ask whether an option in a location that joins is set, because the user's own
  files only add to it. When the program can list the things themselves, the module answers with all
  it has, HyprConfig's own included. Each one has the form of an item of that option, with only the
  fields that the program tells. The core leaves out a field that is not valid, and an item without
  the fields of `x-uniqueBy`. For each item in HyprConfig's file, it also takes out one with the same
  values in those fields, unless the module says that the program does not list that item
  (`isListed(path, item)`), such as one that only turns something off. What is left is set elsewhere
  (bridge contract §6.9).
- **Errors in HyprConfig's file.** `refused` has the number of the line and what is wrong:
  `SetElsewhere`, when the program already has the same thing from another file and keeps that one, or
  `Other`. The module never passes on the text of the program. The core finds the items with `itemsAt`
  (§4), and adds a notice (bridge contract §5.1). Errors in other files are not in `refused`.
- The core never asks while an operation runs, and a save does not wait for an answer. A new
  question or a call of `apply()` ends the one before: the module stops its programs and never
  answers it. The core also ignores an answer whose `number` is not that of its last question.
- The answer comes later, never from inside `askOutside()`. After 30 seconds without one, the core
  goes on as if `known` were `false`, and the module stops its programs. Nothing waits for the
  answer.
- **Several options in one call.** Starting a program for each of about 375 options would take
  seconds on a slow computer, so a module asks about as many as the program can take at once. When it
  cannot tell for sure which answer belongs to which option, it asks about each of them alone, and
  never guesses. For Hyprland, each call has at most 1000 bytes of requests, and the first of them
  is about the errors of the configuration (bridge contract §17 says why).
- Rule 2 of §6 says what may go into the arguments of the program. Only one program runs at a time.

### 5.4 Trying a change

Only for a module with an option that has `x-tryFirst` (schema contract §8). The core asks the module
to use the new values for a while, before any file has them (bridge contract §8.4).

| Call | Answer, a signal | Meaning |
|---|---|---|
| `tryValues(trial)` | `tried(number, ok)` | The program uses these values now. The trial has a number of its own, and the values as `render` would get them: those of the options with `x-tryFirst`. |
| `endTrial(number)` | `trialEnded(number, ok)` | The program is back to what its files say. |

- The module writes no file. What it sends is made by the same code as the file (§4).
- `ok` is `false` when the program did not take all of it, or did not answer. The core then calls
  `endTrial()`, as it does when the user does not keep the change.
- As in §5.2, an answer comes later, never from inside the call, and exactly once. After 5 seconds
  without one, the core goes on as if `ok` were `false`.
- The core never tries while an operation or another trial runs, and calls neither `apply()` nor
  `askOutside()` before the trial has ended.

---

## 6. What a module never does

These rules come on top of `CLAUDE.md`. Reviewers check them on every PR that touches
`src/modules/`.

1. It never opens, writes, renames or deletes a file or a folder. It MAY check whether one exists.
2. It starts no program except the fixed calls written in its docs, such as `hyprctl reload`: an
   absolute path from `main()`, an argument list and never a shell, and a limit on time and output.
   No text from a schema, a file or the user goes into the arguments, the input or the environment
   of the program.

   There are two exceptions:

   - The call that asks for the values set outside HyprConfig (bridge contract §6.8). One of its
     arguments has the names of options, with fixed text of the module around them. A name is made
     from the path of the option's binding (schema contract §9.2): ASCII letters, digits, `_` and
     `-`, with one `:` or `.` between the parts, and a letter or `_` at the start. So the program can
     never take it for anything but a name, and a name can never end a request or start another.
   - The call that tries a change (§5.4). One of its arguments has the same calls that the file would
     have, made by the same code, so every text in it went through the core's escaping function. It
     MUST NOT have a `/` anywhere: `hyprctl` and Hyprland look for one in the whole request to tell
     its parts apart, so what follows it could count as another request. The module checks the text,
     and does not try one with a `/`. The request also never has a length at which Hyprland 0.56 waits
     for more (bridge contract §17).
3. It never opens a connection: no network, no socket and no D-Bus. Hyprland's own socket can run
   commands.
4. It never logs a value.
5. It never throws an exception into the core.

It lives in the GUI thread, like the bridge (bridge contract §2.2), so it never waits for a
program there.

---

## 7. The two modules (not normative)

| | Hyprland | Caelestia |
|---|---|---|
| `id` | `hyprland` | `caelestia` |
| Global locations | `config` and `calls`, lua; `calls` joins | `main`, json |
| Its file | `<config>/hypr/hyprconfig.lua` | `<config>/caelestia/shell.json` |
| Monitor location | None | `main_monitor`, json, `files` |
| Its files | | `path` is `<config>/caelestia/monitors`, `fileName` is `shell.json` |
| `owner` | `HyprConfig` | `Target` |
| `render` | The Lua text (#15) | Not needed |
| `apply` | Runs `hyprctl reload` when needed (#15) | Starts nothing. `needRestart` has the files of the report that are in one of `newFolders`. |
| `askOutside` | Runs `hyprctl -j --batch "configerrors;getoption <name>;…"` until it has asked about every option (#75), then `hyprctl -j` with `binds`, `devices` and `globalshortcuts` | Not needed |
| `tryValues`, `endTrial` | Runs `hyprctl eval <calls>`, and `hyprctl reload` (#190) | Not needed |

A sketch in C++. The names can still change in the PR that adds `src/core/module.h`; the meaning
is the one above.

```cpp
struct LocationFile
{
    std::filesystem::path path;
    std::string fileName; // only for MonitorsIn::Files
    FileOwner owner = FileOwner::Target;
};

struct StoredValue
{
    std::size_t location = 0; // index in ModuleInfo::locations
    std::vector<std::string> path;
    std::optional<std::size_t> monitorAt; // which key of `path` is the name of a monitor
    json::Value value;
    std::optional<std::string> commandField; // of its items, with `format: command`
};

struct ModuleInfo
{
    std::string id;
    std::string name;
    VersionCheck versionCheck; // the kind of check, and its paths
    schema::Locations locations;
    std::vector<LocationFile> files; // one for each location, in the same order
    bool hasOutsideConfig = false;
};

struct ReadyCommand
{
    const char *name; // in English, marked for translation
    const char *command;
    std::array<const char *, 3> programs; // that it needs
};

struct OutsideQuestion
{
    struct Option
    {
        std::vector<std::string> path;
        const schema::ValueSchema *schema = nullptr; // only until askOutside() returns
        bool joins = false;
    };
    std::uint64_t number = 0;
    std::vector<Option> options;
};

struct OutsideAnswer
{
    struct Value
    {
        enum class State { Unknown, NotSet, Set, Listed } state = State::Unknown;
        std::shared_ptr<const json::Value> value; // only with Set, or a list with Listed
    };
    struct Refused
    {
        enum class Why { SetElsewhere, Other } why = Why::Other;
        std::size_t line = 0; // of HyprConfig's file, from 1
    };
    enum class UserConfig { Own, CaelestiaDotfiles };
    std::uint64_t number = 0;
    bool known = false;
    std::vector<Value> values;
    std::vector<Refused> refused;
    std::vector<InputDevice> inputDevices;
    std::vector<GlobalShortcut> globalShortcuts;
    UserConfig userConfig = UserConfig::Own;
};

class Module : public QObject
{
    Q_OBJECT

  public:
    [[nodiscard]] virtual const ModuleInfo &info() const = 0;
    [[nodiscard]] virtual std::string render(const std::filesystem::path &path,
                                             std::span<const StoredValue> values) const;
    [[nodiscard]] virtual std::vector<std::optional<RenderedItem>>
    itemsAt(const std::filesystem::path &path, std::span<const StoredValue> values,
            std::span<const std::size_t> lines) const; // which value, and which item of it
    [[nodiscard]] virtual bool isListed(std::span<const std::string> path,
                                        const json::Value &item) const; // true by default
    [[nodiscard]] virtual bool worksOnLockScreen(std::span<const std::string> path,
                                                 const json::Value &item) const; // false by default
    [[nodiscard]] virtual std::span<const ReadyCommand> readyCommands() const; // none by default
    virtual void apply(const SaveReport &report) = 0;
    virtual void askOutside(const OutsideQuestion &question); // does nothing by default
    virtual void tryValues(const Trial &trial);               // answers that it can't
    virtual void endTrial(std::uint64_t number);

  signals:
    void applied(const hyprconfig::core::ApplyResult &result);
    void outsideAnswered(const hyprconfig::core::OutsideAnswer &answer);
    void tried(std::uint64_t number, bool ok);
    void trialEnded(std::uint64_t number, bool ok);
};
```

---

## 8. Not in version 1

- **How JSON is laid out** in a target's file: indentation and the order of the keys. The core
  does it, and the PR that writes JSON decides it. `docs/caelestia-module.md` §9.3 says what
  Caelestia needs.
- **A file in more than one part**, and **TOML**. No module needs them yet.
- **Knowing that the target restarted.** Until then, "restart needed" stays until the app quits,
  as bridge contract §8.2 allows, and a save can ask for a restart that already happened
  (`newFolders`, §5.1).

---

## 9. Changing this contract

Any change is a PR of its own that both maintainers approve (`docs/team.md`). An addition that
existing modules can ignore keeps the version number. Anything else raises it, and the core and
the modules change in the same PR.
