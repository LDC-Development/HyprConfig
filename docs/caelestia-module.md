# Caelestia module: how Caelestia behaves, and what the module does about it

| | |
|---|---|
| **Status** | Research notes and a proposal. Not a contract. Owner: Cmos (`docs/team.md`). |
| **Issues** | #21 (module), #22 (first schema). Input for #13 (version detection), #15 (Lua writer) and #17 (schema draft script). |
| **Based on** | Caelestia shell `v2.6.0` (commit `6fd40ab8527d`, released 2026-12-13), Caelestia CLI `v1.1.4`, the Caelestia dotfiles at commit `0cbe0a172f9a`, and the AUR packages `caelestia-shell` and `caelestia-shell-git`. Read on 2026-12-18. §8.2 also covers the shell's `main` branch at commit `5eed782b5e25`, read on 2026-12-22. |

Everything below comes from Caelestia's public source code and docs (links in §14). Nothing was
tested on a real install yet. Points marked **(lab)** must be confirmed in the test lab before
the module relies on them.

The contracts win over this file. Where Caelestia's behavior needs something the contracts do
not offer, §13 lists it as an open question; this file changes no contract.

---

## 1. Summary

1. **Two config files matter**: `~/.config/caelestia/shell.json` (global) and
   `~/.config/caelestia/monitors/<monitor>/shell.json` (per monitor). Both are optional, and
   neither is created by Caelestia until something writes to it.
2. **Caelestia stores only what the user set.** A key in the file is an override, even when it
   equals the default. A missing key means "use the default". This is the same rule as schema
   contract §7 and §12.
3. **Caelestia also writes `shell.json` itself.** Its settings app (Nexus) writes about 100
   options, and some services write without any user action: the VPN service rewrites
   `utilities.vpn.enabled` every time a VPN connects or disconnects. HyprConfig must expect the
   file to change under it at any time (schema contract §12, rule 8).
4. **Caelestia keeps what it does not understand.** Unknown keys, invalid values and global
   options found in a per-monitor file are reported and ignored, but written back unchanged
   when Caelestia saves. HyprConfig's rule 3 (unknown content is preserved) matches it.
5. **Caelestia checks types only, never limits.** There is no minimum, maximum or allowed-value
   check apart from enums. The limits in our schema must come from somewhere else (§10).
6. **Changes apply live.** Caelestia watches its files and reloads them within about 50 ms.
   Exception: a file in a folder that did not exist when the shell started is not seen until
   the shell restarts (**lab**). That includes the first override for a connected monitor.
   For the global file it can lose data: if `~/.config/caelestia/` did not exist when the shell
   started, Caelestia's next own write erases the `shell.json` HyprConfig created (§6).
7. **Per-monitor files do not accept every option.** 86 options are "global only". The
   README lists them, but the list is behind the code; the code is the source of truth.
8. **Every minor release has broken the config so far.** 2.5.0 and 2.6.0 each renamed,
   removed or retyped options. One schema file per minor version (`2.6.x` first).
9. **The version comes from Caelestia itself**: up to 2.6.0 from a small program,
   `/usr/lib/caelestia/version`, and after it from a small file, `caelestia-shell.ini` (§8.2).
