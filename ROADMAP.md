# Roadmap

HyprConfig grows in three phases. Each phase is releasable on its own and builds on the one
before it; nothing from an earlier phase is thrown away.

Target platform for all phases: **Arch Linux and derivatives** (EndeavourOS, CachyOS, …).
Other distributions come later as modules.

---

## Phase 1 — Configurator

For people who already run Hyprland (0.56.2+, Lua config).

- Detect installed versions (Hyprland, Caelestia) and load the matching schemas.
- Schema-driven UI: controls are generated from `schemas/`, no option is hard-coded.
- Caelestia module: read/write `shell.json` and per-monitor files, keeping unknown keys.
- Hyprland module: write only the app-owned `~/.config/hypr/hyprconfig.lua`.
- Timestamped backups before every save, changes that apply on save, undo. A live preview, which
  shows a change before it is saved, may come later.
- First release on the AUR.

**Done when:** a Caelestia user can install the app, change options visually, save them, see
them apply, and undo them.

## Phase 2 — Welcome screen and setup session

For people who already have Hyprland or another desktop (KDE, GNOME, …) installed.

- **System analysis** (read-only, see `docs/system-analysis.md`) before anything is installed.
- Install Hyprland alongside other desktops with zero conflicts (see "Coexistence" below).
- **Setup session:** the first Hyprland login uses a minimal setup config that:
  - opens HyprConfig fullscreen on the welcome screen,
  - restarts it automatically if it crashes,
  - always keeps emergency keybinds (open terminal, exit Hyprland, show help).
- Welcome flow: language, keyboard, monitors, shell, login screen, theme, keybind preset.
- When finished: write the final config, reload Hyprland, land on the ready desktop.
  The app then becomes the normal configurator.

**Done when:** a KDE or GNOME user can install Hyprland + Caelestia through the app and
keep using their old desktop with nothing changed.

## Phase 3 — From a bare Arch install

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

## Coexistence rules (Phase 2 onwards)

Everything Hyprland-related lives **inside the Hyprland session**:

- Keep the existing login manager; Hyprland only appears as one more session.
- Theme variables and Qt/GTK settings go in the Hyprland config, never in global files
  (`/etc/environment`, global toolkit configs).
- Polkit agent, notifications, bar and other session services start only inside Hyprland.
- Each desktop keeps its own portals.
- Never touch the configuration of other desktops.
