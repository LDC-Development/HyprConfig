# Team and areas

HyprConfig has two maintainers. Each owns some areas and **reviews the other's PRs**.
Owning an area means: you decide how it works, you review every change to it, and you keep
its docs up to date. It does not mean nobody else may touch it — it means they ask first.

| Area | Paths | Owner | Reviewer |
|------|-------|-------|----------|
| Core (detection, validation, writers, backups, IPC) | `src/core/` | @nullzeiger507 | @Cmos1155 |
| Hyprland module + Lua writer | `src/modules/hyprland/`, `schemas/hyprland/` | @nullzeiger507 | @Cmos1155 |
| System analysis and installation (Phase 2+) | `data/`, `docs/system-analysis.md`, privileged helper | @nullzeiger507 | @Cmos1155 |
| UI | `qml/` | @Cmos1155 | @nullzeiger507 |
| Caelestia module + schemas | `src/modules/caelestia/`, `schemas/caelestia/` | @Cmos1155 | @nullzeiger507 |
| Developer tools (schema generator) | `tools/` | @Cmos1155 | @nullzeiger507 |
| Shared: rules, roadmap, build, CI, releases | `CLAUDE.md`, `ROADMAP.md`, `CMakeLists.txt`, `.github/` | both | both must approve |

## Contracts between areas

Where two areas meet, the interface is written down in `docs/contracts/` **before** code is
written against it, and changed only by a PR both maintainers approve:

- `docs/contracts/schema-format.md` — the schema format (core ↔ UI ↔ modules).
- `docs/contracts/ui-bridge.md` — what the C++ core exposes to QML (core ↔ UI).

If you need something from the other side that the contract does not offer, open an issue
for the owner instead of working around it.

## Test machines

Test changes on real setups before approving, especially for Phase 2+:

- Multi-desktop coexistence (Hyprland next to KDE and GNOME): @nullzeiger507.
- Multi-monitor and CachyOS: @Cmos1155.

## Changing this file

Roles can be swapped or extended at any time by a PR that both maintainers approve.