10. **The Caelestia dotfiles own `~/.config/hypr/`.** This matters for the Hyprland module
    (§11): with those dotfiles, the `require("hyprconfig")` line goes in
    `~/.config/caelestia/hypr-user.lua`, not in `hyprland.lua` (`CLAUDE.md`). Caelestia 2.6.0
    is also made for Hyprland 0.57, which has its own schema file (#73).

---

## 2. Caelestia at a glance

Caelestia is three projects:

| Project | What it is | Language |
|---|---|---|
| `caelestia-dots/shell` | The desktop shell: a Quickshell configuration plus a C++ QML plugin. It reads `shell.json`. | QML, C++ (Qt 6) |
| `caelestia-dots/cli` | The `caelestia` command: starts and restarts the shell, sets wallpapers and color schemes, installs and updates the dotfiles. | Python |
| `caelestia-dots/caelestia` | The dotfiles: Hyprland config (Lua), terminal, fish and other app configs, installed by the CLI. | Lua and others |

- **Nexus** is the shell's own settings window. It edits part of `shell.json` (§5).
- **Releases.** The shell released 2.0.0 on 2026-06-07 and 2.6.0 on 2026-12-13: about one minor
  release a month. `main` was only 3 commits past 2.6.0 when this was written, one of them a
  build fix in a config header that changes no option.
- **AUR.** `caelestia-shell` (stable, 2.6.0 today) and `caelestia-shell-git` (latest commit).
  The two conflict, so only one is installed.
- **Starting it.** `caelestia shell -d` (or `qs -c caelestia -n -d`). `caelestia shell -r`
  kills and restarts it. The dotfiles start it from Hyprland's config at login.
- **No reload command.** The shell has IPC commands (`caelestia shell -s` lists them), but none
  reloads the config. It does not need one: it watches its files (§6).

---

## 3. Files

`<config>` is `$XDG_CONFIG_HOME`, or `~/.config` when unset. Caelestia finds it through
`QStandardPaths`, the same way the HyprConfig core will.

| File | Written by | What it holds | HyprConfig |
|---|---|---|---|
| `<config>/caelestia/shell.json` | The user, Nexus, some shell services | The shell's options. | **Reads and writes** (location `main`, §9.1). |
| `<config>/caelestia/monitors/<monitor>/shell.json` | The user only (Nexus never writes these) | Per-monitor overrides. | **Reads and writes** (location `main_monitor`). |
| `<config>/caelestia/shell-tokens.json` and `monitors/<monitor>/shell-tokens.json` | The user | Internal sizes, rounding, animation curves. The README warns they "may change or be removed without notice". | Not in version 1. Left alone. |
| `<config>/caelestia/cli.json` | The user | CLI settings (theming, special workspaces). | Not in version 1. |
| `<config>/caelestia/hypr-vars.lua`, `hypr-user.lua` | The user; created by the dotfiles' `hyprland.lua` when missing | Hyprland variables and the user's own Hyprland config, when the Caelestia dotfiles are installed. | Never parsed. See §11. |
| `~/.local/state/caelestia/` (`state.json`, `scheme.json`, `notifs.json`, `wallpaper/path.txt`, `apps.sqlite`) | The shell and the CLI | State: color scheme, wallpaper, notifications, do-not-disturb. | Never read or written. |
| `$XDG_RUNTIME_DIR/caelestia/state.json` | The shell | Runtime state: game mode, idle inhibit. | Never read or written. |

Since 2.6.0, quick toggles such as "do not disturb", "game mode" and "pause wallpaper" live in
the state files, not in `shell.json`. Toggling them no longer rewrites `shell.json`.

---

## 4. How Caelestia reads its config

Source: `plugin/src/Caelestia/Settings/` (`settingsfile.cpp`, `node.cpp`, `objectnode.cpp`,
`listnode.cpp`, `codecs.cpp`).

### 4.1 Layers

- The **global layer** reads `shell.json`. Each **monitor layer** reads
  `monitors/<monitor>/shell.json` and falls back to the global layer for every key it does not
  set. Missing in both means the built-in default.
- A monitor layer is created when the shell first needs that monitor's config, which is when
  the monitor appears. A per-monitor file for a monitor that is not connected is not loaded,
  but it stays on disk and is used when the monitor comes back.
- `<monitor>` is the Wayland output name that Quickshell reports, the same name as
  `hyprctl monitors` (`DP-1`, `HDMI-A-1`, `eDP-1`). It is the connector, not the screen model:
  a monitor plugged into another port gets another folder.

### 4.2 Parsing

- The file is read with Qt's `QJsonDocument`: strict JSON, no comments, no trailing commas.
- **Duplicate keys.** When a key appears twice in one object, the last value wins, and
  Caelestia's next write keeps only that one: the earlier value disappears without a report
  (checked with Qt 6.12.1: `{"a": 1, "a": 2}` reads as `a = 2` and is written back as
  `{"a": 2}`). Which parser the HyprConfig core uses, and what it does with duplicate keys,
  is the core's decision (§13).
- The root must be an object. Anything else is reported and ignored: the shell keeps the values
  it had (the defaults, at startup).
- **Parse errors.** When the file is not valid JSON, the shell keeps the values it had and
  shows a notification ("Failed to parse config"). The first load at startup reports at once,
  with no retry. A load started by the file watcher retries up to 3 times, 50 ms apart,
  because a half-written file is the usual cause, and shows the notification only after the
  last try.
- **Deleted file.** When `shell.json` disappears, every option goes back to its default.

### 4.3 Overrides and presence

- Every key present in a file is an override, whatever its value. Removing the key removes the
  override.
- A list is one value. A list in a per-monitor file replaces the global list as a whole; it is
  never merged item by item.
- Missing fields inside a list item take that item type's defaults.

### 4.4 Types

Caelestia's codecs accept exactly these JSON shapes:

| Option type | Accepted | Rejected (examples) |
|---|---|---|
| bool | `true`, `false` | `1`, `"true"` |
| int | a JSON number with no fractional part, within 32-bit signed range; `5.0` is read as `5` | `5.5`, `"5"` |
| real | any JSON number | `"0.5"` |
| string | a JSON string | numbers, `null` |
| enum | a JSON string matching one of the enum's names, **case-insensitive** (`"shapes"` = `"Shapes"`) | unknown names, numbers |
| list of strings / numbers | an array whose every element has the right type | one bad element rejects the whole list |
| list of groups | an array of objects | an item that is not an object is not reported: it becomes an item with all defaults (`json.toObject()` in `listnode.cpp`), and Caelestia writes it back that way |
| free-form map | any object (font `vaxes`, `utilities.gameMode.options`) | |
| union | the first alternative that accepts the value (`string` or `list of strings` for the idle actions) | |

There is **no range check** and no check of allowed values other than enum names. The C++ has a
placeholder for it (`if (!true /* TODO: validation */)`). A negative timeout or a
1000-item limit is accepted as long as its type is right.

### 4.5 What Caelestia does with bad content

Caelestia reports four kinds of problems (`DiagnosticType`):

| Problem | Example | What Caelestia does |
|---|---|---|
| `UnknownOption` | a typo, or an option removed in a newer version | Ignores it, **keeps it in the file**. |
| `TypeMismatch` | `"enabled": "yes"` | Uses the inherited value or the default, **keeps the bad value in the file**. |
| `InvalidValue` | an enum name that does not exist, `5.5` for an int | Same as above. |
| `GlobalOption` | a global-only option in a per-monitor file | Ignores it there, **keeps it in the file**. |

"Keeps it in the file" means: the bad key and value stay in memory in a "quarantine" and are
added back unchanged whenever Caelestia writes the file. A user edit of the same option, from
Nexus, replaces the quarantined value.

After every load of the global file, the shell shows a notification, "Config loaded
successfully!" or "Config loaded with N issues", unless `utilities.toasts.configLoaded` is
`false` (it is `true` by default). So every save from HyprConfig makes Caelestia show this
notification (**lab**).

### 4.6 Defaults

- Most defaults are fixed in the C++ headers (`Config/*.hpp`).
- A few are worked out at run time from the user's system: `paths.wallpaperDir` (the user's
  Pictures folder + `/Wallpapers`), `paths.lyricsDir`, and `general.language` (empty means the
  system language). In the schema these use `x-defaultFromTarget` (schema contract §8).
