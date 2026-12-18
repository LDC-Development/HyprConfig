# UI prototype

A clickable prototype of the design in [`docs/ui-design.md`](../../docs/ui-design.md), on fake
data. It is not part of the app: CMake does not build it and it is never installed.

It reads and writes no files, runs no programs and never talks to Hyprland. The fake data lives
in `FakeData.js` and `Welcome.qml`; the Caelestia side reuses the texts of the example schema in
`tests/data/schemas/example_shell`.

## Run it

From the repository root:

```sh
QT_QUICK_CONTROLS_STYLE=Fusion qml6 qml/prototype/Prototype.qml
QT_QUICK_CONTROLS_STYLE=Fusion qml6 qml/prototype/Welcome.qml
```

`Prototype.qml` is the configurator. It also opens a small "demo switches" window, which is not
part of the design: it previews a dark system palette, hides Caelestia as if it were not
installed, and shows the "version too old" and "file can't be read" states. Add `-- --dark` to
start with the dark palette.

`Welcome.qml` is the Phase 2 welcome flow, in a window instead of full screen.

## Where the prototype differs from bridge v1

The controls are meant to move into the real UI (#18) with small changes. These are the places
where the prototype is not the bridge, so nobody assumes they exist:

| In the prototype | In bridge v1 | Status |
|---|---|---|
| `FakeOption.revertIn(scope)`, used by the review page to undo a change of another monitor. | Only `revert()`, in the current scope. | Requested as an additive change. |
| `whenHint`: a sentence per option that explains its `x-when` ("Only used for a panel at the top or bottom."). Without one, the UI writes "Depends on …" from `disabledBy`. | Only `disabledBy: list<Option>`; the schema format has no hint text. | Requested: a hint text in the schema format and in the bridge. |
| Monitors have a position and a size, for the monitor picture. | `Monitor` has a name, `connected`, `supported` and `hasOverrides`. | The core will add them (contract change). |
| Message severity and the `require("hyprconfig")` line. | `issue` is `{code, message, path, optionId}`. | No change needed: the UI derives the severity from the code (`Util.severityFor`), and shows the fixed line for `OwnFileNotLoaded`. |
| `schema` is a plain object shaped like `ValueSchema`; `enumIndexOf`, `newValue` and `valueAt` are functions in `Util.js`. | Methods on `ValueSchema` and `Core`. | Port: call the methods. |
| `key` names an option. | `id` (QML reserves `id` in its own objects). | Port: use `id`. |
| Lists are changed by replacing the whole value with `set()`. | `insertAt`, `removeAt`, `move`, `addEntry`, `renameKey`. | Port: call those, so the core can follow each item. |
| Monitor names, versions and problems are fake; `FakeTarget.demoState()` and `FakeOption.commit()` exist only here. | Come from the core. | — |

Not drawn yet: the Detecting and Loading states, `busy`, conflicts, files changed on disk
(`ChangedOnDisk`, `OwnFileChanged`) and migrations. They come with #19 and #26.

## Files

| File | What it is |
|---|---|
| `FakeTarget.qml`, `FakeOption.qml` | Stand-ins for the bridge's `Target` and `Option`, with the same property names where they exist. |
| `FieldControl.qml` | The one place that picks a control for a schema node (`Util.controlKind`). |
| `*Control.qml`, `GroupListButton.qml` | One control per kind of value. Each takes the option and a path inside its value. |
| `PlainLabel.qml`, `PlainButton.qml`, `PlainToolTip.qml`, `FieldError.qml` | Text that is always shown as plain text. |
| `OptionRow.qml`, `SectionView.qml`, `PageView.qml` | Rows, sections and pages. |
| `TargetView.qml`, `Sidebar.qml`, `BottomBar.qml`, `MonitorMap.qml`, `MessageStrip.qml` | The parts of a program's tab. |
| `ReviewPage.qml`, `ListSubPage.qml`, `SearchResults.qml`, `StatusPage.qml`, `DisplaysPage.qml` | Pages that take the place of the content. |
| `Welcome.qml`, `WelcomeProgress.qml`, `WelcomeChoice.qml` | The welcome flow. |
