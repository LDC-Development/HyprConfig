# Team and areas

HyprConfig has two maintainers. Each owns some areas and **reviews the other's PRs**.
Owning an area means: you decide how it works, you review every change to it, and you keep
its docs up to date. It does not mean nobody else may touch it — it means they ask first.

Each maintainer owns one side of the code in every phase, so the workload stays even as the
project grows.

| Area | Paths | Owner | Reviewer |
|------|-------|-------|----------|
| Core (detection, validation, writers, backups, IPC) | `src/core/` | @nullzeiger507 | @Cmos1155 |
| Hyprland module + Lua writer | `src/modules/hyprland/`, `schemas/hyprland/` | @nullzeiger507 | @Cmos1155 |
| Developer tools (schema generator) | `tools/` | @nullzeiger507 | @Cmos1155 |
| Setup session + privileged helper (Phase 3–4) | `src/setup/`, `src/helper/` | @nullzeiger507 | @Cmos1155 |
| UI, including the welcome screen | `qml/` | @Cmos1155 | @nullzeiger507 |
| Caelestia module + schemas | `src/modules/caelestia/`, `schemas/caelestia/` | @Cmos1155 | @nullzeiger507 |
| System analysis + install flow (Phase 3–4) | `src/analysis/`, `data/`, `docs/system-analysis.md` | @Cmos1155 | @nullzeiger507 |
| Testing and test lab | `tests/`, `docs/testing.md` | @Cmos1155 | @nullzeiger507 |
| Shared: rules, roadmap, build, CI, releases | `CLAUDE.md`, `ROADMAP.md`, `CMakeLists.txt`, `.github/` | both | both must approve |

## Who does what, per phase

| Phase | @nullzeiger507 | @Cmos1155 |
|-------|----------------|-----------|
| 1 — Hyprland | Core, Hyprland module, Lua writer, schema generator, Hyprland schemas | UI (Essentials, Advanced, Displays page, editor), tests |
| 2 — Shells | Core and bridge for other programs | Caelestia module and schemas, tests |
| 3 — Welcome + setup session | Setup session config, emergency keybinds, apply-and-reload | Welcome screen, system analysis, coexistence tests |
| 4 — Bare Arch install | Privileged helper, `hyprconfig init` | Install flow, roles data, fresh-install tests |

## Testing

@Cmos1155 runs the test lab, including spare laptops that can be wiped freely. Typical runs:

- Fresh `archinstall` → `hyprconfig init` → setup session (Phase 4).
- Hyprland installed next to KDE and GNOME, checking nothing changes in the other desktops
  (Phase 3).
- Multi-monitor setups and CachyOS.
- NVIDIA and AMD/Intel GPUs when available.

Any change to installation, the privileged helper or the setup session must be tested on a
real machine before it is merged. Write down what was tested in the PR.

## Contracts between areas

Where two areas meet, the interface is written down in `docs/contracts/` **before** code is
written against it, and changed only by a PR both maintainers approve:

- `docs/contracts/schema-format.md` — the schema format (core ↔ UI ↔ modules).
- `docs/contracts/ui-bridge.md` — what the C++ core exposes to QML (core ↔ UI).
- `docs/contracts/module-interface.md` — what each module tells the core, and what the core does
  for it (core ↔ modules).
- `docs/contracts/hyprland-lists.md` — monitors, shortcuts, rules and the other lists of Hyprland
  (schemas ↔ Hyprland module ↔ UI).
- `docs/contracts/analysis-helper.md` — what the analysis asks the privileged helper to do
  (analysis ↔ helper, Phase 4).

If you need something from the other side that the contract does not offer, open an issue
for the owner instead of working around it.

## Changing this file

Roles can be swapped or extended at any time by a PR that both maintainers approve.
