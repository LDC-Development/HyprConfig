# Schemas

Each file describes the options of one target (Hyprland or a shell) for a range of versions.
The UI builds itself from these files, so new options usually need no code changes.

Schemas are **data only**. Their structure (keywords, ids, texts) never holds Lua, shell
commands, file paths, regular expressions, URLs or any executable text. Option values and
defaults are the target's own data, so a default MAY be a command, a regular expression or a
path that the target uses; HyprConfig never runs, compiles, opens or loads them (§13 of the
contract).

## Layout

```
schemas/
  hyprland/   one file per supported Hyprland version range
  caelestia/  one file per supported Caelestia version range
  <target>/i18n/<locale>.json   translations of the texts (optional)
```

## Format

The format is defined in the contract
[`docs/contracts/schema-format.md`](../docs/contracts/schema-format.md). In short, each file
has:

- `options`: what each option is. A restricted subset of JSON Schema 2020-12 (type, default,
  limits, allowed values, texts) plus `x-` keywords (scope, conditions, unit, apply mode, …).
- `storage`: where each option is stored in the target's files (by location id and key path,
  never by file path), and how stored keys changed between versions (migrations).
- `groups`: the pages and sections the UI shows, with options in order.

The contract has a complete example. Anything it does not list makes a schema file invalid.

Check your changes with `python3 -I tools/check_schemas.py` (see
[`tools/README.md`](../tools/README.md)). CI runs the same check.
