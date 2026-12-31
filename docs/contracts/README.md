# Contracts

Interfaces between areas owned by different maintainers (see `docs/team.md`).
Write the contract first, then code against it. Changing a contract needs approval from
both maintainers.

Approved:

- [`schema-format.md`](schema-format.md) — the schema format, version 1 (approved in
  [PR #5](https://github.com/LDC-Development/HyprConfig/pull/5); amendment 1 approved in
  [PR #35](https://github.com/LDC-Development/HyprConfig/pull/35)).
- [`ui-bridge.md`](ui-bridge.md) — objects, properties, signals and methods the C++ core
  exposes to QML, bridge version 1 (approved in
  [PR #30](https://github.com/LDC-Development/HyprConfig/pull/30)).
- [`module-interface.md`](module-interface.md) — what each module (Hyprland, a shell) tells the
  core, and what the core does for it, interface version 1 (approved in
  [PR #127](https://github.com/LDC-Development/HyprConfig/pull/127)).

Waiting for approval:

- [`hyprland-lists.md`](hyprland-lists.md) — monitors, shortcuts, gestures, rules and the other lists
  of Hyprland: their fields, and the call that each one becomes
  ([#188](https://github.com/LDC-Development/HyprConfig/issues/188)).

Planned:

- `analysis-helper.md` — the fixed operations the system analysis may ask the privileged
  helper to perform (Phase 3).
