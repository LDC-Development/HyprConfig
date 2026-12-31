# Test schemas

Schema files for tests and development only. They follow
[`docs/contracts/schema-format.md`](../../../docs/contracts/schema-format.md) (format version 1)
and use the same layout as `schemas/` (`<target>/<range>.json` and
`<target>/i18n/<locale>.json`), so code under test can use this folder as its schema root.

**Never loaded for a real target.** The app loads schemas only from `schemas/`, and nothing in
`tests/` is installed or shipped. The targets here are made up and have no real module.

## `example_shell`: the development example

`example_shell/1.0.json` is the example schema from issue #9. It is not tied to any real shell.
It uses every type and feature of the contract at least once, so the core (loader, validator,
writers, migrations) and the UI (controls, layout, scopes, conditions) can be built and tested
against one file before the real Hyprland and Caelestia schemas exist.

The values are placeholders. Commands such as `example-lock` do not exist, and no value comes
from a real user's configuration.

### Locations a test module must define

Locations are defined by a module in C++, never by a schema (contract §9.1), and the core
rejects a schema that uses a location its module does not define. To load this file, a test
defines a fake `example_shell` module with these locations:

| Location id | Format | Scope | Monitors in | Path root | Meaning |
|---|---|---|---|---|---|
| `main` | json | global | | `main` | The main config file. |
| `main_monitor` | json | monitor | `files` | `main_monitor` | One file per monitor, overriding `main`. |
| `secrets` | json | global | | `secrets` | A separate file for tokens. |
| `extras` | lua | global | | `extras` | A Lua file the shell reads. |
| `extras_monitor` | lua | monitor | `keys` | `extras` | The same Lua file as `extras`, from the same starting point, so the two are checked together for overlaps (contract §9.1, §9.2). Per-monitor values live in a `monitors` table, reached through the `{monitor}` placeholder. |
| `joined` | lua | global | | `joined` | What is there comes on top of what the user's own files have (it joins, contract §9.1). Only for the cases in `conformance/`: this file does not use it. |

`locations.json`, next to this file, holds the same table for the tests and for
`tools/check_schemas.py`.

### Versions and migrations

The file covers version `1.0.0` and later (`"max": null`). Version 1.0.0 is when the made-up
shell reorganized its config, so every conversion migration has `"in": "1.0.0"`: the bindings
describe the new keys for every version in the range, and the migrations update files written
by older versions. `legacy_mode_removed` (`"in": "1.5.0"`) goes with `general.legacy_mode`,
which has `"x-until": "1.5.0"`.

### What each part of the contract uses

