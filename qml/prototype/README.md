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

## Files

| File | What it is |
|---|---|
| `FakeTarget.qml`, `FakeOption.qml` | Stand-ins for the bridge's `Target` and `Option`, with the same property names where they exist. |
| `*Control.qml`, `GroupListButton.qml` | One control per option type. |
| `OptionRow.qml`, `SectionView.qml`, `PageView.qml` | Rows, sections and pages. |
| `TargetView.qml`, `Sidebar.qml`, `BottomBar.qml`, `MonitorMap.qml`, `MessageStrip.qml` | The parts of a program's tab. |
| `ReviewPage.qml`, `ListSubPage.qml`, `SearchResults.qml`, `StatusPage.qml`, `DisplaysPage.qml` | Pages that take the place of the content. |
| `Welcome.qml`, `WelcomeProgress.qml`, `WelcomeChoice.qml` | The welcome flow. |
