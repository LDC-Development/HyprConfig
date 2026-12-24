# Hyprland module: how Hyprland loads its config, and what the module does about it

| | |
|---|---|
| **Status** | Describes the code in `src/modules/hyprland/`. Not a contract. Owner: Nullzeiger (`docs/team.md`). |
| **Issues** | #15 (writing and reloading), #75 (values set outside HyprConfig) |
| **Based on** | Hyprland [`v0.56.2`](https://github.com/hyprwm/Hyprland/tree/v0.56.2) and [`v0.57.2`](https://github.com/hyprwm/Hyprland/tree/v0.57.2), read on 2026-12-23 and 2026-12-24. Both behave the same in everything below. |

Everything about Hyprland below comes from reading its source (§6). Nothing was tested with a real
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

One, `hyprctl`:

| Call | When | Limits |
|---|---|---|
| `hyprctl reload` | After a save, an undo or a migration that wrote the file | 4 seconds, 4 KiB of output |
| `hyprctl -j configerrors` | Before the questions below | 2 seconds, 16 KiB of output |
| `hyprctl -j getoption <name>` | Once for each option, when the app starts and after each operation (§5) | 2 seconds, 16 KiB of output |

- `main()` gives the module the absolute path of `hyprctl`.
- There is no shell, and nothing from the user or from their files goes into a call.
- `<name>` is the only part that changes. It comes from the schema that the app ships: the path of
  the option, joined with `.`. Each part of it may only have letters, digits and `_`, and does not
  start with a digit, so it can't be read as a flag or as another request. An option with any other
  path is not asked about.
- The output of `reload` is only compared with `ok`. That of the others is read as data (§5). None
  of it is ever logged.

The core also runs `hyprctl -j version` to find the version (`src/core/versiondetect.h`). Both go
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

The module cannot tell these apart from this answer. The core finds the second one with the answers
of §5, and adds the notice `OwnFileNotLoaded` (module contract §5.3).

## 5. What the user's own files set

The app never opens the user's files, so it asks Hyprland, which has loaded them.
`hyprctl -j getoption <name>` answers with the value in use and with `set`: whether any file sets
the option.

```json
{"option": "decoration.rounding", "int": 15, "set": true }
```

`optionquery.h` asks, one call after the other, and `optionanswer.h` reads the answers.

**All or nothing.** With an error in the user's config, Hyprland may still use values from before
it. So the module asks for the errors first, and then nothing is known when there is one, when a
call fails, or when one gets no answer in 2 seconds. The same goes when all of it takes longer than
2 minutes, and then the module stops asking. A newer question or a save ends the one before.

**One option that can't be read is unknown,** and the others still count. The answer must be the
whole JSON object with just the three members above, for the option that was asked about, with the
value in the member that the type of the schema expects:

| In the schema | Member | Example |
|---|---|---|
| boolean | `bool` | `true` |
| integer | `int`, or `font_weight` as text | `15`, `"700"` |
| number | `float` | `0.350000` |
| color | `int`, as `0xAARRGGBB` | `4281584895` is `#33CCFFFF` |
| other text | `str` | `"master"` |
| two numbers | `vec2` | `[2,3]` |
| gaps | `css`: top, right, bottom, left | `"1 2 3 4"` |
| gradient | `gradient`: colors as `AARRGGBB` without the zeros in front, then the angle | `"ee33ccff 45deg"` |

After that, the core checks the value against the schema, like any other.

**Which file loads HyprConfig's.** The notice tells the user where to add the line. With Caelestia's
dotfiles that is `~/.config/caelestia/hypr-user.lua`. The module only looks whether that file
exists. It never opens it.

### Limits

- **Text is not escaped by Hyprland.** One with a `"` in it makes the JSON invalid, and JSON would
  read a `\` in it, as in `\bkitty\b`, as part of another character. Both are unknown. The rule
  about the three members keeps such text from passing as something else.
- **`set` stays `true` for a value that HyprConfig's own file sets,** so nobody can tell whether the
  user's files set it as well. The app says that it does not know (bridge contract §6.8).
- **Angles can be one degree low.** Hyprland keeps them in radians and cuts off the fraction: 46
  comes back as 45.
- **`decoration.blur.variant`** (0.57) is text in the config and a number in the answer. It is
  unknown when it is set.
- **An old `hypr-user.lua`** that is left after removing Caelestia's dotfiles makes the notice name
  that file.
- **(lab)**: how long the more than 300 calls take on a real system, and that they do not make
  Hyprland stutter.

## 6. Where this is in Hyprland's source

- Watching: `src/config/shared/inotify/ConfigWatcher.cpp`. `getConfigPaths()` gives the files that
  were loaded; `src/config/supplementary/propRefresher/PropRefresher.cpp` renews the watches.
- Loading: `reload()`, `safeLuaRequire()` and the searcher in `reinitLuaState()`, in
  `src/config/lua/ConfigManager.cpp`. The user's config may run for 1.5 seconds.
- Answering: `reloadRequest()`, in `src/debug/HyprCtl.cpp` (0.56) and `src/ipc/s1/Commands.cpp`
  (0.57).
- Values: `dispatchGetOption()` and `configErrorsRequest()`, in the same two files. The texts come
  from `src/config/values/types/`.
- The program: `hyprctl/src/main.cpp`. It waits 5 seconds for an answer.
