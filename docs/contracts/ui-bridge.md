# Contract: UI bridge (core ↔ QML)

| | |
|---|---|
| **Status** | Approved, bridge version 1. Both maintainers (Nullzeiger, Cmos) approved it in [PR #30](https://github.com/LDC-Development/HyprConfig/pull/30). |
| **Amendments** | 1. Values set outside HyprConfig (§5.1, §6.3, §6.8, §13, §17; issue [#75](https://github.com/LDC-Development/HyprConfig/issues/75)). It only adds properties and enum values, so the bridge version stays 1 (§19). 2. Search also matches option ids, and what several words do is written down (§5.3). Existing QML keeps working, so the bridge version stays 1. 3. Wording after the first code (§5.1, §5.2, §6.8, §8.1, §9.4, §10.3, §11): when a file of HyprConfig counts as changed, what a save checks, and when a migration does not run. No member changes, so the bridge version stays 1. 4. Additions the UI and the Caelestia module need (§5.1, §5.5, §6.4, §6.5, §6.7, §8.2, §9.4, §11; issue [#94](https://github.com/LDC-Development/HyprConfig/issues/94)): `revertIn()`, `disabledHint`, `readOnlyFiles`, `FileReadOnly`, `NewFileAtRisk` and `deletesCommand`, and what `restartOptions` holds. Existing QML keeps working, so the bridge version stays 1. 5. Who adds `OwnFileNotLoaded`, and what its message says (§5.1), when the core asks again (§6.8), the reason and code `OldConfigFormat` for a Hyprland that still uses `hyprland.conf` (§5.1, §5.2, §9.4), how `Core.language` is chosen (§12), and what Hyprland's source says about the first three (§17). It only adds enum values, so the bridge version stays 1 (§19). 6. Lists such as monitors and shortcuts, the modes of each monitor, the files that HyprConfig writes, and the names of keyboard layouts (§4.1, §5.1, §5.4 to §5.7, §6.2, §6.9, §7, §8.1, §8.4, §9.4, §13, §17; issues [#188](https://github.com/LDC-Development/HyprConfig/issues/188), [#189](https://github.com/LDC-Development/HyprConfig/issues/189), [#203](https://github.com/LDC-Development/HyprConfig/issues/203) and [#208](https://github.com/LDC-Development/HyprConfig/issues/208)). It only adds members, so the bridge version stays 1 (§19). 7. Migrations are refused for an untested version that the user has not confirmed, as a save is (§5.2, §11). 8. Commands that the user chose: they are confirmed before a save (§7, §8.1, §8.4, §8.5, §9.4, §11, §13; issues [#198](https://github.com/LDC-Development/HyprConfig/issues/198) and [#199](https://github.com/LDC-Development/HyprConfig/issues/199)). It only adds members, so the bridge version stays 1 (§19). 9. Commands to pick from instead of typing one: the installed programs, and the ready-made ones of the target (§4, §4.2, §5.6; issues [#198](https://github.com/LDC-Development/HyprConfig/issues/198) and [#199](https://github.com/LDC-Development/HyprConfig/issues/199)). It only adds members, so the bridge version stays 1 (§19). |
| **Bridge version** | 1 |
| **Connects** | Core (C++, `src/core/`, owner Nullzeiger) ↔ UI (QML, `qml/`, owner Cmos) |
| **Depends on** | [`schema-format.md`](schema-format.md), format version 1 (unchanged by this contract) |

This contract defines what the C++ core exposes to QML: the objects, their properties, signals
and methods, and the rules both sides follow. The UI is written against this document only.
The core implements it: the schema loader and validator (#11), version detection (#13),
backups and undo (#14), the Lua writer (#15) and the Caelestia module (#21).

"Schema contract §N" means section N of [`schema-format.md`](schema-format.md).

The words **MUST**, **MUST NOT**, **SHOULD** and **MAY** are used as in RFC 2119.

---

## 1. Principles

1. **The core decides, the UI shows.** Validation, inheritance between scopes, `x-when`
   conditions, version ranges, migrations and file handling all happen in the core. QML reads
   their results from the bridge and never re-implements a schema rule. QML never reads or
   writes files and never starts processes (`CLAUDE.md`).
2. **Errors are values.** No C++ exception ever reaches QML. Every method that can fail
   returns a result value (§9), and a refused call changes nothing.
3. **One object per option.** Each option of a loaded schema is one `Option` object. Every
   property that can change has a change signal, so QML bindings stay current without polling.
4. **Edits stay in memory until the user saves.** Saving makes a backup, writes the files and
   applies the change (§8). Undo restores a backup (§8.3).
5. **The core's edit state is always valid.** An edit that fails validation is refused and the
   previous value stays. The control keeps what the user typed, with the error, until the input
   is valid or the user cancels. Values that were already invalid in the user's files are a
   different case: they are shown and preserved (schema contract §12, rule 6; §6.6 below).
6. **Memory is synchronous, disk and processes are asynchronous.** Reading state and editing
   values return at once. Detecting versions, saving, restoring a backup and applying
   migrations start work and report the outcome later, through a signal or a status property
   (§5.1, §9.3).
7. **C++ owns every object.** Each QObject the bridge hands to QML has a QObject parent inside
   the core, or `QQmlEngine::CppOwnership`. The JavaScript garbage collector never deletes one.
   QML never creates one: every bridge type is uncreatable in QML.
8. **Typed and declared.** Every type is registered with Qt's declarative macros
   (`QML_ELEMENT`, `QML_SINGLETON`, `QML_UNCREATABLE`, `QML_VALUE_TYPE`), so `qmllint` and the
   Qt Quick Compiler can check the UI. No context properties: Qt says to avoid them (§17).
9. **No option is named in QML.** The UI builds itself from the objects below. Adding an option
   to a schema never needs a QML change (`CLAUDE.md`).
10. **Plain text.** Every string the bridge hands to QML is plain text and MUST be shown with
    `Text.PlainText`: texts from schemas, values from the user's files, monitor names, file
    names and messages (schema contract §10 and §13, rule 6).

---

## 2. The QML module and the `Core` singleton

- The bridge types live in the QML module **`HyprConfig.Core`**, version 1.0
  (`import HyprConfig.Core`).
- The core library itself does not depend on Qt Qml, so a command-line tool can reuse it
  later. The bridge is a thin Qt layer on top of the core. Where its sources live is the core
  owner's choice.

### 2.1 How QML reaches the core

`Core` is the only entry point. `main()` creates the one `Core` instance before it loads any
QML, because the core needs its modules, paths and IPC set up first. It exposes that instance
as a singleton, the same way on every supported Qt version: the type has `QML_SINGLETON` and a
static `create(QQmlEngine *, QJSEngine *)` that sets `QQmlEngine::CppOwnership` on the instance
`main()` made and returns it (§15). Qt 6.12 added `QQmlEngine::setExternalSingletonInstance()`
for this case, but `create()` still works there, and one code path is simpler.

Rules:

- **Only the top of the UI reads state from `Core`**: `Main.qml` and page navigation. A
  control receives what it edits as a required property (`required property Option option`),
  never through the singleton. Any control can then be tested with any `Option`. Controls MAY
  call the pure helpers of `Core` (§4), which read only their arguments.
- QML tests point the singleton at a `Core` built on a test schema (`tests/data/schemas/`) with
  a fake module, in a temporary `HOME` and with a fake `hyprctl` (`CLAUDE.md`, "Development
  isolation").

### 2.2 Threads

All bridge objects live in the GUI thread, and their properties change and their signals are
emitted only there. The core MAY do slow work in other threads. It delivers the results on
the GUI thread.

---

## 3. Overview

```
Core                                   singleton (§4)
 └─ targets: list<Target>              one per module: Hyprland, Caelestia, … (§5)
     ├─ status, version detection, problems, notices
     ├─ pages: list<OptionPage>        (§5.3)
     │   └─ sections: list<OptionSection>
     │       └─ options: list<Option>  (§6)
     │           └─ schema: ValueSchema, a tree for lists, groups and maps (§7)
     ├─ monitors: list<Monitor>        (§5.4)
     ├─ conflicts: list<Conflict>      (§10)
     ├─ migrations: list<Migration>    (§11)
     └─ backups: list<Backup>          (§8.3)
```

| Type | Kind | Lifetime |
|---|---|---|
| `Core` | singleton | The whole app run. |
| `Target` | object | The whole app run. |
| `OptionPage`, `OptionSection`, `Option`, `ValueSchema` | objects | From the moment the target's status first becomes `Ready` until the app quits. In bridge version 1 a target loads its schema once per app run. |
| `Monitor`, `Conflict`, `Migration`, `Backup` | objects | Until the list that holds them changes. QML MUST NOT keep a reference to one after that list's change signal. The core deletes each object that left the list with `deleteLater()`, after it emitted that signal, so a delegate that is being torn down never touches a deleted object. |
| `editResult`, `issue`, `operationResult`, `chosenCommand` and the other names in lowercase | value types | Copies, like any QML value type. |

**Lists.** Every list is a QML `list<T>` property with a change signal. When a list changes,
the core replaces the whole list, and a `Repeater` or `ListView` built on it is rebuilt. That
is fine for these lists: `monitors`, `conflicts`, `migrations` and `backups` are short, and
pages, sections and options are fixed once loaded. A list that turns out to need finer
updates becomes a `QAbstractListModel`, through a change to this contract.

**Enums** are reached through an uppercase type name: `Target.Ready`, `Option.Restart`,
`Issue.TooLong`, `Operation.Save`. Value types have lowercase names, as Qt requires, so their
enums live in the uppercase types `Issue` and `Operation`. QML reaches every enum value of a
type through the type name alone, so a value name is unique within its type, across all of
that type's enums.

**Values.** Option values reach QML as plain JavaScript values:

| Schema type (schema contract §5) | In QML |
|---|---|
| `boolean` | `bool` |
| `integer`, `number` | JavaScript number. Integers stay within ±(2^53 − 1), which a JavaScript number holds exactly. |
| `string` (any `format`) | `string`. Colors are always `#RRGGBBAA`, HyprConfig's own form (schema contract §9.3); without an alpha channel, `AA` is `FF` (§4, helpers; §16, item 7). |
| list | JavaScript array |
| group, map | JavaScript object. Groups hold only the fields the schema knows. The core keeps unknown fields itself (schema contract §12, rule 3); they never reach QML. |
| `x-anyType` | Whatever the current value's type is. |
| no value | `undefined` |

A value read from a property is always a **copy**. Changing it in JavaScript changes nothing
in the core. Changes go through the edit methods (§6.7).

---

## 4. `Core`

| Property | Type | Meaning |
|---|---|---|
| `bridgeVersion` | `int`, constant | `1` for this contract. |
| `targets` | `list<Target>`, constant | One target per module built into the app, in a fixed order (Hyprland first). A target whose program is not installed is still listed, with status `Unsupported`. |
| `hasUnsavedChanges` | `bool` | At least one target has unsaved edits. The UI uses it to ask before quitting. |
| `busy` | `bool` | At least one target is running an operation (§9.3). |
| `connectedMonitors` | `list<string>` | Names of the connected monitors as Hyprland reports them, e.g. `DP-1`. The core keeps it up to date. It feeds the pickers for `format: monitor`. |
| `monitorsKnown` | `bool` | `false` when the core cannot ask Hyprland (for example, Hyprland is not running). `connectedMonitors` is then empty. |
| `language` | `string`, constant | The locale whose schema translations were loaded, e.g. `pt_BR`. Empty for English. |
| `keyboardLayouts` | `list<keyboardLayout>`, constant | The keyboard layouts that the system knows, by name (§4.1). |
| `keyboardOptions` | `list<keyboardOptionGroup>`, constant | The options of the keyboard that the system knows, such as the keys that switch between two layouts (§4.1). |

| Method | Returns | Meaning |
|---|---|---|
| `target(id: string)` | `Target` | The target with that id, or `null`. |
| `valueAt(value: var, path: list)` | `var` | Pure helper: the part of `value` at `path` (§6.7), or `undefined` when the path does not exist. |
| `toColor(value: string)` | `color` | Turns a HyprConfig color (`#RRGGBBAA`) into a QML `color`. |
| `fromColor(c: color, alpha: bool)` | `string` | Turns a QML `color` into `#RRGGBBAA`. With `alpha` `false`, `AA` is `FF`. |
| `installedPrograms()` | `list<commandChoice>` | The programs to pick a command from (§4.2). |

Why the color helpers: QML's own color strings put the alpha channel first (`#AARRGGBB`),
while HyprConfig's values put it last (schema contract §5.3 and §9.3). A value assigned
straight to a `color` property would swap the channels.

### 4.1 Keyboard layouts

The formats `xkb-layouts`, `xkb-variants` and `xkb-options` (schema contract §5.3) keep codes such as
`br`. These lists give their names, so the user can pick "Portuguese (Brazil)". The core reads them
from the system's own list, the first time that the UI asks. Both are empty when it can't.

| Type | Fields |
|---|---|
| `keyboardLayout` | `code` (`br`), `name` (`Portuguese (Brazil)`), `variants`: `list<keyboardChoice>` |
| `keyboardOptionGroup` | `name` (`Switching to another layout`), `several`: more than one of them can be on, `options`: `list<keyboardChoice>` |
| `keyboardChoice` | `code`, `name` |

- They are value types. The names are in `Core.language` where the system has them, and in English
  where not. The order is that of the names.
- A code that is not in the lists is valid. The UI shows the code itself, keeps it, and lets the user
  type one.
- A control for `xkb-layouts` also edits the `xkb-variants` that belongs to it, in the same section or
  group (schema contract §5.3): the variant at a position is for the layout at that position.

### 4.2 Installed programs

For the pickers of the format `command` (schema contract §5.3). `installedPrograms()` has the programs
that a menu shows in the running desktop, in the order of their names. They come from the `.desktop`
files of the system and of the user (Desktop Entry Specification 1.5).

`commandChoice` is a value type: `name`, such as `Firefox`, in `Core.language` where the file has it, and
`command`, all of it. The name is one line, without the marks that change the direction of a text, so it
can stand next to the command.

- The command has what the file has for a start without any file to open, so without codes such as `%U`.
  Each argument is quoted where the shell would read something else in it. For a program that has to
  start in a folder of its own (`Path`), `env -C` comes first.
- Left out: a program that is not there any more, that needs a terminal or that the file hides from this
  desktop, and a command that the format refuses.
- **It is only an offer.** Any program can add such a file and call itself anything. So the UI shows the
  command next to the name, puts it into the field like a text that the user typed, and the question
  before the save is the same (§8.5).
- The core reads the files each time, which takes some milliseconds. So the UI asks when it opens the
  picker, and not in a binding.

---

## 5. `Target`

A target is one program HyprConfig configures, handled by one module (schema contract §2).

### 5.1 Status

| Property | Type | Meaning |
|---|---|---|
| `id` | `string`, constant | Target id (schema contract §3), e.g. `hyprland` or `caelestia`. |
| `title` | `string` | Display name: the schema's `title`, translated, once loaded; the module's own name before that. |
| `status` | `Target.Status` | See the table below. |
| `problems` | `list<issue>` | Why the status is `Unsupported` or `Failed`. Empty otherwise. |
| `notices` | `list<issue>` | Things the user should know while the target is `Ready` and that block nothing, for example a reload that failed after the last save. A module MAY add its own, such as `NewFileAtRisk` (below). |
| `busy` | `bool` | An operation is running (§9.3). |
| `hasOutsideConfig` | `bool`, constant | The target's options can also be set in places HyprConfig does not read. `true` for Hyprland, `false` for Caelestia (§6.8). |
| `outsideConfigKnown` | `bool` | The core knows what is set in those places. `false` while it cannot tell, for example because Hyprland is not running (§6.8). Always `true` when `hasOutsideConfig` is `false`. |

| `Target.Status` | Meaning |
|---|---|
| `Detecting` | The core is detecting the installed version (#13). Nothing else is available yet. |
| `Loading` | The core is loading the schema and reading the user's files. |
| `Ready` | Everything in this contract is available. |
| `Unsupported` | No schema is loaded: the version is not supported, or the target uses its old configuration format (§5.2). Nothing can be viewed or edited, and `pages` is empty. |
| `Failed` | The user's files could not be read safely: unreadable, not valid JSON or TOML, or over a size limit. Or the shipped schema itself is invalid. Nothing is written, because unknown content could not be preserved. `problems` says which file and why. `backups` stays available, so the user can restore one. The core keeps watching the files and loads them again when they change; the status becomes `Ready` once they can be read. Unsaved edits survive this (below). |

**A file that becomes unreadable while the user edits.** The status can go from `Ready` to
`Failed`, for example when the user saves a broken `shell.json` in an editor while HyprConfig
has unsaved edits. The core finds this out when it reads the file again: when the file changes
and has no unsaved edits (§10.1), and at the latest in step 1 of a save (§8.1), which then
writes nothing. Then:

- `problems` says which file and why (`ReadFailed`, `ParseFailed` or `FileTooLarge`).
- The unsaved edits are kept. `hasUnsavedChanges` stays `true`, and `modifiedOptions` still
  lists them. The options keep their last values, with the edits on top, and are locked with
  `lockReason` `TargetNotReady` (§6.4).
- Nothing can be saved while the status is `Failed`. `save()` and the edit methods (§6.7)
  return an `editResult` with `ok` `false` and the issue `TargetNotReady`, never an exception.
  `discardChanges()` still works, so the user can drop the edits, for example to restore a
  backup (§8.3).
- When the file can be read again, the core puts the edits back on top of its new content, as
  in §10.2: edits to options the other program did not change are kept quietly, and each
  option and scope that both changed becomes a conflict in `conflicts`. Then the status
  becomes `Ready`. The user resolves the conflicts and saves again (§10.2).

**`OwnFileNotLoaded`.** The app never reads the user's `hyprland.lua` (`CLAUDE.md`), so it
cannot see whether that file loads the generated `hyprconfig.lua`. When Hyprland answers that
nothing sets the options of that file (§6.8), the core adds a notice with the issue code
`OwnFileNotLoaded` to `notices`. Its `message` gives the exact line to add,
`require("hyprconfig")`, and the file it goes in: `hyprland.lua`, or `hypr-user.lua` with the
Caelestia dotfiles. For those, it also says that what is saved in HyprConfig wins over
`hypr-vars.lua` (issue [#38](https://github.com/LDC-Development/HyprConfig/issues/38)). The code
lets the UI show the line set apart from the text. The notice can be missing when the user's own
files set the same options, because then the core cannot tell. It goes away by itself: when the user
has added the line and comes back to the window, the core asks again (§6.8).

**`NewFileAtRisk`.** The target does not know a file that HyprConfig has just created, and its own
next write would replace it with the target's values. Everything saved there would be lost without
a word. Caelestia does this when `~/.config/caelestia/` did not exist when it started
(`docs/caelestia-module.md` §6). The module adds the notice after each operation that leaves such a
file (module contract §5.2). Its `message` says to restart the target before changing anything in
it. The options are in `restartOptions` too (§8.2), but "restart needed" alone does not say that
the values can be lost.

**`SetElsewhere` and `RefusedByTarget`.** The target reported an error for a line of the file that
HyprConfig writes. The core finds out with the answer about the values set outside (§6.8), and names
the option in `optionId` and the item in `path`, when the line belongs to one.

- `SetElsewhere`: the user's own files already have the same thing, such as a gesture with the same
  fingers and direction, and the target keeps that one. The `message` says which item it is, and to
  take one of the two away.
- `RefusedByTarget`: anything else.

These notices go away with the next answer without the error.

### 5.2 Version detection

The three states come from schema contract §11.1.

| Property | Type | Meaning |
|---|---|---|
| `versionState` | `Target.VersionState` | `VersionUnknown` while `Detecting`, then `VersionExact`, `VersionUntested` or `VersionUnsupported`. It stays `VersionUnknown` when a schema file of the app itself is not valid, because then no schema can be chosen: the status is `Failed`, with `SchemaInvalid` in `problems`. |
| `detectedVersion` | `string` | The version used for matching, `MAJOR.MINOR.PATCH`. Empty when none was detected. |
| `reportedVersion` | `string` | The version text exactly as the target reported it, for display and bug reports. Empty when none was detected. |
| `unsupportedReason` | `Target.UnsupportedReason` | `None`, or why the state is `VersionUnsupported`: `NotInstalled`, `NotDetected` (installed, but the version could not be read), `TooOld` (older than every schema file), `NoSchema` (the target has no schema files at all), `OldConfigFormat` (the version is supported, but the target uses its old configuration format, below). |
| `schemaMin`, `schemaMax` | `string` | The version range of the loaded schema file. `schemaMax` is empty when the range has no upper bound. Both are empty when no schema is loaded. |
| `untestedConfirmed` | `bool` | Only meaningful for `VersionUntested`: the user has confirmed this detected version. |

| Method | Returns | Meaning |
|---|---|---|
| `confirmUntestedVersion()` | `editResult` | Records the user's confirmation for `detectedVersion`. The core keeps it in its own state, never in the target's files, so the user is asked once per detected version. Refused with `NotUntested` when `versionState` is not `VersionUntested`. |

What the UI does in each state:

| `versionState` | UI |
|---|---|
| `VersionExact` | Nothing special. |
| `VersionUntested` | Shows a warning with the detected version and the schema range. Saving is refused with `UntestedVersion` until the user confirms (§8.1), and so are migrations (§11). |
| `VersionUnsupported` | The status is `Unsupported`. The UI explains why, from `unsupportedReason` and `problems`, and offers nothing to change. |

**`OldConfigFormat`.** Hyprland 0.56 still takes the old `hyprland.conf` when there is no
`hyprland.lua`. That format cannot load `hyprconfig.lua`, so nothing saved in HyprConfig would have an
effect. The core asks Hyprland which format it uses, together with the version, and refuses the old
one before the user can change anything. The message of the issue says what to do, and that Hyprland
ignores `hyprland.conf` as soon as a `hyprland.lua` exists: whoever creates an empty one loses their
key bindings. When Hyprland does not say which format it uses, the core goes on. From 0.57 on, there
is only the new format.

### 5.3 Pages, lookup and search

| Member | Type | Meaning |
|---|---|---|
| `pages` | `list<OptionPage>` | The schema's pages, in schema order (schema contract §6). Empty until `Ready`. |
| `hasMonitorScope` | `bool` | At least one option has `monitor` in `x-scopes`. The UI offers per-monitor editing only then (schema contract §7). |
| `option(id: string)` | method, returns `Option` | The option with that id, or `null`. |
| `findOptions(text: string)` | method, returns `list<Option>` | Search (below). |

**Search.** `findOptions` matches `text` against each option's title, description and
keywords, in the loaded language and in English, and against its id, ignoring case and accents.
With more than one word, every word has to match, in any order and in any of these. The options
come in this order, each group in schema order:

1. those whose title matches;
2. those that match by title, description and keywords together;
3. those that need their id to match.

The id is for people who know an option by the name it has in the target's own docs: `gaps_in`
finds `general.gaps_in`. A `:` counts as a `.`, so `general:gaps_in`, the way `hyprctl` writes
it, finds it too. The id counts last because ids also hold everyday words: `input` is in the id
of every option of `input.*`.

Hidden options (§6.5) are never returned. Advanced options are returned with `advanced` set, so
the UI applies its own "show advanced options" setting. An empty `text` returns an empty list.
Search is done in the core, not in QML: it needs the translations and the accent folding, and a
command-line tool can reuse it.

`OptionPage` and `OptionSection` are not named `Page` and `Section`: `QtQuick.Controls` exports
a `Page` type, and a bridge type with the same name would clash with it in every file that
imports both modules.

`OptionPage`:

| Property | Type | Meaning |
|---|---|---|
| `id`, `title`, `description` | `string`, constant | From the schema, translated. `description` MAY be empty. |
| `icon` | `string`, constant | An icon name from the UI's own fixed set, or empty. An unknown name means the generic icon (schema contract §6). Never a path or URL. |
| `sections` | `list<OptionSection>`, constant | In schema order. |

`OptionSection`:

| Property | Type | Meaning |
|---|---|---|
| `id`, `title`, `description` | `string`, constant | From the schema, translated. `title` and `description` MAY be empty. |
| `page` | `OptionPage`, constant | The page that holds it. |
| `options` | `list<Option>`, constant | In schema order, hidden options included. The UI filters on `hidden` and `advanced` (§6.5). |

### 5.4 Scope and monitors

The UI edits one scope at a time: global, or one monitor (schema contract §7). The scope
belongs to the target, and every `Option` of the target shows and edits values in it (§6.3).
This is enough for #20: views that show several monitors side by side read
`Option.valueIn()` and `overriddenOn` (§6.3).

| Member | Type | Meaning |
|---|---|---|
| `scopeMonitor` | `string` | `""` for the global scope, otherwise the name of the monitor being edited. Starts as `""`. |
| `setScopeMonitor(name: string)` | method, returns `editResult` | Switches the scope; `""` goes back to global. The monitor does not have to be connected. Refused with `NoMonitorScope` when `hasMonitorScope` is `false`, and with `UnsupportedMonitor` when the name fails the check of schema contract §13, rule 3. |
| `monitors` | `list<Monitor>` | Every monitor that is connected, or that has per-monitor values in the target's files or in the unsaved edits, connected or not (schema contract §7, "Monitors that are not connected"). A monitor that is disconnected while it has unsaved edits therefore stays in the list. |

`Monitor`:

| Property | Type | Meaning |
|---|---|---|
| `name` | `string` | The monitor name. |
| `connected` | `bool` | It is connected right now, also when it is turned off. |
| `supported` | `bool` | The name passes schema contract §13, rule 3. When `false`, the UI shows the monitor as unsupported, and its values cannot be edited or removed; the core leaves them alone. |
| `hasOverrides` | `bool` | The target's files, or the unsaved edits, hold per-monitor values for it. |
| `geometryKnown` | `bool` | `x`, `y`, `width` and `height` are valid. `true` only while the monitor is connected and the core can ask Hyprland (`Core.monitorsKnown`). |
| `x`, `y` | `int` | Top-left corner of the monitor in Hyprland's layout, in logical pixels, as Hyprland reports it. `0` when `geometryKnown` is `false`. |
| `width`, `height` | `int` | Size of the monitor in Hyprland's layout, in logical pixels: after scale and rotation, so monitors placed side by side touch. `0` when `geometryKnown` is `false`. |
| `description` | `string` | Its make and model, such as `Dell Inc. DELL U2720Q`. Empty when it is not known. |
| `turnedOn` | `bool` | Hyprland uses it. `false` for one that is turned off or not connected. |
| `modes` | `list<string>` | The modes it takes, in the order Hyprland gives them, each once and in the form of the format `monitor-mode`: `1920x1080@59.94`. Empty when they are not known. |
| `mode` | `string` | The mode in use, in the same form. Empty while it is not turned on. |
| `scale` | `real` | The scale in use. `1` while it is not turned on. |
| `rotation` | `int` | 0 to 7, as in Wayland: normal, 90°, 180°, 270°, and the same four mirrored. |
| `mirrorOf` | `string` | The monitor whose picture it shows, or empty. |

The geometry is for drawing the monitors where they are, as the Displays pages of KDE and GNOME
do. It is read-only: it says where Hyprland put each monitor, not a value the UI can edit. The
core keeps it up to date while Hyprland runs and emits each property's change signal. The UI
draws a monitor without known geometry apart from the picture (for example, not connected or turned
off).

`modes` to `mirrorOf` say what is in use now, whoever set it. What HyprConfig sets is in the option
`monitors` ([`hyprland-lists.md`](hyprland-lists.md), §3).

### 5.5 Edits, save and apply

| Member | Type | Meaning |
|---|---|---|
| `hasUnsavedChanges` | `bool` | Some option has unsaved edits, in any scope. |
| `modifiedOptions` | `list<Option>` | The options with unsaved edits, in any scope, in schema order. For a review before saving (§6.3, "Review across scopes"), and to say beforehand which changes need a reload or a restart (§8.2). |
| `changedOnDisk` | `bool` | A file that has unsaved edits changed on disk since the core read it. The edits will be merged on save (§10.2). |
| `save()` | method, returns `editResult` | Starts a save (§8.1). |
| `discardChanges()` | method, returns `editResult` | Drops every unsaved edit of the target, and with them every conflict. |
| `acceptChangedOwnFile()` | method, returns `editResult` | Allows the next save or migration to replace a file HyprConfig owns that changed outside the app (§10.3). |
| `restartNeeded` | `bool` | A saved change waits for a restart of the target (§8.2). |
| `restartOptions` | `list<Option>` | The options behind `restartNeeded`. |
| `readOnlyFiles` | `list<string>` | Display names of the target's files that the core cannot write (§6.4). Usually empty. |
| `operationFinished(result: operationResult)` | signal | An operation ended (§9.3). |
| `reloadedFromDisk(files: list<string>)` | signal | The core read files again after another program changed them (§10.1). `files` holds display names. |

The other members of `Target` are in §5.6, §5.7, §8.3 (backups), §8.4 (trying a change), §10
(conflicts) and §11 (migrations).

### 5.6 What the target offers

For the pickers of two formats (schema contract §5.3). The core asks the running program for them
together with the values set outside (§6.8). Both lists are empty when it does not answer.

| Property | Type | Meaning |
|---|---|---|
| `inputDevices` | `list<inputDevice>` | For `input-device`. Each has a `name` and a `kind`: `mouse`, `touchpad` or `keyboard`. |
| `globalShortcuts` | `list<globalShortcut>` | For `global-shortcut`. Each has a `name`, such as `caelestia:launcher`, and a `description`, which MAY be empty. |

Hyprland does not say which mice are touchpads. The core goes by the name, so the user can still pick
another kind.

`readyCommands()` is a method that returns a `list<commandChoice>` (§4.2): commands for what people often
want, such as the volume or a picture of the screen. They are fixed text in the code of the target's
module, and only those whose programs are installed are there. As with any other command, the user
confirms the one that they pick (§8.5).

### 5.7 The files that HyprConfig writes

| Property | Type | Meaning |
|---|---|---|
| `generatedFiles` | `list<generatedFile>` | The files of the target that only HyprConfig writes, such as `hyprconfig.lua`. Empty for a target without one. |

`generatedFile` is a value type:

| Field | Type | Meaning |
|---|---|---|
| `name` | `string` | Display name, such as `~/.config/hypr/hyprconfig.lua`. |
| `state` | `GeneratedFile.State` | `Written`: as HyprConfig left it. `Changed`: something else changed it (§10.3). `Missing`: it is not there. `Unreadable`: it can't be read, or is too large. |
| `text` | `string` | What is in the file now. Empty when it is `Missing` or `Unreadable`. |
| `sensitive` | `bool` | HyprConfig wrote a value of a `sensitive` option into it. The UI covers the text until the user asks to see it, and never logs it. |

It is for looking only: nothing on the bridge changes it. The core reads the file again when it
changes. The text is not what the next save would write.

---

## 6. `Option`

One object per option id of the loaded schema. Everything in §6.3 and §6.4 refers to the
target's current scope (§5.4) and changes when the scope changes.

### 6.1 Identity

| Property | Type | Meaning |
|---|---|---|
| `id` | `string`, constant | The option id (schema contract §3). For lookups and tests. The UI never shows it in place of the title. |
| `title`, `description` | `string`, constant | Translated, with English as the fallback (schema contract §10). `description` MAY be empty. |
| `keywords` | `list<string>`, constant | Search words: translated ones, then the English ones. |
| `page`, `section` | `OptionPage`, `OptionSection`, constant | Where the option is placed. |
| `target` | `Target`, constant | The target it belongs to. |

### 6.2 What the schema says

| Property | Type | Meaning |
|---|---|---|
| `schema` | `ValueSchema`, constant | The value's schema, with `$ref` resolved (§7). |
| `scopes` | `list<string>`, constant | The option's `x-scopes`, e.g. `["global", "monitor"]`. |
| `applyMode` | `Option.Apply`, constant | `Live`, `Reload` or `Restart`, from `x-apply` (schema contract §8). |
| `advanced` | `bool`, constant | `x-advanced`. |
| `sensitive` | `bool`, constant | `x-sensitive` (§6.6). |
| `defaultFromTarget` | `bool`, constant | `x-defaultFromTarget` (§6.3). |
| `readOnly` | `bool`, constant | The schema's `readOnly` at the root of the option. |
| `executes` | `bool`, constant | The option itself is a command field (`x-executes` at the root, §6.6). |
| `deprecated` | `bool`, constant | The schema's `deprecated`. |
| `tryFirst` | `bool`, constant | `x-tryFirst`: a change is tried before it is saved (§8.4). |
| `joins` | `bool`, constant | The option is in a location that joins (schema contract §9.1): its items come on top of what the user's own files have (§6.9). |
| `deprecationMessage` | `string`, constant | `x-deprecation.message`, translated, or empty. |
| `replacement` | `Option`, constant | The option named by `x-deprecation.replacement`, or `null`. |
| `since`, `until` | `string`, constant | `x-since` and `x-until`, or empty. |
| `defaultValue` | `var`, constant | The schema's `default`. With `defaultFromTarget` it is only an example. |

Bridge version 1 has no "new" flag for options with a recent `x-since` (schema contract
§11.2). One can come later as an additive change (§19).

### 6.3 Values in the current scope

Inheritance follows schema contract §7: the effective value is the first one present among
monitor, global, set outside HyprConfig (§6.8) and default.

| Property | Type | Meaning |
|---|---|---|
| `inScope` | `bool` | The option can have its own value in the current scope: `x-scopes` lists `global` (global scope) or `monitor` (a monitor scope). |
| `isSet` | `bool` | The option has a value in the current scope: a key in the file or an override, including unsaved edits. An override equal to the inherited value is still set (schema contract §7, "Presence matters"). |
| `value` | `var` | The value in the current scope when `isSet`, otherwise `undefined`. |
| `effectiveValue` | `var` | What applies in the current scope after inheritance. `undefined` when nothing is set and `defaultFromTarget` is `true`: the target works the value out itself. |
| `effectiveSource` | `Option.Source` | Where `effectiveValue` comes from: `FromScope` (set in the current scope), `FromGlobal` (inherited from the global value, monitor scope only), `FromOutside` (set outside HyprConfig, §6.8), `FromDefault` (the schema's default), `FromTarget` (worked out by the target, with `defaultFromTarget`) or `NotSetHere` (HyprConfig does not set it, and the core cannot tell whether something else does, §6.8). |
| `outside` | `Option.Outside` | Whether something outside HyprConfig sets the option: `NotSetOutside`, `SetOutside` or `OutsideUnknown` (§6.8). |
| `outsideValue` | `var` | The value set outside HyprConfig when `outside` is `SetOutside`, otherwise `undefined`. |
| `overriddenOn` | `list<string>` | The monitors that have an override for this option. |
| `savedValue` | `var` | The value in the current scope as it is in the files, ignoring unsaved edits. `undefined` when the files do not set it. |
| `isModified` | `bool` | The option has unsaved edits in the current scope. |
| `isModifiedInAnyScope` | `bool` | The option has unsaved edits in some scope. |
| `modifiedScopes` | `list<string>` | The scopes in which the option has unsaved edits: `""` for global, otherwise a monitor name. Empty when there are none. |

| Method | Returns | Meaning |
|---|---|---|
| `valueIn(monitor: string)` | `var` | The value set in that scope (`""` is global), or `undefined`. Not bindable: for views that show several monitors side by side. |
| `savedValueIn(monitor: string)` | `var` | The value in that scope (`""` is global) as it is in the files, ignoring unsaved edits, or `undefined` when the files do not set it. Not bindable, like `valueIn()`. |
| `isSetIn(monitor: string)` | `bool` | Whether that scope sets the option. |

With `defaultFromTarget` and nothing set, the UI shows "set by the target", with
`defaultValue` as an example, and never presents `defaultValue` as the effective value
(schema contract §8).

**Review across scopes.** `savedValue` and `isModified` cover the current scope only.
`modifiedScopes` says in which scopes the option has unsaved edits, and `savedValueIn()` gives
the saved value of any scope. A "review changes" screen therefore does not switch the scope:
for each option in `Target.modifiedOptions`, it lists the scopes in `modifiedScopes` and shows
`savedValueIn(scope)` next to `valueIn(scope)`.

### 6.4 What the user can do

| Property | Type | Meaning |
|---|---|---|
| `editable` | `bool` | The option itself is not locked in the current scope. `false` when `lockReason` is not `NotLocked`. Nested fields can still be locked one by one (§7: `readOnly`, `executes`). |
| `lockReason` | `Option.LockReason` | Why the option cannot be edited: `NotLocked`, `ReadOnly`, `Command` (the option is a command field), `NotInScope`, `NotAvailable` (hidden by the version range, §6.5), `TargetNotReady`, `FileReadOnly` (below). The UI turns it into an explanation on screen. Schema contract §13, rule 4 requires one for commands. |
| `resettable` | `bool` | `reset()` would be accepted: the option is set, editable, and holds no command field anywhere (`schema.containsExecutes` is `false`; schema contract §13, rule 4). |

**A file that cannot be written.** Some users keep their configuration in a place that no program
may change. With NixOS, for example, `shell.json` can be a link into the Nix store. The core finds
this out each time it reads the files. After following links, a file is read-only when the user may
not write it, or may not write in its folder, where the core replaces it. For a file that does not
exist, the folder counts where it would be created, or the nearest one above it that exists. Then:

- `Target.readOnlyFiles` has its display name, so the UI can explain it once and not on every
  option.
- An option whose value in the current scope belongs in that file has the `lockReason`
  `FileReadOnly`. Its value is shown as usual, and edits and `reset()` are refused with the issue
  `FileReadOnly`. `revert()` still works.
- The status stays `Ready`, and options in other files can be edited.
- A save, a restore or a migration that would write such a file ends with `Failed` and
  `FileReadOnly`, and nothing is written.

This can change at any moment, so a save can still end with `WriteFailed`.

### 6.5 Hidden, disabled, advanced

This maps the table "Hidden or disabled" in schema contract §8 to properties. The core
evaluates every rule. The UI only reads the result.

| Property | Type | Meaning |
|---|---|---|
| `hidden` | `bool` | The UI MUST NOT show the option. `true` when the detected version is outside `x-since`/`x-until`, or when the option is `deprecated` and the user's files do not set it in any scope. |
| `advanced` | `bool`, constant | Shown only when the user chooses to see advanced options. This is UI state; the core does not keep it. |
| `disabled` | `bool` | `x-when` is false in the current scope. The option is shown greyed out. |
| `disabledBy` | `list<Option>` | The options its `x-when` refers to, for the hint that names them. Empty when the option has no `x-when`. |
| `disabledHint` | `string`, constant | When the option has an effect, in a sentence of the schema (`x-whenHint`), translated. Empty when the schema has none: the hint then names the options in `disabledBy`. |
| `ineffective` | `bool` | `disabled` and `isSet`: the value is set but has no effect while the condition is false. The UI says so (schema contract §8). |

A disabled option keeps its value and can still be edited. A section whose options are all
hidden is not shown; the UI works this out from the properties above.

### 6.6 Values that need care

- **Sensitive values** (`sensitive`): `value` holds the real value, because the user can
  reveal it. The UI masks it until the user reveals it. The core never puts it in a message,
  a log or an export (schema contract §8 and §13, rule 9). The UI MUST NOT log option values
  at all, sensitive or not (`console.log` and the like).
- **Command fields** (`executes` on the option, or `schema.executes` on a nested field): the
  UI shows the value and a note that it can only be changed by editing the target's file. The
  core refuses every edit of a command field with `Command`. When a part of the value
  contains command fields (`containsExecutes` on its schema node), the core refuses with
  `CommandInside` anything that would replace, create, delete or move them: `set` or `setAt`
  on that part, and adding, removing, moving or renaming items or entries in it. The fields
  next to a command stay editable one by one with `setAt`, but only when the option is set in
  the current scope (`isSet`). When it is not, the edit would write the whole inherited value
  (schema contract §12, rule 1), so the core refuses it with `CommandInside` if that value holds
  a command. `editable` is still `true` then, because the lock depends on the value and not on
  the option. `reset()` is refused for any option whose `schema.containsExecutes` is `true`
  (`Command` when the option itself is a command field). The UI explains this next to the list
  or option instead of only disabling the controls (schema contract §13, rule 4).
- **Invalid values from the user's files** (schema contract §12, rule 6):

  | Property | Type | Meaning |
  |---|---|---|
  | `invalid` | `bool` | The value in the current scope, or a part of it, does not match the schema. |
  | `problems` | `list<issue>` | What is wrong, each with its path inside the value (§6.7). |

  `value` and `effectiveValue` hold the value exactly as it was read, even when its type is
  wrong. When `problems` has a `WrongType` issue with an empty path, the whole value has the
  wrong type: the control MUST NOT try to edit it, shows it as plain text, and offers
  `reset()` when `resettable`. The core never fixes such a value on its own.
- **Values that the target interprets**: `path`, `icon-name`, `regex` and command values are
  text. The UI never passes any value to something that loads or opens it (`Image.source`,
  `Loader.source`, `FontLoader.source`, `Qt.openUrlExternally`, `XMLHttpRequest`, and so on),
  so a value such as `https://…` never turns into a network request (schema contract §13,
  rule 8).
- **Enums read without regard to case** (`x-enumCaseInsensitive`): `value` keeps the spelling
  that was read. `schema.enumIndexOf(value)` gives the matching entry to show as selected
  (§7).

### 6.7 Editing

Every edit method but `revertIn()` acts on the current scope. Each one validates the change and
returns an `editResult` (§9.2). On failure nothing changes. On success the edit is kept in memory
as an unsaved change and the option's properties update.

**Paths.** A path is a JavaScript array that points inside the option's value. A string is a
group field or a map key, and a number is a list index (counted from 0, at the item's current
position). An empty array is the whole value. Examples from the test schema
(`tests/data/schemas/example_shell`): in the list option `panel.entries`, `[2, "id"]` is the
`id` field of the third item; in `idle.steps`, `[1, "action", 1]` is the second string of the
second step's action (`"--now"` in the default value); in the group option `panel.margins`,
`["top"]` is the `top` field. Issues use the same paths.

| Method | Meaning |
|---|---|
| `set(value: var)` | Replaces the whole value in the current scope. Sets it when it was not set (at a monitor scope, this creates an override). |
| `setAt(path: list, value: var)` | Replaces the part of the value at `path`. The parent MUST exist. |
| `insertAt(listPath: list, index: int, value: var)` | Inserts an item into the list at `listPath`. `index` equal to the list's length appends. `value` MUST be a complete, valid item. |
| `removeAt(path: list)` | Removes a list item, a map entry, or a group field that is not `required`. |
| `move(listPath: list, from: int, to: int)` | Moves a list item. Refused with `NotOrdered` when the list's schema is not `ordered`. |
| `addEntry(mapPath: list, key: string, value: var)` | Adds a map entry. Refused with `DuplicateKey` when the key exists. |
| `renameKey(mapPath: list, oldKey: string, newKey: string)` | Renames a map entry. It keeps its unknown fields under the new key (schema contract §5.5). |
| `reset()` | Removes the value from the current scope: the key at global scope, the override at a monitor scope (schema contract §12, rule 2). |
| `revert()` | Drops this option's unsaved edits in the current scope, back to `savedValue`. Not the same as `reset()`. |
| `revertIn(monitor: string)` | The same for any scope (`""` is global), without switching to it. For the review across scopes (§6.3), which lists the scopes in `modifiedScopes`. Where the option has no unsaved edits, nothing changes and `ok` is `true`. |

| Helper | Returns | Meaning |
|---|---|---|
| `schemaAt(path: list)` | `ValueSchema` | The schema node for the part of the value at `path`, or `null`. It follows the schema, not the current value (below). |

`schemaAt()` walks the schema tree only. A number (0 or more) leads to `items`, whatever the
index, so an index past the end of the current list still has a node. A string leads to the
field of that name in a group, or to `entries` in a map, whatever the key. In an `AnyType`
that lists `array-of-string`, a number leads to its `items` (§7). The result is `null` only
when no value at `path` can exist under the schema: a field the group does not have, a step
that does not fit the node (a string on a list, a number on a group or map), or any step past
a scalar. So on `idle.steps`,
`schemaAt([0, "action", 1])` is the same node as `schemaAt([1, "action", 1])`, even though the
first step's action is a string. Whether the current value has that part is what
`Core.valueAt()` says.

Rules:

- **Why paths and not whole values.** For unknown fields in list items, the core matches each
  item by its original position and follows the moves the user makes (schema contract §12,
  rule 3). Command fields are read-only one by one (schema contract §13, rule 4). Both need to
  know exactly what the user changed. A whole new array would not say whether an item moved
  or was edited.
- **New items and entries.** The UI builds the item in a form of its own, starting from
  `schemaNode.newValue()` (§7), and calls `insertAt` or `addEntry` once the item is complete
  and valid. This follows principle 5.
- **Numbers.** QML has a single number type. For an `integer` field the core accepts a whole
  number and refuses anything else with `WrongType`. For `x-anyType`, the rule in schema
  contract §5.8 picks the type.
- **Colors** are sent in HyprConfig's form (§4, `fromColor`).
- **What gets validated.** An edit is checked against the schema for every part it changes,
  and for the rules of the containing list, group or map (such as `maxItems`, `uniqueItems`
  and `required`). Parts the user did not touch and that were already invalid in the file are
  kept as they were read, and stay in `problems` (§16, item 1).
- **Disabled options** (`disabled`) can be edited: they keep and write their value (schema
  contract §8).
- **While the target is busy** (§9.3), every edit is refused with `Busy`.

**Nested controls and bindings.** A QML binding only updates when a property it reads changes.
It does not see what a method reads inside C++. A control for a nested field therefore reads
its part through the property, with the pure helper:

```qml
value: Core.valueAt(option.effectiveValue, path)
```

and not through a method that hides the dependency. The list, group and map editors are built
from these pieces: `schemaAt()` for the schema of a part, `Core.valueAt()` for its value, and
`ValueSchema.newValue()` for a new item or entry.

### 6.8 Values set outside HyprConfig

The user can also set Hyprland's options in their own Lua files, which the app never reads
(`CLAUDE.md`), and other programs can set them while Hyprland runs. So an option that
HyprConfig does not set may still not have its default. For a target with `hasOutsideConfig`,
the core asks the running program which options are set and to what.

| `Option.Outside` | Meaning |
|---|---|
| `NotSetOutside` | Nothing outside HyprConfig sets the option. Always the case when `hasOutsideConfig` is `false`. |
| `SetOutside` | Something outside HyprConfig sets it, to `outsideValue`. The core does not know what: the user's own files, or another program for a while. |
| `OutsideUnknown` | The core cannot tell. |

When neither the current scope nor the global one sets the option:

| `outside` | `effectiveSource` | `effectiveValue` | The UI shows |
|---|---|---|---|
| `SetOutside` | `FromOutside` | `outsideValue` | The value, and that it is set outside HyprConfig. |
| `NotSetOutside` | `FromDefault` or `FromTarget` | As in §6.3 | The default, or "set by the target". |
| `OutsideUnknown` | `NotSetHere` | `defaultValue`, or `undefined` with `defaultFromTarget` | "Not set here", with `defaultValue` as an example, never as the value in use. |

**When the core cannot tell.** `outside` is `OutsideUnknown`:

- until the first answer arrives, and whenever the program does not answer;
- when the program may not be using the current files: a reload that failed, or that left
  errors in its configuration;
- for an option that HyprConfig's own file sets. The program reports one value per option and
  not where it comes from, so the core cannot tell HyprConfig's value from the user's;
- when the answer for that option cannot be used (below).

The first two are about the whole target: `outsideConfigKnown` is then `false`, so the UI can
explain it once instead of on every option.

**What follows from this:**

- **`reset()` does not promise the default.** It stops setting the option in HyprConfig, and a
  value set outside can apply again. If HyprConfig's file sets the option, the core cannot say
  what comes back: `effectiveSource` is `NotSetHere` until the change is saved and the program
  has loaded the new file. With `hasOutsideConfig`, the UI offers `reset()` whenever
  `resettable` is `true`, even for a value equal to the default, and does not call it
  "Default". Someone who wants the default for sure sets it: `set(defaultValue)`.
- **An option that is only set outside has nothing to reset** (`resettable` is `false`). With
  `defaultFromTarget`, the UI does not offer to let the target choose, because HyprConfig cannot
  undo what is set outside.
- **Unsaved edits do not change `outside`.** For the value before an edit, the UI shows
  `savedValue` when there is one, then `outsideValue`, and the default only with `NotSetOutside`.
- **`x-when` uses `effectiveValue`,** so values set outside count. With `NotSetHere` it uses the
  default, so `disabled` can be wrong until the program answers. The option can still be edited.
- **Editing a part** of a group, list or map starts from `effectiveValue` and writes the whole
  value (schema contract §12, rule 1). With `NotSetHere` the other parts are the defaults, and
  they replace what is set outside. The UI shows the whole value before saving.

**When the core asks:** once the target is `Ready`, after every operation (§9.3), when the reload has
finished, and each time the user comes back to the app's window, because they may have changed their
own files meanwhile. Between those moments, it does not notice when the program reloads its
configuration: Hyprland says so on a socket, and HyprConfig opens none (module contract,
[`module-interface.md`](module-interface.md), §6, rule 3). Asking never delays `Ready` and never
sets `busy`. New answers arrive through the change signals of the properties.

**Reading the answers.** They are text from another program, so the core treats them as
untrusted:

- It runs the module's fixed call with an argument list, never through a shell. The only
  variable parts are the names of options from the schema's `storage`, already validated.
- Every call has a size limit and a time limit.
- An answer counts only if it is strict JSON (a repeated name is refused), has exactly the
  expected members and names the option that was asked for. Its value is converted to the
  option's type and validated against the schema like a value from a file. Otherwise the option
  is `OutsideUnknown`. The core never guesses or repairs an answer.
- `outsideValue` follows §6.6 like any other value: masked when `sensitive`, shown as plain
  text, and never in a message or a log.

### 6.9 Lists that join

Some lists do not replace what the user's own files have: a shortcut of HyprConfig comes next to theirs.
For such an option (`joins`):

- `value` and `effectiveValue` are HyprConfig's own list, and nothing else. `outside` is always
  `NotSetOutside`.
- Where the target can list what it has, the core gives what is set elsewhere:

  | Property | Type | Meaning |
  |---|---|---|
  | `itemsOutsideKnown` | `bool` | The target can list them, and answered. `false` for any other option. |
  | `itemsOutside` | `list<var>` | What is set outside HyprConfig, each in the form of an item of the option, with only the fields that the target tells. |

- They are for looking and for comparing. They come from another program, so the UI shows them as plain
  text, and never writes one into the list by itself.
- `reset()` takes away HyprConfig's list. What is set elsewhere stays.

---

## 7. `ValueSchema`

A tree of constant objects that describes a value, with `$ref` resolved. The root is
`Option.schema`. Lists, groups, maps and `AnyType` nodes that list `array-of-string` have child
nodes. Properties that do not apply to a node's kind are `undefined`, empty or `false`.

| Property | Type | Meaning |
|---|---|---|
| `kind` | `ValueSchema.Kind` | `Boolean`, `Integer`, `Number`, `String`, `List`, `Group`, `Map` or `AnyType`. |
| `name` | `string` | The field name, for a field of a group. Empty otherwise. |
| `required` | `bool` | The field is in its group's `required`. |
| `title`, `description` | `string` | Translated (schema contract §10, nested keys). MAY be empty. |
| `defaultValue` | `var` | The node's `default`, or `undefined`. |
| `readOnly`, `deprecated` | `bool` | The annotations of this node. `readOnly` is also `true` on every node below a node that has it. |
| `executes` | `bool` | This node is a command field (`x-executes`), or lies inside one: every node below a command field has `executes` `true` too. A control for one item of a command list, such as an item of `idle.lock_command`, therefore checks only its own node and is locked like the list (schema contract §13, rule 4). |
| `containsExecutes` | `bool` | This node or any node below it is a command field. |
| `enumValues` | `list<var>` | The allowed values, or empty when the node has no `enum`. |
| `enumLabels`, `enumDescriptions` | `list<string>` | Translated, same order as `enumValues`. `enumDescriptions` MAY be empty. |
| `enumCaseInsensitive` | `bool` | `x-enumCaseInsensitive`. |
| `format` | `ValueSchema.Format` | `NoFormat`, `Color`, `Path`, `FontFamily`, `IconName`, `MonitorName`, `Workspace`, `Identifier`, `HyprlandOption`, `Regex`, `KeyCombination`, `MonitorMode`, `MonitorPosition`, `InputDevice`, `GlobalShortcut`, `EnvironmentValue`, `XkbLayouts`, `XkbVariants`, `XkbOptions` or `Command` (schema contract §5.3). |
| `alpha` | `bool` | For colors: the value has an alpha channel (`x-alpha`). |
| `minimum`, `maximum` | `var` | The lower and upper bound, or `undefined`. The core folds `exclusiveMinimum` and `exclusiveMaximum` into these. |
| `minimumExclusive`, `maximumExclusive` | `bool` | The bound itself is not allowed. |
| `step` | `var` | `x-step`, or `undefined`. |
| `unit` | `ValueSchema.Unit` | `NoUnit`, `Px`, `Pt`, `Ms`, `S`, `Min`, `Percent`, `Degrees` or `Hz`. A label only (schema contract §5.7). |
| `minLength`, `maxLength` | `int` | For strings, and for an `AnyType` that lists `string` or `array-of-string` (below). `maxLength` is always set there: at most 4096. |
| `items` | `ValueSchema` | For a list, the schema of every item. For an `AnyType` that lists `array-of-string`, the node of one item of that list (below). |
| `minItems`, `maxItems` | `int` | For a list, and for an `AnyType` that lists `array-of-string`. |
| `uniqueItems`, `ordered` | `bool` | For a list: `uniqueItems`, and `x-ordered` (the UI offers reordering). An `AnyType` that lists `array-of-string` has `ordered`, but never `uniqueItems` (below). |
| `itemKey` | `string` | For a list of groups: `x-itemKey`, or empty. |
| `uniqueBy` | `list<string>` | For a list of groups: `x-uniqueBy`, or empty. |
| `fields` | `list<ValueSchema>` | For a group: one node per field, in `x-order`. |
| `entries` | `ValueSchema` | For a map: the schema of every entry's value. |
| `keyFormat` | `ValueSchema.Format` | For a map: the key format (`Identifier` when the schema sets none). |
| `keyMinLength`, `keyMaxLength` | `int` | For a map's keys. |
| `minEntries`, `maxEntries` | `int` | For a map: `minProperties` and `maxProperties`. |
| `anyTypes` | `list<string>` | For `AnyType`: the listed type names in order, from `boolean`, `integer`, `number`, `string`, `array-of-string` (schema contract §5.8). |

**`AnyType` nodes.** An `AnyType` node carries every bound and flag that its listed types can
use (schema contract §5.8): `minimum`, `maximum`, `minimumExclusive`, `maximumExclusive`,
`step` and `unit` for `integer` and `number`; `minLength` and `maxLength` for `string` and for
each item of `array-of-string`; `minItems`, `maxItems` and `ordered` for `array-of-string`.
Each one applies only when the current value has the matching type (`typeOf()`, below): for a
string value, `maxItems` means nothing. `uniqueItems` is always `false`, because schema
contract §5.8 does not allow it there.

When `array-of-string` is listed, `items` is the node of one item of that list, as for any
list. It has the kind `String`, the format `NoFormat`, and the `minLength` and `maxLength` of
the `AnyType` node. Its `readOnly` and `executes` are those of the `AnyType` node, because
schema contract §5.8 applies them to the value as a whole, items included. It has no enum
values, title, description or default: schema contract §5.8 allows none of them for the
items. `schemaAt()` (§6.7) returns this node for a path to an item of such a list: in the
test schema, `schemaAt([1, "action", 1])` on `idle.steps` is the node for `"--now"` in the
default value.

Pure helpers (they read only their arguments, so they are safe in bindings):

| Helper | Returns | Meaning |
|---|---|---|
| `field(name: string)` | `ValueSchema` | For a group: the field's node, or `null`. |
| `fieldsFor(value: var)` | `list<ValueSchema>` | For a group: the `fields` that count for this value of it, by their `x-when` (schema contract §5.5). The UI shows only these. |
| `enumIndexOf(value: var)` | `int` | The index in `enumValues` that `value` matches (with case folding when `enumCaseInsensitive`), or `-1`. |
| `typeOf(value: var)` | `string` | For `AnyType`: the listed type that `value` is, by the rule of schema contract §5.8, or empty when it is none of them. |
| `itemLabels(list: var)` | `list<string>` | For a list: one label per item, from `itemKey`, numbered when values repeat ("spacer (1)", "spacer (2)"; schema contract §5.5). Empty strings when the list has no `itemKey`. |
| `newValue()` | `var` | A starting value for a new item, entry or value: defaults filled in from the schema (schema contract §5.5), the first listed type for `AnyType`. Command fields are never filled, and neither are the fields of a group that do not count (`fieldsFor()`). It MAY be incomplete, for example when a required field has no default. |

---

## 8. Saving, applying and undo

### 8.1 Saving

`Target.save()` checks the preconditions at once and returns an `editResult`:

- `ok` is `true`: the save started. `busy` becomes `true`, and `operationFinished` follows.
- `ok` is `false`: nothing started. The issues say why: `TargetNotReady`, `Busy`,
  `NothingToSave`, `UnresolvedConflicts` (§10.2), `UntestedVersion` (§5.2), `NotTried` (§8.4) or
  `CommandNotConfirmed` (§8.5).

Then the core, for every file the save would write:

1. **Checks for outside changes** (schema contract §12, rule 8). If a file the target owns
   changed since the core read it, nothing is written. The core reads the file again, puts the
   unsaved edits back on top, and finishes with outcome `ChangedOnDisk` (§10.2). If the file
   can no longer be read safely, the save finishes with outcome `Failed` and the issue that
   says why (`ReadFailed`, `ParseFailed` or `FileTooLarge`), and the status becomes `Failed`
   (§5.1). If a file HyprConfig owns is not as the app left it (§10.3), and the user has not
   accepted that with `acceptChangedOwnFile()`, the save finishes with outcome
   `NeedsConfirmation` and the issue `OwnFileChanged` (§10.3).
2. **Makes one backup** of every file it is about to write. If the backup fails, nothing is
   written, and the outcome is `Failed` with `BackupFailed`.
3. **Writes** each file, each one replaced as a whole and never left half-written. If a write
   fails, the core puts back, from the backup it just made, the files it had already written,
   and finishes with outcome `Failed` and `WriteFailed`.
4. **Applies** the change (§8.2) and finishes with outcome `Done`.

A save covers every scope with unsaved edits, not only the current one.

Before step 2, the core checks every new value once more, as the edits did (§16, item 1). When
something is wrong, nothing is written, the edits stay, and the outcome is `Failed`, with an issue
for each problem that names its option. `BadPath` says here that the file has something other than an
object where the path of the option goes through, such as `"panel": 5` for `panel.size`. Writing the
value would drop what is there, so the user has to correct the file or drop the edit.

### 8.2 How live, reload and restart reach the UI

`x-apply` (schema contract §8) says how a saved change takes effect.

| `Option.applyMode` | After a save |
|---|---|
| `Live` | The target picks up the change by itself. Nothing to show. |
| `Reload` | The core asks the target to reload once per save, through the module's fixed IPC call (never a command from a schema). `operationResult.reload` says whether it worked. |
| `Restart` | The target has to be restarted; for Hyprland this means a new session. The option is added to `Target.restartOptions`, and `restartNeeded` becomes `true`. |

- **Before saving**, the UI can show which edits will need a reload or a restart: each option
  in `modifiedOptions` has its `applyMode`.
- **A file the target does not read yet.** Sometimes the target only reads a file after it
  restarts: Caelestia does not see a file in a folder that did not exist when it started. The
  module says so (`needRestart`, module contract §5.2), and the options that the operation changed
  in that file go to `restartOptions` too, whatever their `applyMode`. So `applyMode` says what a
  change of the option usually needs, and `restartOptions` what waits for a restart now. When the
  target could also write over the file before that, the notice `NewFileAtRisk` says so (§5.1).
- **After saving**, `operationResult.reload` is `ReloadNotNeeded`, `ReloadDone` or
  `ReloadFailed`. When it failed, the result's issues say why (the issue code `ReloadFailed`,
  e.g. because Hyprland is not running), and
  the saved values apply the next time the target starts. The save itself still succeeded.
- `restartNeeded` and `restartOptions` stay until the core sees that the target was restarted
  (when the module can tell) or the app quits.

### 8.3 Backups and undo

The core keeps backups and offers them to the UI. Where they are stored, how many are kept and
which files they hold are decided in #14, and the bridge does not depend on that.

| Member | Type | Meaning |
|---|---|---|
| `backups` | `list<Backup>` | The target's backups, newest first. |
| `canUndo` | `bool` | `backups` is not empty, the target is not busy, and there are no unsaved edits. |
| `undoLastSave()` | method, returns `editResult` | Restores the newest backup. The same as `restoreBackup(backups[0].id)`. |
| `restoreBackup(id: string)` | method, returns `editResult` | Starts a restore. Refused with `UnsavedChanges` while there are unsaved edits (the UI offers to discard them first), `Busy`, or `NoSuchBackup`. Allowed when the status is `Ready` or `Failed`. |

`Backup`:

| Property | Type | Meaning |
|---|---|---|
| `id` | `string` | Opaque, stable while the backup exists. |
| `time` | `date` | When it was made. |
| `reason` | `Backup.Reason` | The operation that made it: `Save`, `Restore` or `Migrate`. |
| `files` | `list<string>` | Display names of the files it holds, e.g. `~/.config/caelestia/shell.json`. Plain text. QML never opens them. |

A restore works like a save: it first backs up the current files (reason `Restore`), then
writes the backup's files back, reads them again, applies the result as in §8.2, and ends with
`operationFinished`. Because a restore backs up first, undoing a restore is restoring the
backup it made: "undo" after an undo is a redo. The content of a backup never reaches QML: it
can hold sensitive values.

### 8.4 Trying a change

A wrong mode can leave a monitor without a picture, and then the user can't undo it. So an option with
`tryFirst` is tried before it is saved. The core does the counting and takes the change back, so it
also goes away when the window can't be seen or used.

| Member | Type | Meaning |
|---|---|---|
| `trying` | `bool` | The target is using a change that is not saved. |
| `trySecondsLeft` | `int` | How long until the core takes it back. `0` when nothing is being tried. |
| `tryChanges()` | method, returns `editResult` | Tries the unsaved edits of every option with `tryFirst`. |
| `keepTried()` | method, returns `editResult` | The user wants to keep them: starts a save. |
| `stopTrying()` | method, returns `editResult` | Takes them back now. |
| `tryEnded(kept: bool, issues: list<issue>)` | signal | It is over: kept, or taken back. |

1. `tryChanges()` is refused with `TargetNotReady`, `Busy`, `NothingToTry` (no such edits),
   `UnresolvedConflicts`, `UntestedVersion` or `CommandNotConfirmed` (§8.5). Otherwise `trying` and
   `busy` become `true`, and the module gives the values to the target. **No file is written.**
2. When the target takes them, the core counts down from 15 seconds. When it does not, the core takes
   back what it can and emits `tryEnded(false, …)` with `TryFailed`.
3. `keepTried()` ends the countdown, emits `tryEnded(true, [])` and starts a save of all unsaved edits
   (§8.1).
4. `stopTrying()`, or the end of the countdown, makes the target load its files again, and
   `tryEnded(false, [])` follows. The edits stay, still not saved.

- **`save()` is refused with `NotTried`** while an option with `tryFirst` has an unsaved edit that the
  user has not kept from a trial. An edit that they kept counts until it changes again. So a save that
  asks something first (`NeedsConfirmation`) does not need another trial.
- When the user drops such a kept edit before it is saved, the core takes it back from the target.
- While `trying`, `keepTried()` and `stopTrying()` are the only calls that are not refused with `Busy`.
- An undo is not tried: it goes back to files that were in use before.
- An item that was removed from the list can't be tried. The save takes it out of the file.
- If the app ends in the middle, the change stays in use until the target loads its files again, at the
  latest when it restarts.
- A general control MUST NOT edit an option with `tryFirst`. Only a page that offers the trial does. Until
  there is one, the schema marks the option `readOnly`.

### 8.5 Commands that the user chose

A command in a field with the format `Command` runs on the user's computer. So nothing is written before
they have seen all of it and said yes. This holds for each way to choose one: typed, picked from the
installed programs, or picked from the ready-made ones.

| Member | Type | Meaning |
|---|---|---|
| `commandsToConfirm()` | method, returns `list<chosenCommand>` | The commands that keep a save from starting: those that it would put into the file, and that the user has not confirmed. Each of them once. |
| `confirmCommands(commands: list<chosenCommand>)` | method, returns `editResult` | The user saw these commands whole, and wants them. Refused with `TargetNotReady`, with `Busy`, and with `CommandNotConfirmed` when one of them is not in `commandsToConfirm()` now. Then none of them counts. |

`chosenCommand` is a value type:

| Property | Type | Meaning |
|---|---|---|
| `command` | `string` | All of it. |
| `option` | `Option` | The option it is in. |
| `item` | `int` | The index of its item in the option's list. |
| `onLockScreen` | `bool` | It also works while the screen is locked. The UI MUST say so. |

1. `save()`, `tryChanges()` and `applyMigrations()` are refused with `CommandNotConfirmed` while
   `commandsToConfirm()` has something.
2. The UI shows each of these commands, asks, and gives the same list to `confirmCommands()`. Then it
   does the same again.

- **What a yes is for:** one text in one option. It holds for the same text in another place of the
  list, on other keys or with another note. It does not hold for any other text, and not once the
  command also works on the lock screen, unless it did when the user said yes.
- **What the target's file already runs needs no new yes.** The core makes the lines of the saved items
  again and looks for them in the file. This only counts while the file is as HyprConfig wrote it
  (§10.3). When something else changed it, or it is gone, the core asks about all of its commands.
- **The app's own state is no yes.** It is a file like any other. A command that is only there is one
  that the user never saw, so the next save asks about it, also when it is for another option.
- A yes holds until the next save, migration or undo has written, or until `discardChanges()`.
- An item that is not written, such as one that is turned off, needs no yes until it is.
- Right before it writes, the core checks every command again, for a save and for a migration. With one
  that is not confirmed, such as when something else changed the file in the meantime, nothing is
  written, and the outcome is `Failed` with `CommandNotConfirmed`.
- An undo does not ask: it brings back a backup as it was.
- The core never runs a command.

---

## 9. Results and errors

### 9.1 `issue`

| Field | Type | Meaning |
|---|---|---|
| `code` | `Issue.Code` | Stable. For logic and tests (§9.4). |
| `message` | `string` | One plain-text sentence, translated by the core with `tr()` into `Core.language`. It never contains the value of a sensitive option. |
| `path` | `list` | Where inside the option's value (§6.7). Empty for the whole value, or when the issue is not about a value. |
| `optionId` | `string` | The option the issue is about, or empty. |

The UI shows `message`. It uses `code` only where it behaves differently (for example, to
offer a "confirm" button for `UntestedVersion`). An issue code the UI does not know is shown
by its `message` like any other.

### 9.2 `editResult`

| Field | Type | Meaning |
|---|---|---|
| `ok` | `bool` | The call was accepted. |
| `issues` | `list<issue>` | Why it was refused. Empty when `ok`. |

### 9.3 Operations and `operationResult`

Saving, restoring a backup and applying migrations are **operations**:

- A target runs one operation at a time. While it runs, `busy` is `true`, and edits, saves,
  restores and migrations of that target are refused with `Busy`.
- The method that starts one returns an `editResult` at once (§8.1). When `ok` is `true`,
  `operationFinished` is emitted **exactly once** for it, when it ends.
- Version detection and the first load are not operations: they show through `status`.

`operationResult`:

| Field | Type | Meaning |
|---|---|---|
| `operation` | `Operation.Kind` | `Save`, `Restore` or `Migrate`. |
| `outcome` | `Operation.Outcome` | See below. |
| `issues` | `list<issue>` | Details, for every outcome except `Done`. With `Done` it MAY hold notes, such as a failed reload. |
| `backupId` | `string` | The backup made before writing. Empty when nothing was written. |
| `reload` | `Operation.Reload` | `ReloadNotNeeded`, `ReloadDone` or `ReloadFailed` (§8.2). |
| `restartNeeded` | `bool` | This operation added options to `restartOptions`. |

| `Operation.Outcome` | Meaning |
|---|---|
| `Done` | Written and applied. |
| `ChangedOnDisk` | Nothing was written. Another program changed a file; the core read it again and put the unsaved edits back on top. The user reviews `conflicts` and saves again (§10.2). |
| `NeedsConfirmation` | Nothing was written. The user has to confirm something first, named by the issue code (`OwnFileChanged`), then try again. |
| `Failed` | Nothing was written, or what was written was put back. The issues say why. |

### 9.4 Issue codes

The list can grow (§19). Codes are grouped here only for reading.

| Group | Codes |
|---|---|
| Value checks (schema contract §5) | `WrongType`, `BelowMinimum`, `AboveMaximum`, `TooShort`, `TooLong`, `NotAllowed` (not in `enum`), `BadFormat`, `BadCharacter` (control characters, schema contract §5.2, and in a command everything that does not show on the screen, §5.3), `NotFinite`, `TooFewItems`, `TooManyItems`, `DuplicateItem`, `MissingField`, `BadKey`, `DuplicateKey`, `TooFewEntries`, `TooManyEntries` |
| Edits | `ReadOnly`, `Command`, `CommandInside`, `NotInScope`, `NotAvailable`, `NotOrdered`, `BadPath` (also from a save, §8.1), `NoSuchOption`, `NoMonitorScope`, `UnsupportedMonitor` |
| Target state | `TargetNotReady`, `Busy`, `NotUntested`, `NotInstalled`, `NotDetected`, `TooOld`, `NoSchema`, `OldConfigFormat`, `SchemaInvalid`, `ReadFailed`, `ParseFailed`, `FileTooLarge`, `OwnFileNotLoaded`, `NewFileAtRisk`, `SetElsewhere` and `RefusedByTarget` (notices, §5.1), `FileReadOnly` (§6.4) |
| Operations | `NothingToSave`, `UnsavedChanges`, `UnresolvedConflicts`, `UntestedVersion`, `OwnFileChanged`, `ChangedOnDisk`, `BackupFailed`, `WriteFailed`, `ReloadFailed`, `NoSuchBackup`, `NoSuchMigration`, `NoSuchConflict`, `BadChoice`, `NotTried`, `NothingToTry` and `TryFailed` (§8.4), `CommandNotConfirmed` (§8.5) |

---

## 10. Files changed outside HyprConfig

This implements schema contract §12, rule 8.

### 10.1 No unsaved edits

When a file the target owns changes on disk and the target has no unsaved edits in it, the
core reads it again. The options update, and `reloadedFromDisk(files)` is emitted, so the UI
MAY say that another program changed the file.

### 10.2 Unsaved edits: merge and conflicts

When such a file changes while it has unsaved edits, `changedOnDisk` becomes `true`, and the
core keeps the edits. On the next save it does not write: it reads the file again, puts the
edits back on top of the new content, and ends the save with `ChangedOnDisk`. Edits to options
the other program did not change are kept quietly. Each option that both changed, in each
scope, becomes a conflict:

| Member | Type | Meaning |
|---|---|---|
| `Target.conflicts` | `list<Conflict>` | Conflicts waiting for the user. |

`Conflict`:

| Member | Type | Meaning |
|---|---|---|
| `option` | `Option` | The option. |
| `scopeMonitor` | `string` | The scope: `""` for global, otherwise a monitor name. |
| `mine`, `mineSet` | `var`, `bool` | The user's unsaved value, and whether it is set (`false` when the user's edit was a reset). |
| `theirs`, `theirsSet` | `var`, `bool` | The value now in the file, and whether it is set (`false` when the other program removed it). |
| `resolve(keepMine: bool)` | method, returns `editResult` | Keeps the user's value as an unsaved edit, or takes the file's value and drops the edit. The conflict then leaves the list. |

A save is refused with `UnresolvedConflicts` while the list is not empty. Nothing is written
until the user saves again. `discardChanges()` empties the list. For a sensitive option, the UI
masks `mine` and `theirs` like any other value of it.

The same merge runs, without a save, when a file that could not be read while it had unsaved
edits can be read again (§5.1).

### 10.3 Files HyprConfig owns

For a file HyprConfig owns (the generated `hyprconfig.lua`), the core keeps its own state and
never merges. The state remembers the text of the file. A save or a migration ends with
`NeedsConfirmation` and `OwnFileChanged` when the file is not that text, when it is missing but has
a state, or when it exists without one (module contract §4). The first save finds no file and no
state, so it does not ask. After the user agrees, `acceptChangedOwnFile()` allows the next save or
migration to replace the file, and the backup it makes keeps the changed version.

---

## 11. Migrations

This implements schema contract §11.3. Migrations never run on their own.

| Member | Type | Meaning |
|---|---|---|
| `Target.migrations` | `list<Migration>` | The migrations that apply to the user's files now, in the order the core will run them. Empty when there are none. |
| `Target.applyMigrations(choices: list)` | method, returns `editResult` | Starts applying the chosen migrations (below). |

`Migration`:

| Property | Type | Meaning |
|---|---|---|
| `id` | `string` | The migration id. |
| `op` | `Migration.Op` | `Rename`, `Remove`, `Retype` or `RenameValue`. |
| `inVersion` | `string` | The migration's `in` version. |
| `summary` | `string` | One plain-text line made by the core, naming the change and the file, e.g. "Rename panel.size to panel.height in shell.json". |
| `note` | `string` | The migration's `note`, translated, or empty. |
| `option` | `Option` | The option whose binding the migration's new key belongs to, or `null` (a removed key has none). |
| `files` | `list<string>` | Display names of the files it changes. One migration can apply to several per-monitor files. |
| `conflict` | `bool` | A `rename` that found values at both the old and the new key. The user chooses. |
| `deletesCommand` | `bool` | A `Remove` whose key holds a command in one of the user's files. HyprConfig never moves a command, so the user has to copy it to its new place by hand first (schema contract §11.3). The core cannot tell whether they did: the UI says it, and asks again before it sends `Apply`. |
| `movesCommand` | `bool` | It moves a command field. The UI says so. Always `false` with schema format version 1, where migrations do not move commands (schema contract §11.3). |

`choices` is an array of `{ id: string, choice: Migration.Choice }`:

| `Migration.Choice` | For | Effect |
|---|---|---|
| `Apply` | every migration without `conflict` | Runs it. For a `Remove`, this deletes the unused key, which is how the user confirms the deletion. |
| `KeepNew` | a `Rename` with `conflict` | Keeps the value at the new key and deletes the old key. |
| `UseOld` | a `Rename` with `conflict` | Moves the old value over the new one, converting it when the migration says so. |

The core knows that a key holds a command when its path overlaps that of an option with
`x-executes`, in any schema file of the target (schema contract §9.2 and §11.3).

Rules:

- `applyMigrations` is refused with `UnsavedChanges` while the target has unsaved edits, with
  `UntestedVersion` and `CommandNotConfirmed` as a save is (§5.2, §8.5), with `Busy`, and with
  `NoSuchMigration` or `BadChoice` for a wrong entry. Then nothing runs.
- It is an operation of its own (§9.3, `Migrate`): one backup (reason `Migrate`), then the
  chosen migrations in order, then the result is applied as in §8.2. Migrations that are not
  in `choices` are left alone and stay in the list.
- It checks the files first, as step 1 of a save does (§8.1). So it can also end with
  `ChangedOnDisk`, or with `NeedsConfirmation` and `OwnFileChanged` (§10.3). Then nothing is
  written.
- `KeepNew` and `UseOld` choose between the two values that the user was asked about. Where a
  migration that ran before changed one of them, or made the conflict, the choice does not count:
  both values stay, and the migration is in the list again, with `conflict`. In the same way, a
  `Remove` deletes only the value that was there when the user was asked.
- Until a rename is applied, the option shows the value at its new key, which is usually
  unset, while the user's old value sits under the old key. So the UI SHOULD show pending
  migrations before the user starts editing (#26).

---

## 12. Text and translation

- `Core.language` is the first language the user prefers, by the settings of their system, that the
  UI's own texts are translated to: those with a file `qml/translations/hyprconfig_<locale>.ts` in
  the build. With no such language, everything is in English. So a page never mixes two languages,
  and a schema translation alone does not show yet.
- At startup the core loads the schema translations for `Core.language`. Every text on
  `OptionPage`, `OptionSection`, `Option`, `ValueSchema` and `Migration` arrives translated,
  with English as the fallback (schema contract §10).
- Messages in issues are translated by the core with `tr()`, into the same language.
- The UI's own texts are translated with `qsTr()` in QML.
- Changing the language while the app runs is not in bridge version 1. A new language takes
  effect when the app restarts.

---

## 13. Rules for the UI

- Render every string from the bridge as plain text (`Text.PlainText`).
- Never pass a value to anything that loads, opens or resolves it (§6.6).
- Never log option values.
- Mask sensitive values until the user reveals them.
- Never show `defaultValue` as the value in use when `effectiveSource` is `NotSetHere` or
  `FromTarget` (§6.3, §6.8).
- Show command fields as read-only, with the explanation. Offer no add, remove, move or reset
  where §6.6 forbids it, and explain why on screen.
- Of a group, show only the fields in `fieldsFor()` (§7).
- Edit an option with `tryFirst` only on a page that offers the trial (§8.4).
- Before the user confirms a command that they chose, show all of it as plain text, never cut, and say
  when it also works on the lock screen (§8.5). Never confirm one on your own.
- Show a command from left to right, whatever letters it has: put U+202D in front of it, only on the
  screen. Otherwise a Hebrew or Arabic letter turns the words around it, and the user reads another order
  than the one that runs.
- Treat every value from a property as a copy. Change values only through the edit methods.
- Convert colors with `Core.toColor` and `Core.fromColor`.
- Show `message` for any issue, including codes the UI does not know, and treat an enum value
  it does not know as the safest one (an unknown `status` as not ready).
- Do not keep references to `Monitor`, `Conflict`, `Migration` or `Backup` objects after
  their list changes.
- Read state from the `Core` singleton only at the top of the UI. Controls get their `Option`
  as a required property, and MAY call `Core`'s pure helpers.

## 14. Rules for the core

- No exception crosses into QML. A refused call returns its issues and changes nothing.
- Every object handed to QML has a QObject parent in the core or `CppOwnership`.
- An object that leaves `monitors`, `conflicts`, `migrations` or `backups` is deleted with
  `deleteLater()`, after the list's change signal (§3).
- Every property that can change has a change signal, emitted only when the value really
  changed. Properties marked constant never change after the target is `Ready`.
- `operationFinished` is emitted exactly once per started operation.
- No sensitive value appears in a message, a log or an export.
- Values are never run, opened, loaded or compiled (schema contract §13, rule 8).

---

## 15. Example (not normative)

Top of the UI: one page per target page.

```qml
import QtQuick
import QtQuick.Controls
import HyprConfig.Core

ApplicationWindow {
    property Target target: Core.target("caelestia")

    Repeater {
        model: target && target.status === Target.Ready ? target.pages : []
        delegate: SettingsPage { required property OptionPage modelData; page: modelData }
    }
}
```

A control for an integer option. It never names an option.

```qml
SpinBox {
    required property Option option
    readonly property ValueSchema schema: option.schema

    // A SpinBox holds 32-bit integers: use that range where the schema has no bound.
    // Bounds need not be whole numbers, and an exclusive bound itself is not allowed,
    // so round each bound inward to the nearest allowed whole number.
    from: schema.minimum === undefined ? -2147483648
        : schema.minimumExclusive ? Math.floor(schema.minimum) + 1 : Math.ceil(schema.minimum)
    to: schema.maximum === undefined ? 2147483647
        : schema.maximumExclusive ? Math.ceil(schema.maximum) - 1 : Math.floor(schema.maximum)
    stepSize: schema.step ?? 1
    value: option.effectiveValue ?? 0
    enabled: option.editable && !option.target.busy
    opacity: option.disabled ? 0.5 : 1

    onValueModified: {
        const result = option.set(value)
        if (!result.ok)
            errorLabel.text = result.issues[0].message   // a Label with textFormat: Text.PlainText
    }
}
```

Editing the third item of the list option `panel.entries`, then moving it to the top:

```qml
option.setAt([2, "id"], "clock")
option.move([], 2, 0)
```

Saving:

```qml
Item {
    id: savePanel
    required property Target target

    Button {
        text: qsTr("Save")
        enabled: savePanel.target.hasUnsavedChanges && !savePanel.target.busy
        onClicked: {
            const started = savePanel.target.save()
            if (!started.ok)
                showIssues(started.issues)
        }
    }

    Connections {
        target: savePanel.target
        function onOperationFinished(result) {
            if (result.outcome === Operation.ChangedOnDisk)
                showConflicts()
            else if (result.outcome !== Operation.Done)
                showIssues(result.issues)
        }
    }
}
```

The C++ side of the singleton, the same on every supported Qt version (§2.1):

```cpp
class CoreBridge : public QObject {
    Q_OBJECT
    QML_NAMED_ELEMENT(Core)
    QML_SINGLETON
public:
    static CoreBridge *create(QQmlEngine *, QJSEngine *) {
        QJSEngine::setObjectOwnership(s_instance, QJSEngine::CppOwnership);
        return s_instance;
    }
    static inline CoreBridge *s_instance = nullptr;   // set by main() before loading QML
    // ...
};
```

---

## 16. What the bridge relies on in the schema contract

The bridge needs no change to [`schema-format.md`](schema-format.md). It relies on these parts
and reads them as follows. Both maintainers confirm these readings by approving this contract.

1. **§12, rules 5 and 6, together.** Lists are written whole (rule 4), so an edit to one item
   rewrites a list that can still hold another item that was invalid in the file. The bridge
   reads the rules as: an edit is validated on what it changes; untouched invalid parts are
   preserved as read (rule 6) and stay visible in `problems`. Rule 5 ("an invalid value is not
   written") applies to values the user sets.
2. **§11.1, one confirmation per detected version.** The core stores the confirmation in its
   own state, not in the target's files.
3. **§12, rule 8, conflicts per option and scope.** A conflict is an option that both the user
   and the other program changed, in one scope, compared as whole values.
4. **§11.3, "remove never deletes on its own".** Choosing `Apply` for a `Remove` migration is
   the user's confirmation to delete the key.
5. **§7, options outside the current scope.** In a monitor scope, an option without `monitor`
   in `x-scopes` has `inScope` set to `false`. It shows its global or default value, and it
   cannot be edited there.
6. **§5.8 and §5.2, numbers.** QML has one number type, so the core decides between `integer`
   and `number` (§6.7).
7. **§5.3, §5.4 and §9.3, colors.** §5.3 lets a color value be `#RRGGBB` or `#RRGGBBAA`, and
   §9.3 says colors inside HyprConfig are always `#RRGGBBAA`. The bridge follows §9.3: QML
   always sees `#RRGGBBAA`, with `AA` set to `FF` for options without an alpha channel. The
   core turns a `#RRGGBB` default or value into that form when it reads it. When it writes, a
   color the user did not edit goes back exactly as it was read, the same text, even inside a
   list or group that is written whole (§12, rule 4). Only a color the user edited is written
   in the option's `colorEncoding` (§9.3). This follows the spirit of §5.4, which never
   rewrites a value only to change its case. QML's own `color` type uses yet another order
   (§4).
8. **§10 and §13, rule 6, plain text.** These rules cover every string of the bridge, messages
   included.

---

## 17. Research behind the decisions

Designed from the official Qt 6 documentation, read on 2026-12-18 (Qt 6.12 documentation; the
project requires Qt 6.5):

- [Overview of QML and C++ integration](https://doc.qt.io/qt-6/qtqml-cppintegration-overview.html)
  and [context properties](https://doc.qt.io/qt-6/qtqml-cppintegration-contextproperties.html):
  context properties should be avoided. They are invisible to `qmllint`, the Qt Quick Compiler
  and the QML language server, and can be replaced by singletons or root-object properties.
  Hence a typed singleton (§2).
- [Singletons in QML](https://doc.qt.io/qt-6/qml-singleton.html) and
  [`qqmlintegration.h`](https://doc.qt.io/qt-6/qqmlintegration-h.html): `QML_SINGLETON` with a
  default constructor or a static `create(QQmlEngine *, QJSEngine *)`. For an instance made by
  C++, the documentation recommends `setExternalSingletonInstance()`, which exists only from
  Qt 6.12. `create()` works on every supported version, so the bridge keeps one code path with
  it (§2.1). Singletons are typed and faster than context properties.
- [Data type conversion between QML and C++](https://doc.qt.io/qt-6/qtqml-cppintegration-data.html):
  the engine takes ownership of a QObject returned from a method call unless it has a parent or
  `CppOwnership`, and never deletes an object with a parent. Hence principle 7. `QVariantList`
  and `QVariantMap` become JavaScript arrays and objects, and gadgets are passed by value.
  Hence "values are copies" (§3).
- [Using C++ models with Qt Quick views](https://doc.qt.io/qt-6/qtquick-modelviewsdata-cppmodels.html):
  a view built on a `QVariantList` or object list is not told when the contents change, while a
  `QAbstractItemModel` reports fine-grained changes and exposes `roleNames()`. Hence objects
  with their own change signals for options, and whole-list replacement only for short lists
  (§3).
- [QML value types](https://doc.qt.io/qt-6/qtqml-typesystem-valuetypes.html) and
  `QML_VALUE_TYPE`: value types are copied on assignment and need lowercase names. Hence the
  lowercase `editResult`, `issue` and `operationResult`, with enums in uppercase types.

For amendment 1, read on 2026-12-22 in Hyprland's source, versions
[0.56.2](https://github.com/hyprwm/Hyprland/blob/v0.56.2/src/debug/HyprCtl.cpp) and
[0.57.2](https://github.com/hyprwm/Hyprland/blob/v0.57.2/src/ipc/s1/Commands.cpp)
(`dispatchGetOption`, `reloadRequest`, and `reload()` in `src/config/lua/ConfigManager.cpp`).
Both behave the same:

- `hyprctl -j getoption <name>` answers with the option's name, its value and `set`. `set` is
  `true` when anything set the option since the last reload, HyprConfig's file included. Hence
  `OutsideUnknown` for the options HyprConfig's file sets.
- `hyprctl reload` answers after the reload. It also answers `ok` when `hyprland.lua` has a
  syntax error, and then the old values stay. Hence the rule about errors in the configuration.
- Strings are put into the JSON without escaping, so a quote in a value breaks the answer or adds
  members to it. Hence the strict reading. An unset string can read `[[EMPTY]]`.
- Decimal numbers have six decimal places. Colors are whole numbers. Gaps are text
  (`top right bottom left`), and so are gradients: `ff33ccff … 45deg`, each color as `AARRGGBB`
  in hexadecimal, without `0x` or leading zeros. For the weight of a font, Hyprland only answers
  `invalid type (internal error)`, so it is always unknown.
- An angle can come back one degree lower than it was set (46 as 45), because Hyprland keeps it in
  radians and cuts off the fraction.
- `hyprctl -j --batch "<request>;<request>"` sends several requests at once. Hyprland answers them in
  one go, with three newlines between the answers, so nothing changes between two of them.
- 0.56.2 reads a request in pieces of 1023 bytes, and waits for more after a full piece. With a length
  that is an exact multiple of 1023, it waits for bytes that never come, and the whole desktop stands
  still until `hyprctl` gives up after 5 seconds. Hence only short requests (module contract §5.3).
- `hyprctl -j status` has `configProvider`: `lua`, or `hyprlang` for the old format, which only 0.56
  still has. Hyprland chooses the format when it starts: `hyprland.lua` when there is one, and
  `hyprland.conf` if not.

For amendment 6, read on 2026-12-27 in the same versions:

- `hyprctl -j monitors all` also lists monitors that are turned off. `availableModes` has texts such as
  `1920x1080@60.00Hz`, and the same one can be there twice.
- `hyprctl -j binds` lists every shortcut: the modifiers as a number, and the key. The text that the
  user wrote is not there. In 0.57, `dispatcher` has the name of the action. A shortcut that is set
  twice is listed twice.
- `hyprctl -j configerrors` has one text for each error. It starts with the path of the file and the
  number of the line.
- `hyprctl eval <Lua>` runs in the state of the loaded configuration, answers `ok` or the errors, and
  `hyprctl reload` starts again from the files.

Choices made with Nullzeiger before this draft: one object per option (instead of a model
with roles, or methods with a change signal), edits by path, explicit save with undo by backup,
invalid input refused, a typed singleton, one current scope per target, migrations written
right away, messages translated by the core.

---

## 18. Questions for Cmos, answered

Cmos answered these questions in the review of #30. Each answer is now part of the section
named.

1. **Lists.** Whole-list replacement is fine for `monitors`, `conflicts`, `migrations` and
   `backups` (§3).
2. **Search.** `findOptions()` stays in the core: translations and accent folding belong there,
   and a command-line tool can reuse it (§5.3).
3. **One scope at a time** is enough for #20, with `valueIn()` and `overriddenOn` (§5.4).
4. **Draft input in controls.** Keeping what the user typed in the control until it is valid
   (principle 5) fits the controls of #18.
5. **Nested values.** `Core.valueAt()` and `ValueSchema.newValue()` cover the list, group and
   map editors of #19 (§6.7), with `AnyType` nodes as settled in §7.
6. **"New" badge.** No `isNew` flag in bridge version 1. It can come later as an additive
   change (§6.2).
7. **Hyprland's `require("hyprconfig")`.** A generic notice is enough, with its own issue code,
   `OwnFileNotLoaded`, so the UI can show the exact line to add (§5.1, §9.4).
8. **Review before saving.** `modifiedOptions` was not enough across scopes. `Option` now has
   `modifiedScopes` and `savedValueIn()` (§6.3).
9. **Language.** A restart is acceptable to change the language in bridge version 1 (§12).
10. **Anything missing.** The names `OptionPage` and `OptionSection` (§5.3), the bounds of
    `AnyType` nodes and `schemaAt()` inside `array-of-string` (§7), and review across scopes
    (§6.3).

---

## 19. Changing this contract

- `Core.bridgeVersion` is `1` for this document.
- Any change to this file is a contract PR that both maintainers approve (`docs/team.md`).
- **Additive changes** (a new property, method, signal, enum value or issue code) keep the
  version number. Existing QML keeps working, because the UI handles values it does not know
  (§13).
- **Breaking changes** (removing or renaming something, or changing what it means) raise
  `bridgeVersion`, and the core and the UI change in the same release.