| Contract | Options |
|---|---|
| §5.2 `boolean`, `integer`, `number`, `string` | `panel.enabled`, `panel.height`, `appearance.font_size`, `weather.location` (and many more) |
| §5.2 numeric limits | `minimum`/`maximum` almost everywhere, `exclusiveMinimum` on `appearance.scale`, `exclusiveMaximum` on `appearance.transparency`, a large range on `idle.timeout` |
| §5.3 `color` | `panel.accent` (`x-alpha: false`), `game_mode.border_color` (`x-alpha: true`), the colors of `$defs/gradient` |
| §5.3 `path`, `font-family`, `monitor`, `workspace` | `wallpaper.directory`, `appearance.font_family`, `osd.monitor`, `workspaces.first` |
| §5.3 `icon-name`, `regex` | fields of the items of `appearance.icon_rules` |
| §5.3 `identifier` | items of `panel.hidden_items`, `name` in `idle.steps`, keys of `media.players` |
| §5.3 `hyprland-option` | keys of `game_mode.options` |
| §5.4 enums | `panel.position` (strings), `panel.visibility` (with `x-enumDescriptions`), `wallpaper.fill_mode` (`x-enumCaseInsensitive`), `pointer.focus_mode` (integers), `id` inside the items of `panel.entries` |
| §5.5 lists | `panel.hidden_items` (scalars, `uniqueItems`), `panel.entries` (groups, `x-ordered`, `x-itemKey` with `spacer` twice, `minItems`), `appearance.icon_rules` (groups, no `x-itemKey`), `appearance.highlight_gradients` (groups through `$ref`) |
| §5.5 groups | `panel.margins`, `$defs/gradient` |
| §5.5 maps | `game_mode.options` (`propertyNames` with `hyprland-option`, `minProperties`), `media.players` (identifier keys with `minLength`/`maxLength`, values are groups) |
| §5.5 three levels of nesting | `idle.steps`: list, then group, then `action` as a list of strings; `appearance.highlight_gradients`: list, then the gradient group through `$ref`, then its list of colors |
| §5.6 `$defs` and `$ref` | `panel.border` (inherits the description), `panel.inactive_border` (sets its own), the `items` of `appearance.highlight_gradients` (a `$ref` below the root, with its own title) |
| §5.7 `x-unit` | `px` `panel.height`, `pt` `appearance.font_size`, `ms` `appearance.animation_duration`, `s` `osd.timeout`, `min` `weather.refresh_interval`, `percent` `appearance.transparency`, `degrees` gradient angle, `hz` `media.visualizer_rate` |
| §5.7 `x-step` | whole steps (`panel.height`) and fractional steps (`appearance.font_size`, `appearance.scale`) |
| §5.8 `x-anyType` | `action` in `idle.steps` (string or list of strings), values of `game_mode.options` (integer, number or boolean; the default has all three) |
| §6 pages and sections | 4 pages; `panel` has a description and an icon, `behavior` has no icon; `panel/content` has a description; `system/about` has no title and holds `general.*` options, placed apart from their ids |
| §7 scopes | global only (most options), global and monitor (`panel.enabled`, `panel.position`, `panel.height`, `panel.margins`, `wallpaper.fill_mode`), monitor only (`workspaces.first`) |
| §8 `x-when` | `equals` (`panel.position`), `in` inside `all` (`panel.height`), `notEquals` on a number (`appearance.blur`), `equals` on an integer (`pointer.follow_delay`), `all` holding `any` (`notifications.sound_volume`), a condition on an option that is itself conditional (`notifications.urgent_bypass`), `x-whenHint` (`panel.height`) |
| §8 `x-apply` | `live` written out (`panel.enabled`) and by default (most), `reload` (`appearance.scale`), `restart` (`panel.position`) |
| §8 metadata | `x-keywords` (`panel.enabled`, `panel.height`, `appearance.transparency`, `idle.steps`), `x-advanced` (`panel.inactive_border`, `weather.token`), `x-sensitive` (`weather.location`, `weather.token`), `x-defaultFromTarget` (`wallpaper.directory`, `osd.monitor`), `readOnly` (`general.config_version`), `deprecated` with `x-deprecation` (`panel.autohide`, replaced by `panel.visibility`) |
| §8, §13 rule 4 `x-executes` | all three shapes §5.7 allows: `idle.before_sleep_command` (a string), `idle.lock_command` (a list of strings), `action` inside the items of `idle.steps` (a string or a list of strings; other fields of the item stay editable) |
| §9.2 bindings | all five locations; the `{monitor}` placeholder in a Lua location (`panel.margins`); a path segment with `-` (`osd.timeout`) and one starting with `_` (`general.legacy_mode`); a one-segment path (`general.config_version`) |
| §9.3 `colorEncoding` | `hex_rgb` (`panel.accent`), `hex_argb` (`panel.border`), `hypr_rgba` (`game_mode.border_color`), `hex_rgba` written out (`appearance.highlight_gradients`) and by default (`panel.inactive_border`) |
| §10 plain text | the default of `notifications.battery_warning` contains markup and must be shown as written, never rendered |
| §11.2 `x-since`, `x-until` | `media.visualizer_rate` (since 1.2.0), `general.legacy_mode` (until 1.5.0) |
| §11.3 migrations | `rename` (`wallpaper_mode_renamed`, plus `_monitor` for the per-monitor files), `rename` across locations with a `note` (`weather_token_moved`), `rename` with `int_to_bool` (`osd_mode_became_enabled`) and with `scale` (`idle_timeout_now_in_ms`), `retype` with `bool_to_int` (`pointer_follow_became_mode`) and `wrap_in_list` (`hidden_items_became_list`), `rename_value` (`visibility_values_renamed`), and `remove` (`legacy_mode_removed`) |

### Translations

`example_shell/i18n/pt_BR.json` uses every kind of translation key in contract §10: target,
pages, sections, options, keywords, enum labels and descriptions, a deprecation message,
nested fields, `additionalProperties`, `$defs` and a migration note. The fields of the gradients
in `appearance.highlight_gradients` have no text of their own, so they use the `$defs/gradient`
keys; the `items` node sets its own title and has its own key.

`media.visualizer_rate` and `media.players` have no Portuguese text on purpose, so the UI's
fallback to English can be tested.

### Page icons

The pages use the icon names `panel`, `palette` and `system`. The UI's fixed icon set does not
exist yet; until it does, the UI shows its generic icon for any name (contract §6).

## `conformance`: cases for the loader and the checker

Small valid and invalid cases that the core and `tools/check_schemas.py` both run. See
[`conformance/README.md`](conformance/README.md).

## Changing these files

- Keep every file valid under the contract version it declares. When the contract gains a
  feature, add a use of it to `example_shell`.
- Keep values made up: no real commands, no paths or tokens from a real machine.
- The app never looks for schemas in this folder on its own. Tests and development tools
  point at it explicitly.
