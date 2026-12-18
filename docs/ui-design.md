# UI design

| | |
|---|---|
| **Status** | Draft. Decided by Cmos (UI owner); review by Nullzeiger. |
| **Area** | UI, `qml/` |
| **Relies on** | [`docs/contracts/ui-bridge.md`](contracts/ui-bridge.md) (bridge version 1), [`docs/contracts/schema-format.md`](contracts/schema-format.md) |
| **Prototype** | [`qml/prototype/`](../qml/prototype/README.md), in its own pull request: clickable, fake data, not built or shipped |

This document fixes how HyprConfig looks and how its screens are organised. It covers the
configurator (Phase 1) and the welcome flow (Phase 2). It does not change any contract: where
the design needs something the bridge does not offer, it says so in "Needs from other areas".

## 1. Principles

- **Simple, direct, functional.** The model is an installer such as Calamares (the CachyOS
  installer) and the settings apps of KDE and GNOME: plain controls, clear text, no decoration.
- **The system's look, not ours.** The configurator uses the user's Qt theme. Only the welcome
  flow, which runs before any theme exists, has fixed colors.
- **Text over icons.** Pages are listed by name. Nothing depends on an icon theme, which a fresh
  Hyprland install often lacks.
- **Explanations are always visible.** A beginner never has to hover to learn what an option does.
- **Built from schemas.** Every rule below is written per option type, so adding an option never
  needs a QML change (`CLAUDE.md`).

## 2. Colors and style

| Where | Style |
|---|---|
| Configurator (system already set up) | Qt Quick Controls **Fusion**, with the palette the system gives (light or dark, from the Qt platform theme). No colors of our own, except the message strips (§8). |
| Welcome flow and setup session (Phase 2) | Fusion with **Hyprland's default palette**, fixed. |

Hyprland's default palette comes from its example config, `example/hyprland.lua` in the
Hyprland repository (read on 2026-12-18):

```lua
active_border   = { colors = {"rgba(33ccffee)", "rgba(00ff99ee)"}, angle = 45 },
inactive_border = "rgba(595959aa)",
color        = 0xee1a1a1a,   -- shadow
```

The welcome flow maps it to Qt palette roles: window `#1a1a1a` (the shadow color), highlight
`#33ccff`, finished steps `#00ff99`, lines and borders `#595959`. Text is `#e6e6e6`; fields are
`#262626`, a step lighter than the background, so radio buttons and check boxes stay visible.
The progress bar uses the border gradient, `#33ccff` to `#00ff99`.

Message strips (§8) use KDE's message colors: information `#3daee9`, warning `#f67400`, error
`#da4453`, success `#27ae60`, as a light tint with a border, so they work on light and dark
palettes.

## 3. Main window (configurator)

```
┌──────────────────────────────────────────────────────────┐
│  Hyprland  [Caelestia ●]                                 │  one tab per program
├────────────────┬─────────────────────────────────────────┤
│ [Search…     ] │ ⚠ message strips, if any                │
│                │ monitor picker, if the program has      │
│ ▸ Panel      ● │ per-monitor options                     │
│   Appearance   ├─────────────────────────────────────────┤
│   Behavior     │ Page title                              │
│   System       │ Page description                        │
│                │ Section … options …                     │
├────────────────┴─────────────────────────────────────────┤
│ Caelestia: 3 unsaved changes      [Review][Discard][Save]│  bottom bar, per tab
└──────────────────────────────────────────────────────────┘
```

- **One tab per program** (`Target`), Hyprland first. A tab with unsaved changes shows `●`.
- A program that is **not installed** gets no tab. A program that is installed but can't be
  configured (`Unsupported` because of its version, or `Failed`) keeps its tab, which shows only
  what is wrong and what to do, from `problems`.
- **Sidebar**, about 210 px: a search field, then the pages of that program as plain text. A page
  with unsaved changes shows `●`.
- **Content**: at most 860 px wide, left-aligned, scrolling. Page title, description, then the
  sections.
- **Bottom bar**, fixed, belongs to the tab (§6).

## 4. Options

### 4.1 One row per option

