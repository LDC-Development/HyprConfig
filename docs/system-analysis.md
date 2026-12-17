# System analysis

Before installing anything, HyprConfig analyses the system. The goal: never redo what is
already done (by `archinstall`, a manual install, or a derivative distro) and never install
something that conflicts with what is already working.

**Detect the real state of the system — never assume how it was installed.**

## Principles

1. The analysis is **read-only**. It runs as the normal user, without `sudo`, and changes
   nothing.
2. Nothing is installed, enabled or removed unless it is listed on the analysis screen and
   the user confirms.
3. The app **never removes packages** and **never disables services** that already existed.
   If a conflict can only be solved by removing something, explain it and let the user decide.
4. Installs always use `--needed` and are **simulated first**; any conflict reported by the
   simulation stops the process with an explanation.

## Two layers

### 1. Packages

pacman is the source of truth. Do not reinvent dependency resolution.

- Query installed packages and missing dependencies through **libalpm** (the library pacman
  itself uses). Equivalent commands, useful for debugging: `pacman -Q`, `pacman -T pkg...`.
- Install with `pacman -S --needed`, after a simulated transaction.

### 2. Roles

The real risk is not a missing package, it is **two programs doing the same job**.
Each role accepts several providers. For every role the app checks whether a provider is
**installed** (libalpm) and **active** (`systemctl is-enabled` / `is-active`).

| Role | Accepted providers | Default if none | Notes |
|------|-------------------|-----------------|-------|
| Audio | PipeWire (+ WirePlumber), PulseAudio | PipeWire | Never install `pipewire-pulse` over PulseAudio. |
| Network | NetworkManager, iwd, systemd-networkd | NetworkManager | Never enable a second network manager. |
| Login screen | SDDM, GDM, LightDM, greetd, ly | ask the user | If one is enabled, only make sure the Hyprland session is listed. |
| GPU driver | NVIDIA (proprietary/open), Mesa | by detected GPU | Never swap a working driver. |
| Polkit agent | any installed agent | hyprpolkitagent | Started only inside the Hyprland session. |
| Notifications | any installed daemon, or the shell's own | the shell's own | Session-scoped. |
| Terminal | any installed terminal | a light default | Needed for emergency keybinds. |
| Portal | `xdg-desktop-portal-hyprland` | always required | Coexists with other desktops' portals. |
| Compositor | Hyprland | always required | |

## Roles are data, not code

Roles and providers live in a data file (`data/roles.json`, format to be defined), following
the same rule as `schemas/`: when Arch changes something or a new provider appears, the file
is updated by PR without touching code. It is data only — never commands.

## What the user sees

One analysis screen with three groups:

- ✅ **Already present and will be used** — e.g. "Audio: PipeWire (active)".
- ➕ **Will be installed** — exact package list and total download size.
- ⚠️ **Needs your decision** — e.g. "No login screen found: install SDDM or start from TTY?".

If everything is already in place, the screen says so and moves straight on.
