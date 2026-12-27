# Hyprland module: how Hyprland loads its config, and what the module does about it

| | |
|---|---|
| **Status** | Describes the code in `src/modules/hyprland/`. Not a contract. Owner: Nullzeiger (`docs/team.md`). |
| **Issues** | #15 (writing and reloading), #75 (values set outside HyprConfig) |
| **Based on** | Hyprland [`v0.56.2`](https://github.com/hyprwm/Hyprland/tree/v0.56.2) and [`v0.57.2`](https://github.com/hyprwm/Hyprland/tree/v0.57.2), read on 2026-12-23. Both behave the same in everything below. |

Everything about Hyprland below comes from reading its source (§5). Nothing was tested with a real
Hyprland yet. Points marked **(lab)** must be confirmed in the test lab.

The contracts win over this file.

---

## 1. The file

The module has one file, `<config>/hypr/hyprconfig.lua`. Only HyprConfig writes it, always whole:
one call of `hl.config` with the values that the user changed. The core writes it. The module only
makes its text (`configtext.h`).

The user's own config loads it with `require("hyprconfig")`. The app shows that line and never
opens the user's files (`CLAUDE.md`).

## 2. The programs it starts

Two, with fixed arguments:

| Call | When | Limits |
|---|---|---|
| `hyprctl reload` | After a save, an undo or a migration that wrote the file | 4 seconds, 4 KiB of output |
| `hyprctl -j monitors all` | At the start, and when Qt says that a monitor came, went, moved or changed its size | 3 seconds, 256 KiB of output |

- `main()` gives the module the absolute path of `hyprctl`.
- There is no shell, and nothing from a schema, a file or the user goes into the call.
- The output of `reload` is only compared with `ok`. It is never shown or logged.
- That of `monitors` is untrusted text (`monitorreader.h`). The app takes the name, the place, the size,
  the scale and the rotation of each monitor, and uses none of it when a part of that is not as
  expected. A description or a mode that is not is only left out. With `all`, Hyprland also tells the
  monitors that are turned off. For those, the place and the size are from before, so the app only takes
  the name, the description and the modes.

The core also runs `hyprctl -j version` to find the version (`src/core/versiondetect.h`). All of them go
through `src/core/programrun.h`.

## 3. Why it asks for a reload every time

Hyprland watches its config files and reloads by itself when one changes, so most options are
"live". That is not enough after a save:

- **It only watches files that it has loaded.** When `hyprconfig.lua` does not exist yet,
  `require("hyprconfig")` fails and the file is not watched. Hyprland does not notice when the
  first save creates it.
- **The user can turn the watching off** with `misc.disable_autoreload`.
- **It misses a change that comes too soon.** After a reload, Hyprland renews its watches a moment
  later. Until then it still watches the file that the save replaced.
- **It says nothing when it is done**, and the core has to know that before it asks Hyprland for
  values (bridge contract §6.8).

So after most saves Hyprland reloads twice: once by itself and once because of the module. The
result is the same, but the user's config runs twice. **(lab)**: check that this does not flicker
or start programs twice.

## 4. What the answer means

`hyprctl reload` answers `ok` after the reload. The module reports `Done` only for exit code 0 and
exactly that answer: `hyprctl` also ends with 0 when Hyprland answers `unknown request`.

It reports `Failed` for anything else: Hyprland is not running, HyprConfig was started outside
Hyprland's session, `hyprctl` is missing, or there was no answer in 4 seconds. The saved file stays,
and applies the next time Hyprland loads its config.

**`ok` does not mean that the values are in use.** Hyprland also answers `ok` when:

- the user's `hyprland.lua` has a syntax error, and the old values stay;
- the user's config does not load `hyprconfig.lua`;
- the user's config sets the same option again after loading it.

The module cannot tell these apart yet, so it never gives the notice `OwnFileNotLoaded`. Asking
Hyprland for its values (#75) is what makes that possible.

## 5. Where this is in Hyprland's source

- Watching: `src/config/shared/inotify/ConfigWatcher.cpp`. `getConfigPaths()` gives the files that
  were loaded; `src/config/supplementary/propRefresher/PropRefresher.cpp` renews the watches.
- Loading: `reload()`, `safeLuaRequire()` and the searcher in `reinitLuaState()`, in
  `src/config/lua/ConfigManager.cpp`. The user's config may run for 1.5 seconds.
- Answering: `reloadRequest()`, in `src/debug/HyprCtl.cpp` (0.56) and `src/ipc/s1/Commands.cpp`
  (0.57).
- The program: `hyprctl/src/main.cpp`. It waits 5 seconds for an answer.