```
  Height                            [↺] [Default]  ──●────  [ 40 ▴▾] px
  Height of a panel at the top or bottom of the screen.
  Before: 32 px
  Has its own value on eDP-1.
```

- Left: the title, then the description, then short notes. Right: the control, right-aligned.
- Notes, each on its own line: why the option is greyed out (`x-when`, with its hint), why it is
  locked (command, read only, global only), and its monitor state (§7).
- Controls taller than one line (radio buttons) line up with the title; others are centered.
- Every text from the bridge is shown as plain text (`Text.PlainText`, bridge principle 10).

### 4.2 Controls per type

| Schema type | Control |
|---|---|
| boolean | A switch, with "On" or "Off" next to it. |
| integer, number | With both bounds and at most 500 steps: a slider and a spin box. Otherwise only the spin box. The unit (`px`, `ms`, `%`, …) follows in a fixed-width column, so spin boxes line up. |
| enum | Up to 3 values: radio buttons, one under the other. 4 or more: a combo box. |
| color | A swatch that opens Qt's color dialog, and a field with the code (`#33CCFF`, or `#33CCFFEE` with alpha) to type or paste. |
| string | A text field. Sensitive values are masked, with a "Show" button. |
| path | A text field and a "Choose…" button (pending, see §12). |
| font family | An editable combo box with the installed families. |
| command (`x-executes`) | Shown read-only in a monospace field, with the note "Commands can only be changed in <program>'s own file. HyprConfig never edits them." |

### 4.3 Groups and lists

- **Groups** (e.g. margins) open right under the option: their fields in two columns.
- **Lists of short texts** open right under the option: one row per item, `↑` `↓` when the list
  is ordered, `✕` to remove, and "+ Add".
- **Lists whose items have several fields** (e.g. panel entries) show "Edit 5 items ›", which
  opens a sub-page in the content area with "‹ Back". Each item is a box titled by its
  `itemKey`, numbered when repeated ("spacer (2)").
- A list that **contains commands** can't gain, lose or reorder items. Its sub-page says why in an
  information strip; the other fields stay editable.

### 4.4 Advanced options

Each section ends with "▸ Show 2 advanced options", which opens only that section's advanced
options. Search finds advanced options too, marked "(advanced)", and opens their section.

## 5. Search

The field at the top of the sidebar searches **the program of the open tab** (`findOptions`).
Results replace the content: title, then "Page › Section". Clicking one opens its page, scrolls to
the option and highlights it briefly. With no results, the page suggests trying the other tab.

## 6. Unsaved changes, saving and undo

- A changed option shows `●` left of its title, the title in bold, a "Before: …" line and a `↺`
  button that undoes only that option (`revert`). "Default" appears when the value differs from
  the default (`reset`).
- The **bottom bar** saves only the program of its tab:
  - With changes: "Caelestia: 3 unsaved changes", and on a second line "Hyprland also has 1
    unsaved change." when the other tab has some. Buttons: Review, Discard (asks first), Save.
  - Without changes: "Everything is saved." or "Saved at 14:32.", and "Undo last save".
  - While the version is untested and not confirmed, Save is disabled and the second line says
    why.
- **Review** replaces the content: each changed option as "Page › Option", then one line per
  monitor scope, "before → after", with `↺`. Options that need a reload or a restart say so.
- Quitting with unsaved changes asks first, naming the programs.

## 7. Per-monitor values

Like the Displays pages of KDE and GNOME, the monitors are **drawn where they are**, at the top of
the content, on every page that has at least one per-monitor option. Pages without one don't show
the picture and always show the global values.

- "All monitors" edits the global value. Clicking a monitor edits that monitor's values; the
  choice applies to the whole tab (`setScopeMonitor`).
- Moving to a page without the picture switches to the global values and remembers the monitor;
  coming back to a page with the picture picks that monitor again.
- A monitor with values of its own shows `●`. Monitors that are not connected but have values are
  listed apart, greyed out, and can still be picked.
- With a monitor picked, each row says "Own value for DP-1." (with "Back to global"), "Uses the
  global value." or "Only has a global value." (locked). With "All monitors", a row says "Has its
  own value on DP-1." when some monitor overrides it.