- Some paths use Caelestia's own prefix `root:/` for files shipped with the shell
  (`paths.sessionGif` is `root:/assets/kurukuru.gif`). HyprConfig shows them as plain text and
  never opens them (schema contract §13, rule 2).

---

## 5. When and how Caelestia writes its config

### 5.1 Who writes

Caelestia writes `shell.json` when something inside the shell changes an option. That
includes the VPN service, which can write right after the shell starts or a file is loaded.
Writers in 2.6.0:

| Writer | Options | When |
|---|---|---|
| Nexus (settings window) | About 100 options of the global file: panels, bar, launcher, notifications, units, apps, toasts, VPN providers, the bar's status icons list. | When the user changes a control. Sliders write while they move. |
| VPN service (`services/VPN.qml`) | `utilities.vpn.enabled` | **Automatically**, every time a VPN connects or disconnects. |
| VPN service | `utilities.vpn.provider[].id` | Automatically, when the service starts: `ensureProviderIds()` gives an `id` to every provider that has none. The service starts with the shell when `utilities.vpn.enabled` is `true`, otherwise when something first uses it. |
| VPN service | `utilities.vpn.selectedProvider` | Automatically, when the selected provider no longer exists: when the service starts, and every time the provider list changes, including right after a load (`onProvidersChanged` → `ensureSelection()`). |
| VPN service, from Nexus | `utilities.vpn.provider` (the list, including `connectCmd` and `disconnectCmd`) | When the user adds, edits or removes a provider. |
| Language setting | `general.language` | When the user picks a language in Nexus. |
| Lyrics service | `services.lyricsBackend` | When the user picks a lyrics source. |

Nexus never writes per-monitor files. Only the user (by hand) and HyprConfig write those.

### 5.2 How

- **Only overrides are written**, plus everything in quarantine (§4.5). Keys the user never set
  are not added.
- **Lists are written whole, and each item in full.** When Caelestia writes a list of groups,
  every item gets all its fields, defaults included. A list item `{ "id": "logo" }` can come
  back as `{ "enabled": true, "id": "logo" }` after any save from Nexus. HyprConfig must not
  read those extra fields as user changes.
- **Format**: Qt's indented JSON (4 spaces), keys in alphabetical order (`QJsonObject` sorts
  them). Any write from Caelestia reformats the whole file and drops the user's own key order.
- **Atomic**: written to a temporary file and renamed over the old one (`QSaveFile`). The
  parent folder is created if needed.
- **At most one write every 500 ms.** Further changes wait and are written together.
- **A file loaded from disk wins.** If the file changes on disk while Caelestia has a write
  waiting, Caelestia drops its own pending write and takes the file's content.
- **A broken file gets replaced.** If the file does not parse, Caelestia keeps its last good
  values. The next time anything writes from inside the shell (for example the VPN service),
  Caelestia writes those values, and the user's broken file is gone. HyprConfig's backups
  protect only what HyprConfig wrote, so the module must never leave the file broken (§9.3).

---

## 6. Live reload

- Caelestia watches both the file and its folder (`QFileSystemWatcher`). When the file is
  replaced by a rename, as an atomic save does, it watches the new file. Changes within 50 ms
  are merged into one reload.
- Every option is a Qt property with a change signal, and the QML binds to it, so a reloaded
  value shows at once. This includes `general.language`, which reloads the translations.
  No option was found that needs a restart once the file is loaded, but not every option was
  checked. A full check per option is a lab task (§12.2).
- **A folder that did not exist when the shell started is never watched.** Caelestia adds a
  watch only on a folder that exists (`SettingsFile::initWatcher`). So:
  - if `~/.config/caelestia/` did not exist when the shell started, a new `shell.json` is not
    seen until the shell restarts. The Caelestia dotfiles create this folder; a shell-only
    install from the AUR does not;
  - if a connected monitor had no `monitors/<monitor>/` folder when the shell started, its new
    per-monitor file is not seen until the shell restarts. Unplugging the monitor does not
    help: `LayerRegistry::get` keeps each monitor's layer, and its watcher, for the whole
    session.
  If the folder exists, a new file in it is seen at once. **(lab)**
- **The global case can lose data.** If `~/.config/caelestia/` did not exist when the shell
  started and HyprConfig then creates it with a `shell.json`, Caelestia never reads that file.
  Its next own write (a Nexus change, or one of the automatic VPN writes of §5.1) saves its
  values from memory over it: `writeNow()` does not read the file first. Every value HyprConfig
  wrote is erased without a word. Per-monitor files are not at risk this way, because nothing
  in Caelestia writes them.
