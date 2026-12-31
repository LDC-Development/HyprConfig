# Hyprland module: how Hyprland loads its config, and what the module does about it

| | |
|---|---|
| **Status** | Describes the code in `src/modules/hyprland/`. Not a contract. Owner: Nullzeiger (`docs/team.md`). |
| **Issues** | #15 (writing and reloading), #75 (values set outside HyprConfig), #190, #193, #195 (lists, and trying a change) |
| **Based on** | Hyprland [`v0.56.2`](https://github.com/hyprwm/Hyprland/tree/v0.56.2) and [`v0.57.2`](https://github.com/hyprwm/Hyprland/tree/v0.57.2), read on 2026-12-23, 2026-12-24 and 2026-12-27. Both behave the same in everything below. |

Everything about Hyprland below comes from reading its source (§7). Nothing was tested with a real
Hyprland yet. Points marked **(lab)** must be confirmed in the test lab.

The contracts win over this file.

---

## 1. The file

The module has one file, `<config>/hypr/hyprconfig.lua`. Only HyprConfig writes it, always whole:
one call of `hl.config` with the values that the user changed, and the calls for the lists, such as
one `hl.monitor` for each monitor. The core writes it. The module only makes its text
(`configtext.h`).

**The lists** ([`contracts/hyprland-lists.md`](contracts/hyprland-lists.md)) are options in the
location `calls`. `listcalls.h` turns each one into its calls, one on each line, with a file for each
larger list, such as `shortcutcalls.cpp`. The function of Hyprland and the names of its fields are
fixed text there, of a type that only takes literals (`core/luacall.h`), so no name from a schema or a
value can become code. A list that the module does not know makes a save fail. An action that it does
not know is left out. A test checks that it knows all that the schemas offer.

- **Rules** (`rulecalls.h`): a window rule that is turned off, is for no window or changes nothing is
  left out. The name that the user gives a rule is never written. Hyprland joins rules with the same
  name, also with one in the user's own files.
- **Environment variables** come first in the file, before `hl.config`. Every program that Hyprland
  starts gets them, so their names are a closed list in the schema. A test has the same list, so a new
  name is always a change of both. The module also leaves out any name that starts with `LD_`.
- **Commands** (`commandcalls.h`) are in the file only for a shortcut that runs one and for the programs
  to start. Each is one escaped string, and nothing else of the user is in the same call. The core asks
  the user before a command gets here ([`contracts/ui-bridge.md`](contracts/ui-bridge.md) §8.5). The
  module does not go by the names in the schema: it takes a command only from the field that the core
  asks about, and checks the text again. The programs are inside the one Lua function in the file, which
  Hyprland calls when it starts. They are never sent to `hyprctl eval` (§6), where they would run at
  once. The app never runs a command.
- **Devices** (`devicecalls.h`): only the settings that count for the kind of device, and none that the
  user did not set, but for `enabled`.
- **Animations** (`animationcalls.h`): the speed of all of them is 5 curves and 31 animations, those of
  Hyprland's example and the ones that follow them. A spring has no duration in Hyprland, so it gets
  another stiffness and damping instead. The names of our curves start with `hyprconfig_`, so none of
  the user's own changes.

The user's own config loads it with `require("hyprconfig")`. The app shows that line and never
opens the user's files (`CLAUDE.md`).

## 2. The programs it starts

One, `hyprctl`:

| Call | When | Limits |
|---|---|---|
| `hyprctl reload` | After a save, an undo or a migration that wrote the file, and to take back a change that was tried (§6) | 4 seconds, 4 KiB of output |
| `hyprctl eval <calls>` | When the user tries a change of the monitors (§6) | 4 seconds, 4 KiB of output |
| `hyprctl -j monitors all` | At the start, and when Qt says that a monitor came, went, moved or changed its size | 3 seconds, 256 KiB of output |
| `hyprctl -j binds`, `hyprctl -j globalshortcuts` and `hyprctl -j devices` | After the questions about options (§5) | 2 seconds, 1 MiB of output |
| `hyprctl -j --batch "configerrors;getoption <name>;…"` | When the app starts, after each operation, and when the user comes back to the window: as often as it takes to ask about every option, about 15 times (§5) | 2 seconds, 64 KiB of output |

- `main()` gives the module the absolute path of `hyprctl`.
- There is no shell, and nothing from the user or from their files goes into a call, but for `eval`
  (§6).
- In the questions, the names are the only part that changes. Each comes from the schema that the app ships: the path
  of the option, joined with `.`. Each part of it may only have letters, digits and `_`, and does not
  start with a digit, so it can't be read as a flag, or as the end of a request and the start of
  another. An option with any other path is not asked about.
- The output of `reload` and `eval` is only compared with `ok`. That of the others is read as data
  (§5). None of it is ever logged.
- That of `monitors` is untrusted text (`monitorreader.h`). The app takes the name, the place, the size,
  the scale and the rotation of each monitor, and uses none of it when a part of that is not as
  expected. A description or a mode that is not is only left out. With `all`, Hyprland also tells the
  monitors that are turned off. For those, the place and the size are from before, so the app only takes
  the name, the description and the modes.

The core also runs `hyprctl -j version` to find the version, and `hyprctl -j status` to find out which
configuration Hyprland uses (`src/core/versiondetect.h`). All of them go through
`src/core/programrun.h`.

**The old configuration.** Hyprland 0.56 uses `hyprland.lua` when there is one, and `hyprland.conf` if
not. With `hyprland.conf`, `status` says `"configProvider": "hyprlang"`, and Hyprland can't load
`hyprconfig.lua`. So the app says what to do, and offers nothing to change (bridge contract §5.2,
`OldConfigFormat`). 0.57 only knows `hyprland.lua`.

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

The app never opens the user's files, so it asks Hyprland, which has loaded them. `getoption <name>`
answers with the value in use and with `set`: whether any file sets the option.

```json
{"option": "decoration.rounding", "int": 15, "set": true }
```

`optionquery.h` asks, one call after the other, and `optionanswer.h` reads the answers.

**Several options in one call.** Starting `hyprctl` for each of the 374 options of 0.57 would take
seconds on a slow computer. With `--batch`, it sends several requests at once, and Hyprland answers
them in one go, with three newlines between the answers.

- **A call never has more than 1000 bytes for Hyprland.** 0.56 reads 1023 bytes at a time, and after a
  full piece it waits for more, with the whole desktop standing still. With a request of exactly that
  size, or a multiple of it, that lasts until `hyprctl` gives up after 5 seconds. An option whose name
  is too long for a call of its own is not asked about, and stays unknown.
- **Hyprland does not escape text,** so one with empty lines in it looks like more answers. When the
  number of answers is not that of the requests, the module asks about each option of that call
  alone. Then only the one with that text stays unknown.
- `hyprctl --batch` ends with 0 also when it can't reach Hyprland, so only the text counts.

**All or nothing.** With an error in the user's config, Hyprland may still use values from before
it. So each call asks for the errors too, and nothing is known when there is one, when a call fails,
or when one gets no answer in 2 seconds. The same goes when all of it takes longer than 30 seconds,
and then the module stops asking. A newer question or a save ends the one before.

**The lists are no options of Hyprland,** and what the user's own files have comes on top of them. So
after the options, the module asks for the things themselves, where Hyprland can list them
(`listanswer.h`):

- `binds` has every shortcut: the modifiers as bits, the key and a description. What a shortcut runs
  is not there. 0.56 says `__lua` for all of them. 0.57 has the name of the action, such as `exec_cmd`,
  and the module gives it as the description of a shortcut that has none.
- The module leaves out what the form of our shortcuts can't say: other modifiers, submaps and
  `catchall`. For keys held together that are no modifiers, Hyprland only tells the last one, so
  `SUPER + A + B` looks like `SUPER + B`.
- `globalshortcuts` has what running programs offer.
- `devices` has the connected mice, touchpads and keyboards. Hyprland lists touchpads as mice, so the
  module goes by the name: with `touchpad` or `trackpad` in it. For a keyboard without a layout it
  answers with something that is no JSON (`none`), and then the app has no devices to offer.
- Nobody asks for the animations. Hyprland does not tell which file set one, and only the last one
  counts, so there is no clash to warn about.
- Gestures can't be listed. When the user's own files have the same one, Hyprland keeps that one and
  reports an error for the line of `hyprconfig.lua`. The module knows this error by its text, and the
  core tells the user which gesture it is.

A list that gets no answer is unknown, and the options are not.

**One option that can't be read is unknown,** and the others still count. The answer must be the
whole JSON object with just the three members above, for the option that was asked about, with the
value in the member that the type of the schema expects:

| In the schema | Member | Example |
|---|---|---|
| boolean | `bool` | `true` |
| integer | `int` | `15` |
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
- **The weight of a font** (`group.groupbar.font_weight_active` and `font_weight_inactive`) is always
  unknown. Hyprland only answers `invalid type (internal error)`: `CLuaConfigFontWeight::underlying()`
  names a type that `dispatchGetOption()` does not look for. Once that is fixed, the answer has a
  `font_weight` with the number as text, and the module reads it.
- **An old `hypr-user.lua`** that is left after removing Caelestia's dotfiles makes the notice name
  that file.
- **(lab)**: how long the calls take on a real system, and that they do not make Hyprland stutter.

## 6. Trying a change of the monitors

The core has the user try a change of the monitors before any file has it, and counts down (bridge
contract §8.4). The module gives Hyprland the same calls that the file would have, on one line
(`trialrequest.h`):

```sh
hyprctl eval 'hl.monitor({ output = "DP-1", disabled = false, scale = 1.25 }); hl.monitor({ … })'
```

Hyprland uses them at once and answers `ok`, or a line for each mistake. `hyprctl reload` takes them
back: Hyprland forgets everything that it did not read from its files.

- **The text has no `/`.** `hyprctl` and Hyprland look for `/` and a word anywhere in a request to
  tell what it asks for, so `/dispatch` inside a text would count as another request. No valid value of
  these lists has one. The module looks once more, and does not send a text with one.
- **Its length is never a multiple of 1023** with what `hyprctl` puts in front of it, for the reason of
  §5. When it is, there is one more space at the end.
- **What is taken away can't be tried.** Hyprland joins the calls for the same monitor. So an item that
  the user removed, or a field that they took out of an item, keeps its old value until the save.
- When Hyprland does not answer `ok`, it may still have taken a part. So the core always asks for the
  reload.
- **(lab)**: that a monitor without a picture comes back after the 15 seconds.

## 7. Where this is in Hyprland's source

- Watching: `src/config/shared/inotify/ConfigWatcher.cpp`. `getConfigPaths()` gives the files that
  were loaded; `src/config/supplementary/propRefresher/PropRefresher.cpp` renews the watches.
- Loading: `reload()`, `safeLuaRequire()` and the searcher in `reinitLuaState()`, in
  `src/config/lua/ConfigManager.cpp`. The user's config may run for 1.5 seconds.
- Answering: `reloadRequest()`, in `src/debug/HyprCtl.cpp` (0.56) and `src/ipc/s1/Commands.cpp`
  (0.57).
- Values: `dispatchGetOption()` and `configErrorsRequest()`, in the same two files. The texts come
  from `src/config/values/types/`.
- Several requests at once: `dispatchBatch()`, in `src/debug/HyprCtl.cpp` (0.56) and
  `src/ipc/s1/S1.cpp` (0.57). How a request is read: `hyprCtlFDTick()` in the first, and
  `src/ipc/s1/Unix.cpp`, which does not wait for more.
- Which configuration: `getMainConfigPath()` in `src/config/supplementary/jeremy/Jeremy.cpp` chooses
  the file, and `src/helpers/SystemInfo.cpp` answers `status`.
- The program: `hyprctl/src/main.cpp`. It waits 5 seconds for an answer. It also has the words that it
  looks for in a request.
- Trying: `evalRequest()`, next to `reloadRequest()`, and `eval()` in
  `src/config/lua/ConfigManager.cpp`. The calls of the lists:
  [`contracts/hyprland-lists.md`](contracts/hyprland-lists.md) §11.
