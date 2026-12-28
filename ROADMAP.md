# Roadmap

HyprConfig grows in four phases. Each phase is releasable on its own and builds on the one
before it; nothing from an earlier phase is thrown away.

Target platform for all phases: **Arch Linux and derivatives** (EndeavourOS, CachyOS, …).
Other distributions come later as modules.

---

## Phase 1 — Hyprland

For people who already run Hyprland (0.56.2+, Lua config), whatever their own config looks like.

Everything Hyprland needs for daily use, in two categories, each with its own pages:

- **Essentials:** what people change often: keyboard, mouse and touchpad, monitors, shortcuts,
  touchpad gestures, appearance, animations, and programs that start with Hyprland.
- **Advanced:** everything else, below Essentials.

Also in this phase:

- Detect the installed Hyprland version and load the matching schema (0.56 and 0.57 today).
- Schema-driven UI: controls are generated from `schemas/`, no option is hard-coded.
- Search in both categories.
- Monitors: resolution, refresh rate, scale, rotation and position. A change is tried first, and
  only written when the user keeps it.
- Shortcuts and touchpad gestures. Built-in actions come first. Commands follow the rules in
  `CLAUDE.md`. The app also shows the shortcuts that are set elsewhere, and can replace them.
- Window rules, workspace rules, environment variables, and settings for a single device, such as
  the touchpad.
- A view of the generated file (`hyprconfig.lua`), and a separate file for the user's own code.
- Timestamped backups before every save, changes that apply on save, undo. A live preview, which
  shows a change before it is saved, may come later.
- First release on the AUR.

**Done when:** a Hyprland user does all of their daily use in HyprConfig, without opening
`hyprland.lua`, and can undo every change.

## Phase 2 — Shells

Configure the shells that users run. Caelestia comes first: it has a schema (2.6) and its
module is next. Other shells are decided one at a time.

- Caelestia module: read/write `shell.json` and per-monitor files, keeping unknown keys.
- The same rules as Phase 1: backups, changes that apply on save, undo.

**Done when:** a Caelestia user can change its options in HyprConfig, save them, see them apply,
and undo them.

## Phase 3 — Welcome screen and setup session

For people who already have Hyprland or another desktop (KDE, GNOME, …) installed.

- **System analysis** (read-only, see `docs/system-analysis.md`) before anything is installed.
- Install Hyprland alongside other desktops with zero conflicts (see "Coexistence" below).
- **Setup session:** the first Hyprland login uses a minimal setup config that:
  - opens HyprConfig fullscreen on the welcome screen,
  - restarts it automatically if it crashes,
  - always keeps emergency keybinds (open terminal, exit Hyprland, show help).
- Welcome flow: language, keyboard, monitors (built from the same pieces as the Phase 1
  Displays page), shell, login screen, theme, keybind preset.
- When finished: write the final config, reload Hyprland, land on the ready desktop.
  The app then becomes the normal configurator.

**Done when:** a KDE or GNOME user can install Hyprland + Caelestia through the app and
keep using their old desktop with nothing changed.

## Phase 4 — From a bare Arch install

For people who just finished `archinstall` (or a manual install) and only have a TTY.

- `hyprconfig init`: non-interactive bootstrap. Runs the system analysis, installs only
  what is missing, sets up the GPU driver when needed (NVIDIA must work *before* the first
  Hyprland launch), then tells the user to start Hyprland or reboot.
- No terminal wizard: everything after `init` happens in the graphical setup session.
  A text mode may come later as an extra module if the community asks for it.
- **Privileged helper** for installing packages from the GUI (see Security in `CLAUDE.md`).
- AUR support: build as the normal user, install the result through the helper.
- **LDC package repository** so a fresh system can install with plain `pacman`, plus a
  short, readable bootstrap script that only adds the repo and runs `hyprconfig init`.

**Done when:** someone fresh out of `archinstall` runs one or two commands and ends up in
the graphical welcome screen.

---

## Coexistence rules (Phase 3 onwards)

Everything Hyprland-related lives **inside the Hyprland session**:

- Keep the existing login manager; Hyprland only appears as one more session.
- Theme variables and Qt/GTK settings go in the Hyprland config, never in global files
  (`/etc/environment`, global toolkit configs).
- Polkit agent, notifications, bar and other session services start only inside Hyprland.
- Each desktop keeps its own portals.
- Never touch the configuration of other desktops.

## Not planned yet

- **Audio** (microphone, headphones), **Bluetooth**, **Wi-Fi** and **power**. They are system
  settings, not Hyprland settings. No phase yet; tracked in an issue.