## 8. Messages

Messages that need attention are **strips at the top of the content**, like KDE's inline
messages: an icon, the text, an optional line to copy, an optional button. They stay until the
problem is solved and stack when there are several. Examples:

- Untested version: "Caelestia 2.7.0 has not been tested with HyprConfig yet (tested: 2.6.x)."
  with "Use anyway" (`confirmUntestedVersion`).
- `OwnFileNotLoaded`: the text, and `require("hyprconfig")` in a field that can be selected and
  copied.
- After a save with restart options: "Saved. Takes effect after Caelestia restarts: Position."

The result of a successful save is plain text in the bottom bar. Dialogs are used only to confirm
something that loses work (Discard, quit without saving).

## 9. Hyprland's Displays page

Drawn now, built later. It shows the monitors like §7, larger, and for the picked one:
use this monitor, resolution, refresh rate, scale, rotation and position. It needs a Hyprland
schema for monitors and the core reading each monitor's modes (§12). The welcome flow's
"Monitors" step uses the same pieces.

## 10. Welcome flow (Phase 2)

```
 HyprConfig setup
 ✓ Language ── ✓ Keyboard ── ③ Monitors ── 4 Shell ── 5 Login screen ── … ── 8 Summary
 ▬▬▬▬▬▬▬▬▬▬▬▬▬▬▬▬▬▬▬▬▬▬▬▬▬ (gradient bar)
 ───────────────────────────────────────────────────────────────────────────────
                 Monitors
                 Resolution, refresh rate and scale of each monitor.
                 [content, at most 880 px, centered]
 ───────────────────────────────────────────────────────────────────────────────
 [Help]  Step 3 of 8                                             [Back]  [Next]
```

- Full screen in the setup session. Hyprland's default palette (§2).
- **Steps across the top**: done (green, `✓`), current (cyan, bold), still to come (grey). Done
  steps can be clicked to go back.
- Steps: Language, Keyboard, Monitors, Shell, Login screen, Theme, Keybinds, Summary.
- Each step: a title, one line of explanation, then plain controls. Choices with an explanation
  use radio buttons with the explanation under each one.
- Rows are the configurator's rows without change markers (nothing is saved yet).
- **Summary** lists what is already on the computer and stays as it is, what will be installed,
  and the settings for the session. The last button reads "Install"; nothing happens before it.
- "Help" opens help and the emergency keys of the setup session.

## 11. Prototype

[`qml/prototype/`](../qml/prototype/README.md), added in its own pull request, holds a clickable
prototype of everything above, on fake data. It reads and writes nothing and never talks to Hyprland. CMake does not build it.
The controls follow the bridge's property names (`effectiveValue`, `isModified`, `set()`,
`reset()`, `revert()`, …), so they can move into the real UI in #18 with small changes.

## 12. Needs from other areas, and open points

1. **Folder picker for paths.** `CLAUDE.md` forbids file access from QML. A system folder dialog
   only returns a path, but whether it is allowed has to be agreed (`CLAUDE.md` is shared). Until
   then "Choose…" is not wired.
2. **Monitor positions for the picture.** `Monitor` in the bridge has a name but no position or
   size. Either the core adds them (an additive change to the bridge contract), or QML reads them
   from Qt's own screen list (`Qt.application.screens`), which needs no contract change but only
   knows connected monitors. To decide with Nullzeiger.
3. **Displays page.** Needs a Hyprland schema for monitors and the modes of each monitor from the
   core (Nullzeiger's area).
4. **Fusion style.** The app has to select the Fusion style at startup (`QQuickStyle::setStyle`
   in `src/main.cpp`, or a `qtquickcontrols2.conf` resource).
5. **Plain text in combo boxes and radio buttons.** The prototype shows radio button labels as
   plain text; combo boxes still use Qt's default delegates. #18 must render every item as plain
   text.
6. **Keybind presets and emergency keys** in the welcome flow are examples in the prototype. The
   presets are still to be chosen; the emergency keys come from the setup session.