- The restart command is `caelestia shell -r -d`. HyprConfig does not run it on its own (§9.5).

---

## 7. Per-monitor config

- Monitor files use the same structure and the same keys as `shell.json`.
- **Global-only options.** Options declared with `CONFIG_GLOBAL_PROPERTY`,
  `CONFIG_GLOBAL_LIST` or inside a `CONFIG_GLOBAL_SUBOBJECT` in `Config/*.hpp` only read the
  global file. In a per-monitor file they are reported (`GlobalOption`), ignored and kept
  (§4.5). There are 86 in 2.6.0: 54 direct `CONFIG_GLOBAL_*` declarations, plus the 32
  options inside the 7 global subobjects (`general.apps`, `general.battery`, `general.idle`,
  `launcher.useFuzzy`, `utilities.gameMode`, `utilities.toasts`, `utilities.vpn`). They
  include all of `services` and the lock's authentication options. `Config/tokens.hpp`
  declares 23 more, for `shell-tokens.json`.
- **The README list is behind the code.** For example, `general.language` and
  `lock.enableSessionControls` are global-only in the code but missing from the README's
  list. The schema takes scopes from the code.
- In the schema, a global-only option has `"x-scopes": ["global"]`; every other option has
  `["global", "monitor"]` (schema contract §7).
- A good example of a per-monitor option: the top-level `enabled`. `false` in
  `monitors/HDMI-A-1/shell.json` turns the shell off on that monitor only.

---

## 8. Versions

### 8.1 How often the config breaks

Breaking changes in the 2.x releases (marked `!` in the release notes):

| Release | Breaking changes to options |
|---|---|
| 2.0.1 – 2.4.0 | none marked |
| 2.5.0 | unit options became enums; `bar.workspaces.perMonitorWorkspaces` removed; workspace options reworked; typed lists and global subobjects; `useTwelveHourClock` replaced by `services.clockFormat` |
| 2.6.0 | face authentication options for the lock; `lock.enabled` now disables the lock completely; video wallpapers pause by themselves; "update for Hyprland 0.57" |

Caelestia has no migrations of its own. After an update, a renamed or removed option simply
becomes an unknown option: it stays in the file and is ignored. A retyped option keeps its old
value in quarantine and uses the default. The user gets "Config loaded with N issues" and has
to fix it by hand. HyprConfig's migrations (schema contract §11.3) can do this for them, with
their confirmation. Commands are the exception: when a release moves one to another key, the
migration only reports the old key and says where the command goes now, and the user copies it by
hand.

The C++ settings code that 2.6.0 uses arrived in 2.4.0. Older versions behave differently and
are out of scope.

**Proposal:** one schema file per minor version, starting with `schemas/caelestia/` for
`>= 2.6.0, < 2.7.0`. Patch releases have not broken options so far.

### 8.2 Detecting the version

The detection is in the core (`src/core/versiondetect.*`, Nullzeiger). Caelestia has two ways to
tell its version:

| Caelestia | Where the version is |
|---|---|
| 2.6.0 and older | A small program, `/usr/lib/caelestia/version`. |
| `-git` builds after 2026-12-20, and the next release | A small file, `/usr/share/caelestia/components/caelestia-shell.ini` **(lab)**. |

- **The program.** With `-t` it prints four lines: project name (`caelestia-shell`), version
  (`2.6.0`), git revision, and distributor. The CLI's own `caelestia --version` (v1.1.4) calls the
  fixed `/usr/lib/caelestia/version -s`. Manual installs to another prefix put it elsewhere and
  tell the shell with `$CAELESTIA_LIB_DIR`. Commit `d80556bc2e37` removed the program and that
  variable.
- **The file.** The macro `caelestia_setup()` of `caelestia-dots/lib` writes it when the shell is
  built, and installs it in `caelestia/components/` under CMake's data folder:

  ```ini
  [Component]
  Version=2.6.0
  Distributor=AUR (package: caelestia-shell-git)
  GitRevision=<commit>
  ```

  The path in the table is worked out from the AUR packages, which build with
  `CMAKE_INSTALL_PREFIX=/`: CMake then uses `/usr/share` as the data folder. A manual build with
  another prefix puts the file elsewhere.
- **Distributor.** The AUR packages set it to `AUR (package: caelestia-shell)` or
  `AUR (package: caelestia-shell-git)`. A manual build says `Unset` unless the builder sets it.
- **`-git` builds report the last tag.** Without a version from the packager, the build uses
  `git describe --tags --abbrev=0`, so a build made after 2.6.0 says `2.6.0` but may contain newer
  options. The distributor tells the two apart.

