# Contracts

Interfaces between areas owned by different maintainers (see `docs/team.md`).
Write the contract first, then code against it. Changing a contract needs approval from
both maintainers.

Drafts:

- [`schema-format.md`](schema-format.md) — the schema format (awaiting approval from both
  maintainers).

Planned:

- `ui-bridge.md` — objects, properties, signals and methods the C++ core exposes to QML.
- `analysis-helper.md` — the fixed operations the system analysis may ask the privileged
  helper to perform (Phase 3).
