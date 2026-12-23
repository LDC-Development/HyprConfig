# Contract: module interface (core ↔ modules)

| | |
|---|---|
| **Status** | Draft, in review. |
| **Interface version** | 1 |
| **Connects** | Core (`src/core/`, owner Nullzeiger) ↔ modules (`src/modules/hyprland/`, owner Nullzeiger; `src/modules/caelestia/`, owner Cmos) |
| **Depends on** | [`schema-format.md`](schema-format.md), format version 1, with amendment 3; [`ui-bridge.md`](ui-bridge.md), bridge version 1 |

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
| `id` | The target id (schema contract §3), such as `caelestia`. Also the name of its folder in `schemas/` and of its backups. |
| `name` | The name to show before the schema is loaded (bridge contract §5.1). |
| `versionCheck` | Which of the core's version checks to use, and the absolute paths it needs: a program to run, or a file to read ([#76](https://github.com/LDC-Development/HyprConfig/issues/76)). The checks live in the core (`src/core/versiondetect.h`), and a new target adds one there. |
| `locations` | The locations of schema contract §9.1: id, format, scope, path root, and `files` or `keys` for the monitor scope. |
| `files` | The file of each location (§3). |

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

The core checks these rules before it uses a module. Breaking one is a bug in the module: the
target is then `Failed`, and nothing of it is read or written.

### 3.2 Files for each monitor

The file of a monitor is `<path>/<monitor>/<fileName>`. The core builds this path, never the
module, and only for a name that passes the check of schema contract §13, rule 3.

The core finds the monitors that have values of their own by looking at the folders in `path`.
One counts when it holds a file called `fileName`. A folder whose name fails the check is shown
as an unsupported monitor, and its file is left alone.

### 3.3 Folders and files that do not exist yet

- A missing file is normal. It means that nothing is set there.
- When a save needs a folder that does not exist, the core creates it, and the ones above it.
- The core never deletes a folder.
- When the last value in a target's file is reset, the file stays, with an empty object. Only an
  undo deletes a target's file, when the file did not exist before the save it undoes.

---

## 4. Files HyprConfig owns

The core keeps the saved values of such a file in its own state and never reads them back from
the file (schema contract §12). An undo brings back both the file and that state.

When the core saves, it asks the module for the whole text of the file: `render(path, values)`
returns the bytes to write.

- Each value has its location, its path inside it, with the name of the monitor already in place
  of `{monitor}`, and the value itself. The core has checked the value against the schema and
  converted its colors to the target's encoding.
- `render` MUST depend only on its arguments: the same values always give the same bytes. It
  MUST NOT read a file, the time or anything else.
- In Lua, every string and every key that is not a path segment MUST go through the core's
  escaping function (schema contract §13, rule 5; `CLAUDE.md`, security rule 2).
- With no values, it MUST give a file that the target can load.

The core never leaves the target without such a file once it has written one, because the user's
own config loads it by name. When an undo would delete it, the core writes `render(path, {})`
instead.

A module without files of its own does not implement `render`.

---

## 5. After a save

After the core has written the files of a save, an undo or a migration, it calls
`apply(report)`. The module tells the target about the change, when the target needs that, and
answers once.

### 5.1 The report

| Member | Meaning |
|---|---|
| `files` | Every file that was written: its path, its location, its monitor (empty for the global scope), and whether it was `Created`, `Replaced` or `Deleted`. |
| `newFolders` | The folders that the core created for this save. |
| `needsReload` | Some option that changed has `"x-apply": "reload"`. |

The report has no option values.

### 5.2 The answer

| Member | Meaning |
|---|---|
| `reload` | `NotNeeded`, `Done` or `Failed` (bridge contract §8.2). |
| `needRestart` | The files of the report that the target only reads after it restarts. Usually empty. |
| `notices` | Issue codes of the bridge contract (§9.4) that the user should see while the target is `Ready`, such as `OwnFileNotLoaded`. They replace those of the answer before. A new code is a change to the bridge contract. |

- `needRestart` is for a need that comes from the files and not from an option. Caelestia does
  not watch a folder that did not exist when it started (`docs/caelestia-module.md` §6). Options
  with `"x-apply": "restart"` do not go here: the core already knows them. How the UI shows this
  is issue [#94](https://github.com/LDC-Development/HyprConfig/issues/94).
- The answer comes later, never from inside `apply()`, and exactly once for each call.
- The core does not call `apply()` again before the answer. After 5 seconds without one it goes
  on as if `reload` were `Failed`, and ignores a late answer.
- A failed reload does not undo the save.

---

## 6. What a module never does

These rules come on top of `CLAUDE.md`. Reviewers check them on every PR that touches
`src/modules/`.

1. It never opens, writes, renames or deletes a file or a folder. It MAY check whether one exists.
2. It starts no program except the fixed calls written in its docs, such as `hyprctl reload`: an
   absolute path from `main()`, an argument list and never a shell, and a limit on time and output.
   No text from a schema, a file or the user is part of the arguments.
3. It never uses the network.
4. It never logs a value.
5. It never throws an exception into the core.

It lives in the GUI thread, like the bridge (bridge contract §2.2), so it never waits for a
program there.

---

## 7. The two modules (not normative)

| | Hyprland | Caelestia |
|---|---|---|
| `id` | `hyprland` | `caelestia` |
| Global location | `config`, lua | `main`, json |
| Its file | `<config>/hypr/hyprconfig.lua` | `<config>/caelestia/shell.json` |
| Monitor location | None | `main_monitor`, json, `files` |
| Its files | | `path` is `<config>/caelestia/monitors`, `fileName` is `shell.json` |
| `owner` | `HyprConfig` | `Target` |
| `render` | The Lua text (#15) | Not needed |
| `apply` | Runs `hyprctl reload` when needed (#15) | Starts nothing. `needRestart` has the new files in folders that Caelestia does not watch. |

A sketch in C++. The names can still change in the PR that adds `src/core/module.h`; the meaning
is the one above.

```cpp
struct LocationFile
{
    std::filesystem::path path;
    std::string fileName; // only for MonitorsIn::Files
    FileOwner owner = FileOwner::Target;
};

struct ModuleInfo
{
    std::string id;
    std::string name;
    VersionCheck versionCheck; // the kind of check, and its paths
    schema::Locations locations;
    std::vector<LocationFile> files; // one for each location, in the same order
};

class Module : public QObject
{
    Q_OBJECT

  public:
    [[nodiscard]] virtual const ModuleInfo &info() const = 0;
    [[nodiscard]] virtual std::string render(const std::filesystem::path &path,
                                             std::span<const StoredValue> values) const;
    virtual void apply(const SaveReport &report) = 0;

  signals:
    void applied(const hyprconfig::core::ApplyResult &result);
};
```

---

## 8. Not in version 1

- **Values set outside HyprConfig** (issue
  [#75](https://github.com/LDC-Development/HyprConfig/issues/75)): how the core asks Hyprland for
  them. One more method, once the bridge contract has them.
- **How JSON is laid out** in a target's file: indentation and the order of the keys. The core
  does it, and the PR that writes JSON decides it. `docs/caelestia-module.md` §9.3 says what
  Caelestia needs.
- **A file in more than one part**, and **TOML**. No module needs them yet.
- **Knowing that the target restarted.** Until then, "restart needed" stays until the app quits,
  as bridge contract §8.2 allows.

---

## 9. Changing this contract

Any change is a PR of its own that both maintainers approve (`docs/team.md`). An addition that
existing modules can ignore keeps the version number. Anything else raises it, and the core and
the modules change in the same PR.
