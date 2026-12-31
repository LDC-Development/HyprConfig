# Contract: the lists of Hyprland

| | |
|---|---|
| **Status** | Approved, version 1 (issue [#188](https://github.com/LDC-Development/HyprConfig/issues/188)). Both maintainers (Nullzeiger, Cmos) approved it in [PR #212](https://github.com/LDC-Development/HyprConfig/pull/212). |
| **Amendments** | 1. Commands that the user chose: the action `run_command`, and the list `startup_programs` (§2, §4, §9.2, §10, §11; issues [#198](https://github.com/LDC-Development/HyprConfig/issues/198) and [#199](https://github.com/LDC-Development/HyprConfig/issues/199)). Files without them stay as they are, so the version stays 1 (§13). 2. The ready-made commands (§4; the same issues). |
| **Connects** | The schemas of Hyprland ↔ the Hyprland module ↔ the UI |
| **Depends on** | [`schema-format.md`](schema-format.md) with amendment 12, [`module-interface.md`](module-interface.md) with amendment 7, [`ui-bridge.md`](ui-bridge.md) with amendment 9 |
| **Based on** | Hyprland [`v0.56.2`](https://github.com/hyprwm/Hyprland/tree/v0.56.2) and [`v0.57.2`](https://github.com/hyprwm/Hyprland/tree/v0.57.2), read on 2026-12-27 (§11) |

Monitors, shortcuts, gestures, rules, variables, settings for one device and animations are not
single values: the user adds to them, changes them and takes things out. This file says how HyprConfig
keeps each one, and which call of Hyprland it becomes.

"Schema contract", "module contract" and "bridge contract" are the three files above. The words
**MUST**, **MUST NOT**, **SHOULD** and **MAY** are used as in RFC 2119.

---

## 1. One option for each list

**Each list is one option of the schema: a list of groups.** So the core already checks it, keeps it,
saves it with a backup, undoes it and shows it in the review, and the edit methods of the bridge
already add, change, move and remove its items (bridge contract §6.7). Only three things are new:

- the options are in a location of their own, `calls` (§2), and the module writes them as calls of
  their own, not in `hl.config`;
- a field can depend on another field of its item, and a list can say which fields make an item
  unique (schema contract §5.5);
- a change of the monitors is tried before it is saved (bridge contract §8.4).

**The schema has no Lua.** Its names (`shortcuts`, `move_window`, `keys`) are HyprConfig's own. The
module has, in its C++ code, the function for each list and the name that Hyprland gives each field.
A name from the schema is never written into the file.

---

## 2. The location `calls`

| Location | Format | Scope | Path root | `joins` | Meaning |
|---|---|---|---|---|---|
| `calls` | `lua` | `global` | `config` | yes | The calls in `hyprconfig.lua` other than `hl.config`. |

- It is in the same file as `config`, so it has the same path root (schema contract §9.1). Every path
  starts with `calls`, which is no option of Hyprland, so no path meets one of `config`.
- `joins` (schema contract §9.1): what is there comes on top of what the user's own files set.
  Hyprland is never asked whether such an option is set.

| Option | Path after `calls` | Function | Unique by | Order matters | Tried first |
|---|---|---|---|---|---|
| `monitors` (§3) | `monitors` | `hl.monitor` | `monitor` | no | yes |
| `shortcuts` (§4) | `shortcuts` | `hl.bind`, `hl.unbind` | `keys` | no | no |
| `touchpad_gestures` (§5) | `gestures` | `hl.gesture` | `fingers`, `direction`, `modifier` | no | no |
| `devices` (§6) | `devices` | `hl.device` | `device` | no | no |
| `animations.speed`, `animations.each` (§7) | `animation_speed`, `animations` | `hl.animation`, `hl.curve` | `animation` | no | no |
| `window_rules` (§8) | `window_rules` | `hl.window_rule` | | yes | no |
| `workspace_rules` (§8) | `workspace_rules` | `hl.workspace_rule` | `workspace` | no | no |
| `variables` (§9.1) | `variables` | `hl.env` | `name` | no | no |
| `startup_programs` (§9.2) | `startup_programs` | `hl.exec_cmd`, in `hl.on` | `command` | yes | no |

What the module writes:

- Each call is on one line, and each of these lines belongs to one item. So an error that Hyprland
  reports for a line of the file leads back to the item (module contract §4 and §5.3).
- The function and the names of the fields come from fixed text in the module. Every string from an
  item goes through the core's escaping function. A number or a boolean is written as such.
- The order in the file is fixed: variables, `hl.config`, curves and animations, monitors, devices,
  workspace rules, window rules, gestures, shortcuts, programs to start.
- A field that the item does not have is not written, unless a table below says so.
- **A command is only ever in two places:** `hl.dsp.exec_cmd("…")` for a shortcut (§4), and
  `hl.exec_cmd("…")` for a program to start (§9.2). It is the only argument, as one escaped string. The
  user chose and confirmed it (`CLAUDE.md`, "Commands chosen by the user"; bridge contract §8.5). The
  module takes it only from the field that the core asks about (`StoredValue::commandField`), so a schema
  that is wrong can't bring one in. It also checks again that the text can be a command, and does not
  write an item whose text can't.
- **It never writes any other command, code or anything that loads some.** No `exec_raw`, `plugin`,
  `permission`, `timer`, `define_submap`, `event` or `dispatch`, no `on_created_empty` in a workspace
  rule, no Lua function but the one in §9.2, and never the third argument of `hl.env`.

---

## 3. `monitors`

| Field | Type | In the call |
|---|---|---|
| `monitor`, required | `format: monitor` | `output` |
| `enabled` | boolean, default `true` | `disabled`, the opposite. Always written. |
| `mode` | `format: monitor-mode` | `mode` |
| `position` | `format: monitor-position` | `position` |
| `scale` | number, 0.5 to 4 | `scale` |
| `rotation` | 0 to 7, as in Wayland: normal, 90°, 180°, 270°, and the same four mirrored | `transform` |
| `mirror` | `format: monitor` | `mirror`: shows the same picture as that monitor |
| `vrr` | 0 to 3, as `misc.vrr` | `vrr` |
| `bit_depth` | 8 or 10 | `bitdepth` |

- **Joining.** Hyprland joins the calls for the same `output`, and the last value of each field wins.
  So a field without a value here keeps what the user's own files set for that name.
- A call for one name takes the place of a general one (`output = ""`) and of one by description
  (`desc:`), for every field. Where no call for the name sets a field, Hyprland uses its own defaults:
  the preferred mode, an automatic position and an automatic scale.
- **A monitor that is not connected** keeps its item. It is in the file, and counts again when the
  monitor comes back. The UI marks it as not connected (bridge contract §5.4).
- **A change is tried first** (bridge contract §8.4): the module sends the same calls with
  `hyprctl eval`, and takes them back with `hyprctl reload`. An item that the user removed can't be
  tried, because Hyprland has no call that forgets a monitor. What then applies is what the user's
  own files say.

---

## 4. `shortcuts`

| Field | Type | In the call |
|---|---|---|
| `keys`, required | `format: key-combination` | The first argument. |
| `action`, required | one of the names below | The second argument. |
| the values of the action | see below | |
| `trigger` | `press` (default), `repeat` while the keys are held, `release`, or `hold` for a while | `repeating`, `release`, `long_press` |
| `locked` | boolean, default `false` | `locked`: also works on the lock screen |
| `replaces` | boolean, default `false` | `hl.unbind` before it (below) |
| `description` | text, at most 80 characters | `description` |

**Actions.** Both versions have all of them.

| `action` | Values | The second argument |
|---|---|---|
| `close_window` | | `hl.dsp.window.close()` |
| `kill_window` | | `hl.dsp.window.kill()` |
| `float_window` | `state` | `hl.dsp.window.float({ action = … })` |
| `fullscreen` | `size` | `hl.dsp.window.fullscreen({ mode = … })` |
| `pin_window` | `state` | `hl.dsp.window.pin({ action = … })` |
| `center_window` | | `hl.dsp.window.center()` |
| `raise_window` | | `hl.dsp.window.bring_to_top()` |
| `resize_window` | `x`, `y` | `hl.dsp.window.resize({ x = …, y = …, relative = true })` |
| `move_window_by` | `x`, `y` | `hl.dsp.window.move({ x = …, y = …, relative = true })` |
| `drag_window` | | `hl.dsp.window.drag()`, with `mouse = true` |
| `drag_window_edge` | | `hl.dsp.window.resize()`, with `mouse = true` |
| `focus_direction` | `direction` | `hl.dsp.focus({ direction = … })` |
| `move_window` | `direction` | `hl.dsp.window.move({ direction = … })` |
| `swap_window` | `direction` | `hl.dsp.window.swap({ direction = … })` |
| `focus_next_window`, `focus_previous_window` | | `hl.dsp.window.cycle_next({ next = … })` |
| `focus_last_window` | | `hl.dsp.focus({ last = true })` |
| `focus_urgent_window` | | `hl.dsp.focus({ urgent_or_last = true })` |
| `go_to_workspace` | `workspace` | `hl.dsp.focus({ workspace = … })` |
| `move_to_workspace` | `workspace`, `follow` | `hl.dsp.window.move({ workspace = …, follow = … })` |
| `toggle_special_workspace` | `special` | `hl.dsp.workspace.toggle_special(…)` |
| `move_to_special_workspace` | `special`, `follow` | the same as `move_to_workspace`, with `special:` before the name |
| `focus_monitor` | `to`, `monitor` | `hl.dsp.focus({ monitor = … })` |
| `move_to_monitor` | `to`, `monitor`, `follow` | `hl.dsp.window.move({ monitor = …, follow = … })` |
| `move_workspace_to_monitor` | `to`, `monitor` | `hl.dsp.workspace.move({ monitor = … })` |
| `toggle_group` | | `hl.dsp.group.toggle()` |
| `focus_next_in_group`, `focus_previous_in_group` | | `hl.dsp.group.next()`, `hl.dsp.group.prev()` |
| `move_into_group` | `direction` | `hl.dsp.window.move({ into_group = … })` |
| `move_out_of_group` | | `hl.dsp.window.move({ out_of_group = true })` |
| `layout_command` | `layout_command` | `hl.dsp.layout(…)` |
| `global_shortcut` | `app_shortcut` | `hl.dsp.global(…)` |
| `screens` | `state` | `hl.dsp.dpms({ action = … })` |
| `log_out` | | `hl.dsp.exit()` |
| `run_command` | `command` | `hl.dsp.exec_cmd(…)` |
| `nothing` | | No `hl.bind` at all, only `hl.unbind`: turns off a shortcut that is set elsewhere. |

| Value | Type | Default |
|---|---|---|
| `state` | `toggle`, `on` or `off` | `toggle` |
| `size` | `fullscreen` or `maximized` | `fullscreen` |
| `direction` | `left`, `right`, `up` or `down` | `left` |
| `x`, `y` | whole numbers from -10000 to 10000, in pixels: to the right, and down | 0 |
| `workspace` | `format: workspace`, such as `3`, `e+1`, `previous` or `name:web` | `1` |
| `special` | the name of a special workspace: letters, digits, `_` and `-` | none: the one without a name |
| `follow` | boolean: go there with the window | `true` |
| `to` | `left`, `right`, `up`, `down`, `next`, `previous`, or `named` | `next` |
| `monitor` | `format: monitor`, only with `to` `named` | |
| `layout_command` | a closed list of what the layouts take, such as `togglesplit` | `togglesplit` |
| `app_shortcut` | `format: global-shortcut`, such as `caelestia:launcher` | |
| `command` | `format: command`, such as `playerctl next` | |

- Each value has an `x-when` on `action` (schema contract §5.5), so the user only sees those of the
  action they picked. An action whose value is missing, and has no default, is not written.
- With `drag_window` and `drag_window_edge`, `keys` ends in a button of the mouse, and `trigger` and
  `locked` do not count: Hyprland takes neither.
- **Shortcuts that are set elsewhere.** Two on the same keys both run. The bridge lists them
  (`itemsOutside`, bridge contract §6.9): the keys, and as `description` the text that the shortcut
  has or, in 0.57, the name of its action. What it runs is not known.
- **`replaces`** takes away all of those that are set before, on the same keys. `hl.unbind` compares
  the text of the keys, without case and spaces, and Hyprland does not tell that text. So the module
  writes one `hl.unbind` for each order of the modifiers, at most 24. A shortcut that is written in
  another way, such as `MOD4 + Q` or `code:24`, stays. The bridge then still lists it, also next to the
  action `nothing`: Hyprland does not list that one of HyprConfig itself (`isListed()`, module contract
  §5.3).
- **`run_command`.** Hyprland gives the text to `/bin/sh -c`. With `locked`, whoever is in front of the
  computer can run it without the password, so the bridge says that before it asks for a yes (bridge
  contract §8.5).
- **Ready-made commands** (`readyCommands()`, module contract §4; bridge contract §5.6) are a short list
  in `readycommands.cpp`: the volume, the microphone, the brightness, the music, a picture of the screen
  that can be pasted, and locking the screen. Those for the sound, the brightness and the music are the
  ones of Hyprland's own example. A test has the same list, so a change is always a change of both.
- Not here: submaps, keys held together that are not modifiers, the switch of a laptop's lid, and
  shortcuts for one keyboard only.

---

## 5. `touchpad_gestures`

| Field | Type | In the call |
|---|---|---|
| `fingers`, required | 2 to 5 | `fingers` |
| `direction`, required | `horizontal`, `vertical`, `left`, `right`, `up`, `down`, `swipe` (any), `pinch`, `pinch_in` or `pinch_out` | `direction` |
| `modifier` | `none` (default), `super`, `ctrl`, `alt` or `shift` | `mods` |
| `action`, required | see below | `action` |
| `speed` | number, 0.2 to 10, default 1 | `scale` |

| `action` | Values | In Hyprland |
|---|---|---|
| `workspace` | | `workspace` |
| `special_workspace` | `special` | `special`, with `workspace_name` |
| `move_window`, `resize_window`, `close_window` | | `move`, `resize`, `close` |
| `float_window` | `state` | `float`, with `mode` |
| `fullscreen` | `size` | `fullscreen`, with `mode` |
| `zoom` | `zoom`, a number from 1 to 10, default 2 | `cursor_zoom`, with `zoom_level` |
| `scroll` | | `scroll_move` |

The values are those of §4.

- Hyprland refuses a gesture that an earlier one covers, with the same fingers and modifier. So the
  module writes those with one direction first, then `horizontal`, `vertical` and `pinch`, then
  `swipe`.
- **One that is set elsewhere too.** Hyprland can't list gestures, and refuses the second one with an
  error in its configuration. The module recognizes this error, and the core tells the user which
  gesture it is and that the other one is in their own files (`SetElsewhere`, bridge contract §5.1).
  The app can't take that other one away: removing a gesture that is not there is an error too.

---

## 6. `devices`

The settings of a single mouse, touchpad or keyboard. They count instead of the options of the same
names under `input`, which are for every device.

| Field | Type | In the call |
|---|---|---|
| `device`, required | `format: input-device` | `name` |
| `kind`, required | `mouse`, `touchpad` or `keyboard` | Not written. It says which fields count. |
| `enabled` | boolean, default `true` | `enabled` |
| `sensitivity`, `accel_profile`, `left_handed`, `natural_scroll`, `scroll_factor` | as the option with that name | the same names; for a mouse or a touchpad |
| `tap_to_click`, `tap_and_drag`, `disable_while_typing`, `clickfinger_behavior`, `middle_button_emulation` | as the option with that name | the same names; for a touchpad |
| `kb_layout`, `kb_variant`, `kb_options`, `repeat_rate`, `repeat_delay`, `numlock_by_default` | as the option with that name | the same names; for a keyboard |

- This is a list and not a scope like the one for monitors, because Hyprland takes these settings in a
  call of their own, and only some options have one.
- Only `enabled` has a default, so that a device never looks turned off when it is not. Of the other
  fields, only what the user sets is written, and the rest follows `input`.
- The devices to pick from are in `Target.inputDevices` (bridge contract §5.6). One that is not
  connected keeps its item.

---

## 7. `animations.speed` and `animations.each`

**`animations.speed`**, a number from 0.25 to 4: how fast all animations are. 1 is the speed of
Hyprland's own example, and 2 is twice as fast.

- Hyprland has no single speed. It keeps one for each animation, and most configurations set about 17
  of them. So with this option the module writes the animations of Hyprland's example configuration,
  with their curves and styles, and each duration divided by the number.
- Hyprland does not use the duration of an animation with a spring. There, the spring itself changes:
  its damping is multiplied by the number, and its stiffness by the square of the number.
- An animation that the example leaves out follows another one in Hyprland, such as `windowsMove`, which
  follows `windows`. The module writes it like that one, or it would keep the speed that the user's own
  files give it. Only `borderangle`, `shadowangle` and `glowangle` are never written: they turn colors
  around, and are off until somebody wants them.
- They take the place of the ones that the user's own files set. The description of the option says so.
- When it is not set, none of this is written.

**`animations.each`**: animations with settings of their own. They come after those of the speed, and
the speed does not change them.

| Field | Type | In the call |
|---|---|---|
| `animation`, required | one of the 34 names that Hyprland has, such as `windowsIn` | `leaf` |
| `enabled` | boolean, default `true` | `enabled` |
| `curve` | a closed list of common curves, `custom` or `spring`; default `default` | `bezier` or `spring` |
| `duration` | 10 to 10000 ms, default 400. Not with a spring | `speed`, which counts in tenths of a second |
| `points` | four numbers from -1 to 2, for `custom` | `hl.curve` before it |
| `stiffness`, `damping`, `mass` | numbers above 0.5, for `spring` | `hl.curve` before it |
| `window_style`, `workspace_style`, `layer_style`, `angle_style` | what Hyprland takes for that kind of animation, such as `popin 80%` | `style` |

- Without `enabled`, only the name is written.
- The module defines the curves it uses, with names that start with `hyprconfig_`. So it never changes
  a curve of the user, and never needs one.

---

## 8. `window_rules` and `workspace_rules`

A window rule has a name for the user, the windows it is for, and what it changes:

| Field | Type | In the call |
|---|---|---|
| `name`, required | text, at most 80 characters | Not written: Hyprland joins rules with the same name, also with one of the user. |
| `enabled` | boolean, default `true` | A rule that is off is not written. |
| `match`, required | a group (below) | `match` |
| what it changes | below | the names below |

- **`match`:** `class`, `title`, `initial_class` and `initial_title` (`format: regex`), `floating`,
  `fullscreen`, `pinned`, `focused`, `grouped` and `xwayland` (booleans), and `workspace`. A window has
  to match all of them. A rule with an empty `match` is for no window, and is not written.
- **Where it opens:** `float`, `fullscreen`, `maximize`, `center` and `pin` (booleans), `size` and
  `position` (two whole numbers), `workspace`, `silent` (without going there), `monitor`.
- **How it looks:** `opacity` and `inactive_opacity` (0 to 1), `rounding`, `border_size`,
  `border_color`, `no_blur`, `no_shadow`, `no_dim`, `no_animation`, `dim_around`.
- **How it behaves:** `no_focus`, `no_initial_focus`, `stay_focused`, `keep_aspect_ratio`,
  `persistent_size`, `no_screen_share`, `allow_tearing`, `idle_inhibit` (`none`, `always`, `focus` or
  `fullscreen`), and `ignore_requests` (which requests of the app Hyprland ignores).

A later rule wins over an earlier one, so the order matters.

A workspace rule has `workspace` (required, `format: workspace`), `monitor`, `default`, `persistent`,
`name`, `layout`, `gaps_in`, `gaps_out`, `border_size`, `no_border`, `no_rounding` and `no_shadow`. The
names are those of Hyprland, but for `name`, which is `default_name`. Hyprland joins the rules for the
same workspace.

---

## 9. `variables` and `startup_programs`

### 9.1 `variables`

| Field | Type | In the call |
|---|---|---|
| `name`, required | one of a closed list | The first argument. |
| `value`, required | `format: environment-value` | The second argument. |

- The variables reach every program that Hyprland starts. Some variables make programs load code or
  look for programs in another place, such as `LD_PRELOAD` and `PATH`, and with `PROMPT_COMMAND` every
  shell runs a command. So the names are **a closed list**, in the schema and in the module
  (`agreedVariables()`): cursors, Qt, GTK, SDL and Electron on Wayland, scale, and the drivers of the
  graphics card. The module leaves out any other name, so a schema alone can't add one. Both
  maintainers have to agree to a new name.
- `environment-value` has no `/` and no control character, so a value never names a file. The name of
  a driver can then only lead to a driver that is installed. The module checks this too.
- The third argument is never written. With it, Hyprland puts the name into a shell command.
- A program only gets the variables when it starts, and one that is taken out of the file stays set
  until Hyprland restarts. So the option has `"x-apply": "restart"`.

### 9.2 `startup_programs`

| Field | Type | In the call |
|---|---|---|
| `command`, required | `format: command` | The only argument of `hl.exec_cmd`. |
| `enabled` | boolean, default `true` | One that is off is not written. |

```lua
hl.on("hyprland.start", function()
    hl.exec_cmd("waybar")
    hl.exec_cmd("'/usr/bin/nextcloud' --background")
end)
```

- This is the only Lua function that the module writes. Its first and last line are fixed text, and
  each program is one line between them. When no program is on, none of it is in the file.
- Hyprland calls it once, when it starts, and not when it loads its files again. So a change counts from
  the next login on, and the option has `"x-apply": "restart"`.
- Hyprland starts the programs in the order of the list, and does not wait for any of them.
- They come on top of those in the user's own files, which Hyprland can't list. So a program that is in
  both starts twice, and the app can't tell.

---

## 10. What the UI needs for each page

| Page | From the bridge |
|---|---|
| Displays (#191) | `monitors` with `Target.monitors` for the modes and places, and the trial (§8.4) |
| Shortcuts (#194) | `shortcuts` with `itemsOutside`, `Target.globalShortcuts`, `Target.readyCommands()`, `Core.installedPrograms()`, and the question about a command (§8.5) |
| Gestures (#196) | `touchpad_gestures` |
| Rules (#202) | `window_rules`, `workspace_rules`, `variables` |
| Devices, on the Mouse, Touchpad and Keyboard pages | `devices` with `Target.inputDevices`, `Core.keyboardLayouts` |
| Programs to start (#199) | `startup_programs`, `Core.installedPrograms()`, and the question about a command (§8.5) |

A page made for one of these lists finds its option by its id. That is the exception to "no option is
named in QML" (bridge contract §1, principle 9). Until a page exists, the general controls for lists
show the option. `monitors` is the exception: those controls can't try a change, so the schema marks it
`readOnly` until the Displays page exists (bridge contract §8.4).

`run_command` and `startup_programs` are in no schema until the window can show a command and ask about
it. Before that, nobody could save one.

---

## 11. Where this is in Hyprland's source

- Monitors, rules, gestures, devices, animations and variables:
  `src/config/lua/bindings/LuaBindingsConfigRules.cpp`. How a mode and a position are read:
  `src/config/shared/monitor/Parser.cpp`. How rules for a monitor are joined: `hlMonitor()` and
  `src/config/shared/monitor/MonitorRuleManager.cpp`.
- Shortcuts: `hlBind()` and `hlUnbind()` in `LuaBindingsToplevel.cpp`. Actions:
  `LuaBindingsDispatchers.cpp`. How the text of the keys is compared: `removeKeybind()` in
  `src/managers/KeybindManager.cpp` (0.56) and `normalizeDisplayKey()` in
  `src/keybinds/Registry.cpp` (0.57).
- Gestures that cover each other: `addGesture()` in
  `src/managers/input/trackpad/TrackpadGestures.cpp`.
- Commands: `hlExecCmd()` in `LuaBindingsDispatchers.cpp` for a shortcut, and the one in
  `LuaBindingsToplevel.cpp` for the start. Both end in `CExecutor::spawnWithRules()`, in
  `src/config/supplementary/executor/Executor.cpp`, which cuts a `[…]` at the start of the text. The
  event `hyprland.start`: `LuaEventHandler.cpp`.
- The names of the animations: `src/config/shared/animation/AnimationTree.cpp`. The styles:
  `styleValidInConfigVar()` in `src/animation/AnimationManager.cpp`.
- What `hyprctl` lists: `src/debug/HyprCtl.cpp` (0.56) and `src/ipc/s1/Commands.cpp` (0.57).

---

## 12. Decided in the review

1. **Variables.** The closed list is enough for now. `GSK_RENDERER` could come later.
2. **The speed of all animations** replaces the animations that the user's own files set, also those
   of the Caelestia dotfiles, and the text of the option says so. Setting only Hyprland's `global`
   animation would keep them, but it changes almost nothing in most configurations.
3. **15 seconds** to keep a change of the monitors, about the same as in KDE and GNOME.

---

## 13. Changing this contract

A change is a PR of its own that both maintainers approve (`docs/team.md`). A new field, action, value
or variable that existing files can ignore keeps the version. A new function of Hyprland, or anything
that runs a command, also needs the label `security`.