**Decided** (#59, #76; the file is not read yet):

- Read the file first. Run the program only when the file is not there.
- Caelestia counts as not installed only when both are missing.
- The file is untrusted text, with a size limit and the same version checks as the program's
  output.
- The program runs from its fixed path with `-t`, as an argument list (never through a shell,
  `CLAUDE.md` rule 5).
- Both paths are fixed. They never come from `$CAELESTIA_LIB_DIR` or any other variable: it would
  choose which program HyprConfig runs. A manual install in another prefix is then simply not
  detected.
- No package database in Phase 1. libalpm comes with the system analysis in Phase 2.
- Tests use a fake program (`docs/testing.md`) and, once the file is read, files in a temporary
  folder.

A `-git` build that reports `2.6.0` is `exact` under schema contract §11.1, although it may
contain newer options. Whether to warn about it is a contract question (§13).

---

## 9. Module design (proposal)

### 9.1 Locations

Locations are defined by the module in C++ (schema contract §9.1). Version 1 needs two:

| Location id | Format | Scope | Monitors in | Path root | File |
|---|---|---|---|---|---|
| `main` | json | global | | `main` | `<config>/caelestia/shell.json` |
| `main_monitor` | json | monitor | `files` | `main_monitor` | `<config>/caelestia/monitors/<monitor>/shell.json` |

- An option's monitor binding uses the same path as its global binding, from the root of each
  file: `bar.persistent` is `["bar", "persistent"]` in both.
- The two locations are different files, so they have different path roots.
- `shell-tokens.json` would be two more locations (`tokens`, `tokens_monitor`) in a later
  version.

### 9.2 Reading

- Read the file as Caelestia does (§4.2). The parser, and what it does with duplicate keys, is
  the core's choice (§13).
- **Not valid JSON**: never write the file; show the error with its line, and offer to restore
  a HyprConfig backup if there is one. Under ui-bridge §5.1 the whole target becomes
  `Failed`. Keeping the other files (the per-monitor ones) editable meanwhile would need a
  contract change (§13).
- **Empty file**: Caelestia treats it as a parse error, and so does the module. Replacing it
  with a new file is not an operation ui-bridge offers (§13); until then the user fixes or
  deletes the file by hand.
- **Root is not an object**: same as not valid JSON.
- **Symlink or read-only file.** Home Manager (NixOS) writes `shell.json` as a link into the
  read-only Nix store. When the file or its target cannot be written, the module should open
  it read-only and say why. ui-bridge has no read-only state for one file (no issue code, no
  lock reason), so this needs a contract addition (§13). Whether to write through a writable
  symlink is also open (§13).
- **Monitor list**: the connected monitors (from `hyprctl monitors`, through the core) plus
  every folder under `monitors/`. A folder for a monitor that is not connected is listed as
  "not connected" (schema contract §7). A name that fails the check of schema contract §13,
  rule 3 is shown as unsupported and left alone.

### 9.3 Writing

The contracts already require most of it (schema contract §12, ui-bridge §8.1). For Caelestia
specifically:

- Write the same format Caelestia writes: `QJsonDocument::Indented`, keys sorted. Then a save
  from either program changes only the lines that really changed.
- Keep every key the schema does not know, and every value the user did not touch, with the
  same value as read. That also keeps Caelestia's quarantined content (§4.5). A
  `QJsonDocument` round trip may change how a number is written (`5.0` becomes `5`), never the
  value.
- Atomic write (temporary file and rename), as the core does anyway. Caelestia handles a
  renamed file (§6).
- Create `monitors/<monitor>/` when the first override for that monitor is saved, with default
  permissions, as Caelestia does (`QDir::mkpath`).
- Never write a file that did not parse (§9.2). Never produce invalid JSON.
- When a per-monitor file loses its last override, write `{}` or delete only the file. Never
  delete the `monitors/<monitor>/` folder: Caelestia watches the folder, and once it is gone
  the watch is lost for the rest of the session (§6). Which of the two is open (§13).

### 9.4 Living with Caelestia's own writes

- The core's check before every save, and the merge (ui-bridge §10), handle changes made by
  Nexus or by the VPN service.
- **A small race remains on Caelestia's side.** Caelestia needs about 50 ms to reload after
  HyprConfig saves. If, inside that window, Caelestia writes (a VPN connects, the user moves a
  Nexus slider), it writes its old values plus its own change, and HyprConfig's save is lost.
  The core would then see an outside change and reload, and the user's value would go back
  without a word. **Proposal for the core (#14 or a new issue):** after a save, keep the saved
  values for a few seconds; if an outside change in that time puts any of them back, tell the
  user instead of reloading silently. **(lab)**: try to reproduce with a VPN toggling during
  saves.
- **The race also runs the other way.** If Caelestia writes between the core's check before
  saving and the core's rename, the core's file replaces Caelestia's change. In practice that
  is mostly `utilities.vpn.enabled`, which then stays wrong until the VPN next connects or
  disconnects.

### 9.5 Applying

- Every option is `"x-apply": "live"` (§6), unless the lab finds one that is not.
- Caelestia has no reload IPC, so no option uses `reload`.
- **First override for a connected monitor without a folder**, or a new `shell.json` when
  `~/.config/caelestia/` did not exist at shell start: the change applies only after
  `caelestia shell -r -d` (§6). This depends on the folder, not on the option, and
  `x-apply` cannot say it. The module has to report "restart needed" for that save. How it
  reaches the UI is open (§13). The UI shows the command; it does not run it.
- **For the global file the notice is urgent.** Until Caelestia restarts, its next own write
  erases the new `shell.json` (§6). The UI says so plainly, right after the save.

### 9.6 Options that need special handling

| Options | Why | Proposal |
|---|---|---|
| `utilities.vpn.enabled`, `utilities.vpn.selectedProvider` | Written by the shell itself as state (§5.1). A value set in HyprConfig is overwritten at the next VPN change. | Show read-only, with a note that Caelestia manages them. |
| `general.apps.*`, `launcher.actions[].command`, `utilities.vpn.provider[].connectCmd` / `disconnectCmd` / `name` / `interface`, `general.idle.timeouts[].idleAction` / `returnAction` | Commands that the shell runs. A string `idleAction` or `returnAction` goes to `Hypr.dispatch` as it is (`daemons/IdleMonitors.qml`); a list is started as a program. A VPN `name` that Caelestia does not know is started as a program (`<name> up`), and `interface` is pasted unescaped into `sh -c` strings and passed to `pkexec wg-quick` (`services/VPN.qml`). | `"x-executes": true`: read-only in format version 1 (schema contract §13, rule 4). The note can add that Nexus edits `general.apps.*`. |
| `utilities.gameMode.options` | Caelestia pastes each key and value into a Lua request to Hyprland without escaping (`HyprExtras::applyOptions` in `Services/hyprextras.cpp`). It joins the entries into one hyprctl `[[BATCH]]` request separated by `;`, so a `;` in a key or value would add a second command. | Keys with format `hyprland-option`, values only int, number or bool, as the contract's example does. HyprConfig never writes anything else there. |
| `paths.wallpaperDir`, `paths.lyricsDir`, `general.language` | Defaults worked out at run time. | `x-defaultFromTarget`. |
| `paths.*Gif`, `paths.*Pic` | `root:/` paths. | `format: path`, shown as text. |
| enums | Read case-insensitively, written with the enum's own case. | `x-enumCaseInsensitive`. |
| Font `vaxes` maps | Free-form maps of font axes. | A map with number values. |

### 9.7 Showing Caelestia's problems

HyprConfig's validator covers more than Caelestia's (it also checks limits), but every problem
Caelestia reports should also show up in HyprConfig:

| Caelestia | HyprConfig |
|---|---|
| `UnknownOption` | Unknown key: preserved, shown in an "unknown keys" list, or as a migration candidate when the schema has a migration for it. |
| `TypeMismatch`, `InvalidValue` | Invalid value: shown and preserved, the UI offers to reset it (schema contract §12, rule 6). |
| `GlobalOption` | A key in a per-monitor file that the schema does not allow there: preserved, shown as "ignored by Caelestia on this monitor". |

---

## 10. Notes for the schema (#22) and the draft script (#17)

- **Source of truth: `plugin/src/Caelestia/Config/*.hpp`.** Each option is one macro:
  `CONFIG_PROPERTY(type, name, default)`, `CONFIG_GLOBAL_PROPERTY`, `CONFIG_ENUM_PROPERTY`,
  `CONFIG_SUBOBJECT`, `CONFIG_LIST`, and their `GLOBAL_` forms. Names, types, defaults and
  scopes all come from there. Enum names come from `Config/enums.hpp`. Unions use
  `.allowedTypes = settings::unionTypes<...>()`.
- **The README's example is incomplete.** It is meant to list every option (about 290 leaf
  values, most of them under `appearance.font`), but at least 8 options in the code are missing
  from it in 2.6.0, for example `general.language`, `bar.clock.showSeconds` and
  `background.wallpaperTransition`.
- **Limits.** The code has none (§4.4). Nexus has ranges for its sliders (for example
  `notifs.defaultExpireTimeout` 1000–60000 in steps of 500, `services.maxVolume` 0.5–2.0).
  Those are official, so they can be the schema's `minimum`, `maximum` and `x-step`. Options
  Nexus does not show need limits chosen by hand and written down in the PR.
- **Units.** Nexus shows some values in other units than the file stores: seconds for
  millisecond values, percent for fractions (`services.audioIncrement` is stored as `0.1` and
  shown as `10 %`). The schema's `x-unit` describes the stored value.
- **Labels.** Nexus's labels and help texts (`Tr.tr("…")`) are a good start for the schema's
  English texts, rewritten in our own words.
- Nexus covers about 100 options, only global ones. HyprConfig covers all of them and the
  per-monitor files.

---

## 11. Notes for the Hyprland module (Nullzeiger's area)

These concern #15 and #16 and are for the Hyprland module's owner to decide. All four were
answered in #38; each answer is at the end of its point. The lab still has to confirm points 2
and 3.

1. **Caelestia 2.6.0 is made for Hyprland 0.57.** Its release notes say "update for Hyprland
   0.57": it now uses workspace addresses from Hyprland 0.57 instead of ids, and it dropped
   hyprlang support. Whether it still runs on 0.56 was not checked **(lab)**. Hyprland 0.57.2
   was released on 2026-11-09. A Caelestia user on the current release most likely runs 0.57.x.
   **Answer:** both, with one schema file for 0.56 and one for 0.57 (#73).
2. **The Caelestia dotfiles own `~/.config/hypr/`.** The CLI copies the dotfiles' `hypr/`
   folder there and records each file. Their README says never to edit files in
   `~/.config/hypr/`. When the user has changed a file there and the dotfiles change it too,
   `caelestia update` leaves the user's file and writes the new one next to it as `.new`. So:
   - adding `require("hyprconfig")` to `~/.config/hypr/hyprland.lua` breaks clean updates
     for these users;
   - `~/.config/caelestia/hypr-user.lua` is the place the dotfiles offer for the user's own
     config. It is loaded last, so HyprConfig's values win over the dotfiles' values, and
     `caelestia update` never touches it;
   - a new file such as `~/.config/hypr/hyprconfig.lua` is not one the CLI recorded, so updates
     leave it alone, and `require("hyprconfig")` finds it, because the dotfiles load their
     own files from `~/.config/hypr/` with `require`. **(lab)**

   **Answer:** the line goes in `hypr-user.lua` (`CLAUDE.md`).
3. The older installer (`install.fish`, which the CLI now calls "legacy") made `~/.config/hypr`
   a **symlink** into a git clone of the dotfiles. On such a system, a file written to
   `~/.config/hypr/` lands inside that git clone. **Answer:** HyprConfig writes through the link,
   with no warning. **(lab)**
4. The dotfiles also set many Hyprland options through `hypr-vars.lua` (borders, blur, gaps).
   With the `require` in `hypr-user.lua`, HyprConfig's values win, and a user who later edits
   `hypr-vars.lua` may not see their change. **Answer:** one sentence next to the `require` line,
   only for people with these dotfiles, says that values saved in HyprConfig win.

---

## 12. Test plan

### 12.1 Automated (Cmos, `tests/`)

Each test works in a temporary home (`docs/testing.md`), with hand-written files:

- Reading: global only; global + two monitors; a monitor folder without a file; unknown keys;
  invalid values; a global-only key in a monitor file; not valid JSON; empty file; root is an
  array; a read-only file; a symlink.
- Writing: only changed keys; reset removes the key; an override equal to the default stays;
  unknown keys and invalid values untouched; key order and indentation as Caelestia writes;
  lists written whole; command fields copied byte for byte; first override creates
  `monitors/<monitor>/`; the last override leaves `{}`.
- Outside changes: the file replaced by a rename while open; changed between read and save
  (merge and conflicts); changed right after a save with one saved value put back (§9.4).
- Monitor names: valid names, names failing the check, a folder for a disconnected monitor.
- Version: fake `version` program for stable, `-git` and unknown; the version file, valid, broken
  and too large; both missing.

### 12.2 In the lab (manual, Caelestia 2.6.0 installed)

1. Save from HyprConfig while the shell runs: the change shows at once, with the "Config
   loaded" notification.
2. Change an option in Nexus while HyprConfig is open: HyprConfig reloads; with unsaved edits,
   it reports a conflict on the next save.
3. First override for a connected monitor without a folder: confirm it needs a restart; then
   with the folder present, confirm it applies live. Then start the shell without
   `~/.config/caelestia/`, let HyprConfig create `shell.json`, change something in Nexus, and
   confirm that Caelestia's write erases HyprConfig's file (§6).
4. Two and three monitors, one of them unplugged: overrides of the unplugged one stay and apply
   when it comes back.
5. VPN connecting and disconnecting while saving: try to reproduce the race of §9.4.
6. A file with an unknown key and a bad value: Caelestia and HyprConfig report the same
   problems.
7. Every option in the schema: changed once from HyprConfig, checked that it applies live
   (spread over several sessions; record results in the PR, `docs/testing.md`).
8. With the Caelestia dotfiles: `require("hyprconfig")` in `hypr-user.lua` works, and
   `caelestia update` leaves `hyprconfig.lua` and `hypr-user.lua` alone.
9. The same with `~/.config/hypr` as a symlink (§11, point 3).
10. Where the version is, with `caelestia-shell` 2.6.0 and with a current `caelestia-shell-git`
    (§8.2).

---

## 13. Open questions

For both maintainers. None of them blocks the start of #21.

1. **Restart because of a new folder** (§6, §9.5). `x-apply` is per option, but here the need
   comes from the file system. Options: the module adds the affected options to
   `Target.restartOptions` for that save, or a new issue code for "applies after restarting
   the target". Both change the contract: ui-bridge §8.2 fills `restartOptions` only from
   options whose `applyMode` is `Restart`, so adding `Live` options there would make the two
   disagree. Recommendation: the first, as the smallest change; it still needs both of us.
2. **Lost save after a Caelestia write** (§9.4). Is the post-save check worth it, and is it in
   the core (#14) or in the module?
3. **Symlinks** (§9.2). Write through a writable symlink, or always open read-only?
   Recommendation: write through, so dotfile managers that link `shell.json` keep working,
   and say so in the UI.
4. **Empty per-monitor files.** Leave `{}`, or delete the file when the last override goes?
   Both are safe for Caelestia's watcher; deleting the folder is not (§9.3). Recommendation:
   leave `{}`, so no delete is needed at all.
5. **Tokens file.** Bring `shell-tokens.json` in a later version, behind an "advanced" switch?
6. **Shell-managed options** (§9.6). Read-only with a note, or left out of the schema?
   Recommendation: read-only with a note, so the user can still see the value.
7. **Parser and duplicate keys** (core, §4.2). Qt keeps the last value and Caelestia's next
   write drops the earlier one. Options for the core's parser: refuse a file with duplicate
   keys, or accept it like Caelestia and report the duplicate. Recommendation: accept, show the
   value Caelestia uses (the last), and report the duplicate, so the user knows the earlier
   value disappears at the next save.
8. **`-git` builds** (contract, §8.2). Schema contract §11.1 calls them `exact`. Keep that, or
   warn? Recommendation: keep `exact`, which needs no contract change, and put the build in
   `reportedVersion` (for example `2.6.0 (caelestia-shell-git)`), so it shows on screen and in
   bug reports. The core already keeps the distributor, for bug reports only (#59).
9. **File states the bridge does not have** (contract, §9.2):
   - a read-only state for one file (a symlink into the Nix store, or no write permission),
     with an issue code or lock reason;
   - keeping the other files editable while one file of the target is broken, instead of the
     whole target being `Failed` (ui-bridge §5.1);
   - an operation that replaces an empty or broken file with a new one.

   Recommendation: the first one is needed for NixOS users; the other two can wait, since the
   user can fix the file by hand.

---

## 14. Sources

Caelestia shell, tag `v2.6.0` unless noted:

- [README: Configuring, per-monitor configuration, advanced configuration](https://github.com/caelestia-dots/shell/blob/v2.6.0/README.md#configuring)
- [`Settings/settingsfile.cpp`](https://github.com/caelestia-dots/shell/blob/v2.6.0/plugin/src/Caelestia/Settings/settingsfile.cpp): reading, watching, retries, atomic writes, debounce
- [`Settings/node.cpp`](https://github.com/caelestia-dots/shell/blob/v2.6.0/plugin/src/Caelestia/Settings/node.cpp), [`objectnode.cpp`](https://github.com/caelestia-dots/shell/blob/v2.6.0/plugin/src/Caelestia/Settings/objectnode.cpp), [`listnode.cpp`](https://github.com/caelestia-dots/shell/blob/v2.6.0/plugin/src/Caelestia/Settings/listnode.cpp), [`quarantine.cpp`](https://github.com/caelestia-dots/shell/blob/v2.6.0/plugin/src/Caelestia/Settings/quarantine.cpp): overrides, sparse output, quarantine, lists
- [`Settings/codecs.cpp`](https://github.com/caelestia-dots/shell/blob/v2.6.0/plugin/src/Caelestia/Settings/codecs.cpp): accepted JSON types
- [`Settings/macros.hpp`](https://github.com/caelestia-dots/shell/blob/v2.6.0/plugin/src/Caelestia/Settings/macros.hpp), [`Settings/singleton.hpp`](https://github.com/caelestia-dots/shell/blob/v2.6.0/plugin/src/Caelestia/Settings/singleton.hpp), [`Settings/layerregistry.hpp`](https://github.com/caelestia-dots/shell/blob/v2.6.0/plugin/src/Caelestia/Settings/layerregistry.hpp): option declarations, per-monitor layers
- [`Config/rootnodes.cpp`](https://github.com/caelestia-dots/shell/blob/v2.6.0/plugin/src/Caelestia/Config/rootnodes.cpp), [`Config/common.cpp`](https://github.com/caelestia-dots/shell/blob/v2.6.0/plugin/src/Caelestia/Config/common.cpp), [`State/rootnodes.cpp`](https://github.com/caelestia-dots/shell/blob/v2.6.0/plugin/src/Caelestia/State/rootnodes.cpp): file names and folders
- [`Config/`](https://github.com/caelestia-dots/shell/tree/v2.6.0/plugin/src/Caelestia/Config): every option, its type, default and scope
- [`services/VPN.qml`](https://github.com/caelestia-dots/shell/blob/v2.6.0/services/VPN.qml), [`modules/nexus/`](https://github.com/caelestia-dots/shell/tree/v2.6.0/modules/nexus): writers of `shell.json`
- [`extras/version.cpp`](https://github.com/caelestia-dots/shell/blob/v2.6.0/extras/version.cpp), [`CMakeLists.txt`](https://github.com/caelestia-dots/shell/blob/v2.6.0/CMakeLists.txt): version program and install paths
- [Commit `d80556bc2e37`](https://github.com/caelestia-dots/shell/commit/d80556bc2e37e6aaabce57157a8723ba38d82289) removes the version program; [`caelestiaSetup.cmake`](https://github.com/caelestia-dots/lib/blob/3bef83509c339ae7dde8614fea28d3a3d9de7f84/cmake/caelestiaSetup.cmake) of `caelestia-dots/lib` writes the version file
- [Release notes](https://github.com/caelestia-dots/shell/releases) for 2.0.0 to 2.6.0, and [PR #2260](https://github.com/caelestia-dots/shell/pull/2260) (Hyprland 0.57)

Caelestia CLI, tag `v1.1.4`:

- [`utils/version.py`](https://github.com/caelestia-dots/cli/blob/v1.1.4/src/caelestia/utils/version.py): `caelestia --version`
- [`utils/dots/deployer.py`](https://github.com/caelestia-dots/cli/blob/v1.1.4/src/caelestia/utils/dots/deployer.py), [`diff.py`](https://github.com/caelestia-dots/cli/blob/v1.1.4/src/caelestia/utils/dots/diff.py), [`legacy.py`](https://github.com/caelestia-dots/cli/blob/v1.1.4/src/caelestia/utils/dots/legacy.py): how the dotfiles are installed and updated

Caelestia dotfiles, commit `0cbe0a172f9a`:

- [README: Configuring](https://github.com/caelestia-dots/caelestia/blob/0cbe0a172f9a/README.md#configuring), [`hypr/hyprland.lua`](https://github.com/caelestia-dots/caelestia/blob/0cbe0a172f9a/hypr/hyprland.lua), [`manifest.toml`](https://github.com/caelestia-dots/caelestia/blob/0cbe0a172f9a/manifest.toml)

AUR: [`caelestia-shell`](https://aur.archlinux.org/packages/caelestia-shell) and
[`caelestia-shell-git`](https://aur.archlinux.org/packages/caelestia-shell-git) PKGBUILDs.
