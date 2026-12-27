# UI design

| | |
|---|---|
| **Status** | Draft. Decided by Cmos (UI owner); review by Nullzeiger. |
| **Area** | UI, `qml/` |
| **Relies on** | [`docs/contracts/ui-bridge.md`](contracts/ui-bridge.md) (bridge version 1), [`docs/contracts/schema-format.md`](contracts/schema-format.md) |
| **Prototype** | [`qml/prototype/`](../qml/prototype/README.md), in its own pull request (#41): clickable, fake data, not built or shipped |

This document fixes how HyprConfig looks and how its screens are organised. It covers the
configurator (Phase 1) and the welcome flow (Phase 2). It does not change any contract: where
the design needs something the bridge or the schema format does not offer, §15 says so.

## 1. Principles

- **Simple, direct, functional.** The model is an installer such as Calamares (the CachyOS
  installer) and the settings apps of KDE and GNOME: plain controls, clear text, no decoration.
- **The system's look, not ours.** The configurator uses the user's Qt style and colors. Only the
  welcome flow, which runs before any theme exists, has fixed colors.
- **Text over icons.** Pages are listed by name. Nothing depends on an icon theme, which a fresh
  Hyprland install often lacks.
- **Explanations are always visible.** A beginner never has to hover to learn what an option does.
- **Anyone can use it**, with the mouse, the keyboard or a screen reader (§12).
- **Built from schemas.** Every rule below is written per option type, so adding an option never
  needs a QML change (`CLAUDE.md`).

## 2. Colors and style

| Where | Style |
|---|---|
| Configurator (system already set up) | The Qt Quick Controls style the user picked (`QT_QUICK_CONTROLS_STYLE`, or one their platform theme sets). When none is picked, **Fusion**. Colors come from the system's palette (light or dark, from the Qt platform theme, e.g. qt6ct or KDE). No colors of our own, except the message strips (§9). |
| Welcome flow and setup session (Phase 2) | Fusion with **Hyprland's default palette**, fixed. |

The app selects Fusion at startup only when `QQuickStyle::name()` is empty (§15).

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

Message strips (§9) use KDE's message colors: information `#3daee9`, warning `#f67400`, error
`#da4453`, success `#27ae60`, as a light tint with a border, so they work on light and dark
palettes.

## 3. Main window (configurator)

```
┌──────────────────────────────────────────────────────────┐
│  Hyprland  [Caelestia ●]                                 │  one tab per program
├────────────────┬─────────────────────────────────────────┤
│ [Search…     ] │ ⚠ message strips, if any                │
│                │ monitor picture, on pages with          │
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
  what is wrong (`problems`) and what to do (from `unsupportedReason` and the versions).
- While the core is still looking for a program or loading it (`Detecting`, `Loading`), its tab is
  there and says so. The tab goes away if the program turns out not to be installed.
- When no program has a tab, the window says that there is nothing to configure, and why.
- **Sidebar**, about 26 characters wide: a search field, then the pages of that program as plain
  text. A page with unsaved changes shows `●`. A page whose options are all hidden is not listed.
- **Content**: at most about 124 characters wide, left-aligned, scrolling. Page title,
  description, then the sections.
- **Bottom bar**, fixed, belongs to the tab (§7).
- **Sizes follow the font**: widths and heights are written in characters and lines, never in
  fixed pixels, so the window scales with the user's font size.

## 4. Options

### 4.1 One row per option

```
  Height                            ↺  Default  ──●────  [ 40 ▴▾] px
  Height of a panel at the top or bottom of the screen.
  Before: 32 px
  Has its own value on eDP-1.
```

- Left: the title, then the description, then short notes. Right: the control, right-aligned.
- Notes, each on its own line:
  - why the option is greyed out (`x-when`): the schema's hint text when it has one (§15),
    otherwise "Depends on “Show the panel”." from `disabledBy`;
  - why it is locked: a command, read only, global only;
  - its monitor state (§8), and "Chosen by Caelestia" for automatic values (§4.4).
- Controls taller than one line (radio buttons) line up with the title; others are centered.

### 4.2 Plain text everywhere

Every text that comes from the bridge (titles, descriptions, labels, values, monitor and file
names, messages) is shown as plain text (`Text.PlainText`, bridge principle 10). In Qt Quick
Controls, `Label`, `Button`, `TabButton`, `ItemDelegate` (combo box items), `ToolTip` and dialog
titles read markup by default, so every control that shows bridge text gets a plain-text content
item (`PlainLabel`). Dialog titles are fixed UI text, never bridge text.

### 4.3 Controls per type

| Schema type | Control |
|---|---|
| boolean | A switch, with "On" or "Off" next to it. |
| integer, number | With both bounds and at most 500 steps: a slider and a spin box. Otherwise only the spin box. Inside a group, only the spin box. The unit (`px`, `ms`, `%`, …) follows in a fixed-width column, so spin boxes line up. |
| enum | Up to 3 values: radio buttons, one under the other. 4 or more: a combo box. |
| color | A swatch that opens Qt's color dialog, and a field with the code (`#33CCFF`, or `#33CCFFEE` with alpha) to type or paste. |
| string | A text field. Sensitive values are masked, with a "Show" button. |
| path | A text field and a "Choose…" button that opens the system's folder picker (§15). |
| font family | An editable combo box with the installed families. |
| command (`x-executes`) | Shown read-only in a monospace field, with the note "Commands can only be changed in <program>'s own file. HyprConfig never edits them." |
| group, list, map | §4.5. |
| several types (`x-anyType`) | A combo box with the types ("Number", "On or off", "Text", "List"), and the control for the one the value has. Whole and other numbers are one entry. |

Where a number is typed, `0,5` and `0.5` are the same in a language that writes the first one.

The mapping from schema node to control lives in one place, so the controls follow the schema
(`kind`, `format`, `enumValues`, `items`, `executes`) and nothing else.

**Refused input.** When the core refuses an edit, the control keeps what the user typed and shows
the issue's message under it, in red (bridge principle 5). Escape goes back to the current value.

### 4.4 Values the program chooses

An option with `x-defaultFromTarget` that is not set is chosen by the program itself. Its row
shows an **"Automatic"** check box before the control:

```
  Monitor                          [✓] Automatic  [            ▾]
  Monitor that shows the popups.
  Chosen by Caelestia. Example: DP-1.
```

- Checked: the program chooses. The control is greyed out and empty; the note gives the schema's
  `default` as an example, never as the value (contract §6.3). Checking it calls `reset()`.
- Unchecked: the user chooses. The control starts from the example value.
- It works the same for every type, including switches and numbers, which can't be "empty".

### 4.5 Groups and lists

- **Groups** (e.g. margins) open right under the option: their fields in two columns, or in one when
  two don't fit, each with its explanation. A field that is not in the file shows its default.
- **Fields that only count for some values** of another field, such as a direction for a shortcut that
  moves a window, are hidden the rest of the time. They keep their values and come back with them.
- **A field without a value** that has no default either says "Not set", because only the program knows
  what happens then. A number or a text is empty, and `×` next to it clears it again. A choice has an
  entry for it, and on or off is a choice there. No control may look as if such a field had a value.
- **The four sides of something** (a group of the numbers `top`, `right`, `bottom` and `left`) are one
  number while they are equal, with "The same on every side" next to it. Without the check mark, or
  when they differ, each side has its own.
- **Lists of short values** open right under the option: one row per item with the control of its
  type, `↑` `↓` when the list is ordered, `×` to remove, and "+ Add".
- **A few numbers that belong together** (a list of 2 to 4 numbers that always has all of them, such
  as an offset) stay in the line of the option, next to each other, without buttons.

  ![Two gradients, each with a list of colors and an angle](images/groups.png)

- **Lists whose items have several fields** (e.g. panel entries) show "Edit 5 items ›", which
  opens a sub-page in the content area with "‹ Back". Each item is a box titled by its
  `itemKey`, numbered when repeated ("Spacer (2)"), or "Item 2".

  ![The page of a list, with a box for each item](images/list-page.png)

- **Maps** open right under the option: one row per entry, with its name in a field, its value, and
  `×`. A value with fields goes under the name.

  ![A map with a type and a value for each entry](images/map.png)

- **New items and entries** start from `newValue()`. "+ Add" adds one at once when the schema has a
  value for everything it needs. If not, it asks for the rest first, under the list.
- A list that **contains commands** can't gain, lose or reorder items. Its sub-page says why in an
  information strip; the other fields stay editable, once the list is in the program's own file.
- Editing a value never rebuilds the rows, so keyboard focus stays where it was. It also follows an
  item that moves, and goes to the next one after a removal.
- A part of the user's file that has the wrong type is shown as it is, and the parts around it stay
  editable.
- As text ("Before: …"), a value names its parts: "Colors: #33CCFFEE, #00FF99EE; Angle: 45 °". The
  fields that don't count for it are left out.

### 4.6 Advanced options

Each section ends with "▸ Show 2 advanced options", which opens only that section's advanced
options. Search finds advanced options too, marked "(advanced)", and opens their section.

## 5. Search

The field at the top of the sidebar searches **the program of the open tab** (`findOptions`).
Results replace the content: title, then "Page › Section". Clicking one opens its page, scrolls to
the option and highlights it briefly. With no results, the page suggests trying the other tab.

## 6. Two kinds of "back"

- **`↺`** undoes the user's own unsaved edit of that option (`revert`).
- **"Default"** goes back to the program's default value (`reset`). It appears only when the value
  differs from the default.

Both are small flat buttons with the same weight, so Save stays the only strong button on the
screen. Their accessible names say which is which ("Undo the change to Height", "Reset Height to
the default value"); the mouse also gets a tooltip.

## 7. Unsaved changes, saving and undo

![Two tabs with unsaved changes, and the bar at the bottom](images/unsaved-changes.png)

- A changed option shows `●` left of its title, the title in bold, a "Before: …" line and `↺`.
- The **bottom bar** saves only the program of its tab. It keeps its height, so the page never
  moves:
  - With changes: "Caelestia: 3 unsaved changes", and on a second line "Hyprland also has 1
    unsaved change." when the other tab has some. Buttons: Review, Discard (asks first), Save.
    An option counts once for each monitor scope with a change, as Review lists them.
  - Without changes: "Everything is saved.", or what happened last, such as "Saved at 14:32.", and
    "Undo last save". An undo can be undone too, so after one the button says "Redo last save".
  - While it saves: "Saving…", with the buttons off.
  - Save is off while the version is untested and not confirmed, or while there is a value to
    choose (§7.1). The second line says why.
  - When the files can't be read (§3), it has only what still helps: "Discard" for unsaved changes,
    or "Restore it" for the newest backup. Without either, there is no bar.
- **Ctrl+S** saves too. A text that is being typed counts, there and when quitting.
- **Review** replaces the content: each changed option with its page and section, then one line per
  monitor scope, "before → after", with `↺` (`revertIn`). Options that need a reload or a restart
  say so. Of a group, a list or a map, it shows only the parts that changed: "Clock, Shown: On →
  Off". After a save, the options come back.

  ![The review page with four changes](images/review-page.png)

- **Quitting** with unsaved changes asks first, naming the programs. During a save, the window
  closes when it ends, or asks when it failed.

### 7.1 Files that another program changes

What the core does is in bridge §10. On the screen:

- **No unsaved changes:** the options show the new values, and the bar says "Another program changed
  shell.json at 14:32."
- **Unsaved changes:** a strip says that they stay, and that saving puts them on top.
- **Both changed the same option:** saving writes nothing and opens Review, which starts with these
  options: "Your value: 5 px" with "Keep mine", and "In the file: 4 px" with "Use this one". Save is
  off until the user has chosen for all of them.

  ![The review page with a conflict](images/conflict.png)

- **A file that HyprConfig writes** (`hyprconfig.lua`), changed by hand: saving asks "Replace the
  changed file?" and says that the backup keeps the version that is there.

## 8. Per-monitor values

Like the Displays pages of KDE and GNOME, the monitors are **drawn where they are**, at the top of
the content, on every page that has at least one per-monitor option. Pages without one don't show
the picture and always show the global values.

- "All monitors" edits the global value. Clicking a monitor edits that monitor's values; the
  choice applies to the whole tab (`setScopeMonitor`).
- Moving to a page without the picture switches to the global values and remembers the monitor;
  coming back to a page with the picture picks that monitor again.
- Each monitor is a button: it can be reached with Tab and picked with Space. Its accessible name
  says its name, its mode and whether it has values of its own.
- A monitor with values of its own shows `●`. Monitors that are not connected but have values are
  listed apart, greyed out, and can still be picked.
- With a monitor picked, each row says "Own value for DP-1." (with "Back to global"), "Uses the
  global value." or "Only has a global value." (locked). With "All monitors", a row says "Has its
  own value on DP-1." when some monitor overrides it.
- Positions and sizes come from the core (§15).

## 9. Messages

Messages that need attention are **strips at the top of the content**, like KDE's inline
messages: an icon, the text, an optional line to copy, an optional button. They stay until the
problem is solved and stack when there are several. The ones about a save or an undo that did not work
can also be closed (`×`). When they need more than 40% of the window, they scroll.

The bridge's issues carry no severity, so the UI derives it from the issue code:

| Severity | Codes |
|---|---|
| Error | `ReloadFailed`, `WriteFailed`, `BackupFailed`, `ReadFailed`, `ParseFailed`, `FileTooLarge`, `SchemaInvalid` |
| Warning | every other code, including codes the UI does not know (the safer choice, bridge §13) |
| Information | strips the UI makes itself, e.g. "Saved. Takes effect after Caelestia restarts: Position." |

- Untested version (from `versionState`): "Caelestia 2.7.0 has not been tested with HyprConfig
  yet (tested: from 2.6.0, before 2.7.0)." with "Use anyway" (`confirmUntestedVersion`). The upper
  limit of a schema is not part of its range (contract §11.1).
- `OwnFileNotLoaded`: the message, and under it the line `require("hyprconfig")` in a field that
  can be selected, with a "Copy" button. The line is fixed text in the UI for this code (bridge §5.1).

The result of a successful save is plain text in the bottom bar. Dialogs are used only to confirm
something that loses work (Discard, quit without saving, replace a changed file). The keyboard starts
on "Cancel".

## 10. Hyprland's Displays page (after Phase 1)

Drawn now, built after Phase 1, so #18 to #20 do not depend on it. It shows the monitors like §8,
larger, and for the picked one: use this monitor, resolution, refresh rate, scale, rotation and
position. It needs a Hyprland schema for monitors and the core reading each monitor's modes. The
welcome flow's "Monitors" step uses the same pieces.

## 11. Welcome flow (Phase 2)

```
 HyprConfig setup
 ✓ Language ── ✓ Keyboard ── ③ Monitors ── 4 Shell ── 5 Login screen ── … ── 8 Summary
 ▬▬▬▬▬▬▬▬▬▬▬▬▬▬▬▬▬▬▬▬▬▬▬▬▬ (gradient bar)
 ───────────────────────────────────────────────────────────────────────────────
                 Monitors
                 Resolution, refresh rate and scale of each monitor.
                 [content, at most about 115 characters, centered]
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

## 12. Accessibility

- Every control can be reached with Tab and used from the keyboard, the monitor picture included.
  The page scrolls to the control that gets the focus.
- The tab bar and the list of pages are one stop each: Tab goes to the open tab or page, and the
  arrow keys open another.
- Every control carries its option's title as its accessible name; a field inside a group or list
  item adds the field's title ("Margins, Top").
- Buttons drawn with a glyph (`↺ ↑ ↓ ✕`) have an accessible name ("Undo the change to Height",
  "Move Spacer (2) up", "Remove nm-applet"). A tooltip is not an accessible name.
- Marks that are only drawn (`●`) are hidden from screen readers; the name of the tab, page or
  button says the same in words ("Panel, unsaved changes").
- Sizes follow the font (§3).

## 13. Text and translation

- Every UI text goes through `qsTr()`. Counts use `%n` plurals:
  `qsTr("%n unsaved change(s)", "", n)`. The English translation file gives the singular and
  plural forms, so English reads "1 unsaved change" and "3 unsaved changes". It is
  `qml/translations/hyprconfig_en.ts` and holds only the counted texts. After adding one, run
  `cmake --build build --target update_translations` and write its two forms there.
- Texts are never cut, joined or edited after translation (no `.replace()` on a label). A note
  such as "recommended" is a separate text.
- Texts from the bridge arrive translated by the core and are shown as they are (§4.2).

## 14. Prototype

[`qml/prototype/`](../qml/prototype/README.md) (#41) holds a clickable prototype of everything
above, on fake data. It reads and writes nothing and never talks to Hyprland. CMake does not build
it. Its README lists every place where it goes beyond bridge v1, so #18 does not assume them.

## 15. Needs from other areas

| Need | Status |
|---|---|
| **Folder picker for paths.** QML opens the system folder picker; it only returns a path, which goes through `set()` and the core's validation. | Agreed with Nullzeiger. `CLAUDE.md` needs one sentence allowing it ("QML may open the system file or folder picker; it only returns a path, which the core validates"), in its own PR for both. Until then "Choose…" is not wired. |
| **Monitor position and size** for the monitor picture, connected or last seen. | The core adds them to `Monitor`, read from Hyprland's monitor list. Additive contract change, own PR for both. |
| **`revertIn(monitor)`** on `Option`, to undo one scope's edit from the review page. | Done (#160). |
| **A hint text for `x-when`**, written in the schema and translated, e.g. "Only used for a panel at the top or bottom.", and a bridge property that carries it. | Requested: a schema format change and a bridge change, own PR for both. Until then the UI writes "Depends on …" from `disabledBy`. |
| **Fusion as the fallback style.** | `QQuickStyle::setStyle("Fusion")` in `src/main.cpp` when `QQuickStyle::name()` is empty. Nullzeiger does it (outside `qml/`). |
| **Displays page.** | After Phase 1: a Hyprland monitor schema and each monitor's modes from the core. |
| **Keybind presets and emergency keys** in the welcome flow. | Examples in the prototype. The presets are still to be chosen; the emergency keys come from the setup session. |
| **States not designed yet:** migrations, and files that can't be written. | Later, with #26. |
