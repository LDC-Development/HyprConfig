# Contract: schema format

| | |
|---|---|
| **Status** | Approved, format version 1. Both maintainers (Nullzeiger, Cmos) approved it in [PR #5](https://github.com/LDC-Development/HyprConfig/pull/5). |
| **Amendments** | 1. Path roots, so the overlap rule also covers locations that share one file (§9.1, §9.2; issue [#32](https://github.com/LDC-Development/HyprConfig/issues/32)). Schema files do not change. Approved by both maintainers in [PR #35](https://github.com/LDC-Development/HyprConfig/pull/35). 2. Clarifications for the loader and the checker: points that version 1 left vague are pinned down, with no new feature (§2, §5, §6, §8, §9.3, §10, §11, §13, §17; issue [#11](https://github.com/LDC-Development/HyprConfig/issues/11)). The example schema stays valid. 3. Rules for where values are stored and moved, after the security reviews of PRs [#79](https://github.com/LDC-Development/HyprConfig/pull/79) and [#80](https://github.com/LDC-Development/HyprConfig/pull/80): migrations no longer touch commands, and four smaller gaps are closed (§9.1, §9.2, §11.3, §13, §17). Of the schemas in the repository, only one migration of the test example is no longer allowed. 4. Small points from reviews (§1, §3, §5.1 to §5.3, §5.5, §8, §12, §13; issue [#92](https://github.com/LDC-Development/HyprConfig/issues/92)): two option ids are reserved, and a part of a `hyprland-option` cannot end in `.` or `-`. The other points only write down how the core works. Every schema in the repository stays valid. 5. Values set outside HyprConfig come before the `default` (§7, §12; issue [#75](https://github.com/LDC-Development/HyprConfig/issues/75)). Schema files do not change. 6. When a `rename` does not apply, migrations with the same `id`, and when a file HyprConfig owns counts as changed (§11.3, §12). They write down how the core works. Schema files do not change. 7. `x-whenHint`, a sentence that says when an option has an effect (§4, §8, §10; issue [#94](https://github.com/LDC-Development/HyprConfig/issues/94)). It is optional, and schemas ship with the app, so the format version stays 1. 8. A migration does not apply where the installed version still uses the old key, something inside it or the option around it, and one with `convert` needs an option at the new key (§11.3). No migration in the repository changes. 9. A migration waits while another one still needs something inside its old key, and one bad item no longer makes a whole list count as unused (§11.3; issue [#156](https://github.com/LDC-Development/HyprConfig/issues/156)). No migration in the repository changes. 10. Lists of things such as monitors and shortcuts, each as one option: conditions between the fields of a group, `x-uniqueBy`, `x-tryFirst`, locations that join, and new formats, also for the keyboard layout (§4, §5.3, §5.5 to §5.7, §7, §8, §9.1, §12, §17; issues [#188](https://github.com/LDC-Development/HyprConfig/issues/188) and [#208](https://github.com/LDC-Development/HyprConfig/issues/208)). All of it is optional, and schemas ship with the app, so the format version stays 1. 11. Small points from the security review of the lists: two words that are no key, the largest number of a workspace (§5.3), and a default that holds a command (§12, rule 9). Every schema in the repository stays valid. 12. Commands that the user chooses: the format `command` (§5.3, §13; issues [#198](https://github.com/LDC-Development/HyprConfig/issues/198) and [#199](https://github.com/LDC-Development/HyprConfig/issues/199)). It is optional, and schemas ship with the app, so the format version stays 1. |
| **Format version** | 1 |
| **Connects** | Core (loads, validates, writes) ↔ UI (renders controls) ↔ modules (bind options to files) |
| **Replaces** | The draft in `schemas/README.md` |

A schema file describes the options of one **target** (Hyprland or a shell) for one range of
target versions. The core loads it, the UI builds its controls from it, and the target's module
uses it to read and write the target's own config files.

The words **MUST**, **MUST NOT**, **SHOULD** and **MAY** are used as in RFC 2119.

---

## 1. Principles

1. **Data only.** A schema file is JSON data. Its structure (keywords, ids, texts) never
   contains code, commands, templates, expressions, regular expressions, URLs or file system
   paths. Option values and defaults are the target's own data: they MAY hold such text when
   the target expects it (a command, a regular expression, a path), and HyprConfig never runs,
   compiles, opens or loads them (§13).
2. **What an option is, apart from where it is stored.** Each file has two sections:
   - `options`: the catalog. Type, default, validation, texts, conditions and metadata.
     The UI and the validator only read this section.
   - `storage`: the adapter. Where each option lives in the target's files and how stored
     keys changed between versions. Only the core and the target's module read this section.

   When a target renames a key in its own file, only `storage` changes. The option id,
   translations and UI stay the same.
3. **JSON Schema as the base.** Every option definition is a schema in a restricted subset of
   [JSON Schema 2020-12](https://json-schema.org/draft/2020-12/json-schema-core), plus
   extension keywords that start with `x-`. JSON Schema treats unknown keywords as
   annotations, so standard tools can still validate values against an option.
4. **Closed format.** HyprConfig is stricter than JSON Schema. A keyword, format, unit, scope,
   location, color encoding or converter that this contract does not list makes the **whole
   file invalid**. A schema can never smuggle in behavior through a field the core ignores.
5. **The app writes only what the user changed.** An option the user did not change is never
   written, so its default never reaches the target's files. See [§12](#12-writing-rules).

---

## 2. Files and layout

```
schemas/
  <target>/
    <range>.json        one file per supported version range, e.g. 1.0.json
    i18n/
      <locale>.json     translations, e.g. pt_BR.json (see §10)
```

- `<target>` is the target id (§3). It is also the id of the module that handles the target.
- A file MUST be UTF-8 JSON (RFC 8259), with no byte order mark.
- A file with a **duplicate key** in any object is invalid. Parsers disagree on which
  duplicate wins, so the core MUST reject such files instead of choosing one.
- A string MUST NOT hold an unpaired surrogate escape, such as `"\ud800"` alone: it is valid
  JSON grammar, but it stands for no character, and parsers disagree on what to do with it
  (RFC 8259 §8.2). A pair that encodes one character (`"😀"`) is fine.
- Every length in this contract (`maxLength`, the text limits in §10, the limits in §13) is
  counted in Unicode code points, as in JSON Schema (validation §6.3.1): not in bytes and not
  in UTF-16 code units. `é` counts 1, and so does `😀`.
- A **control character** is any character of the Unicode category Cc: U+0000 to U+001F,
  U+007F and U+0080 to U+009F. §5.2 says which ones values may hold, and §10 which ones texts
  may hold.
- JSON objects have no order, and Qt's `QJsonObject` sorts keys. Wherever order matters
  (UI order, list items), this format uses arrays or an explicit `x-order` keyword.

### Top-level document

```json
{
  "hyprconfigSchema": 1,
  "target": "example_shell",
  "title": "Example Shell",
  "versions": { "min": "1.0.0", "max": "2.0.0" },
  "$defs": { },
  "groups": [ ],
  "options": { },
  "storage": { "bindings": { }, "migrations": [ ] }
}
```

| Field | Required | Meaning |
|---|---|---|
| `hyprconfigSchema` | yes | Format version, the integer `1` for this contract. The core MUST refuse files with a version it does not know. |
| `target` | yes | Target id (§3). MUST equal the folder name. |
| `title` | yes | Display name of the target (plain text, §10). |
| `versions` | yes | The target versions this file describes (§11.1). |
| `$defs` | no | Reusable value schemas (§5.6). |
| `groups` | yes | UI layout: pages and sections (§6). |
| `options` | yes | The catalog: option id → option definition (§4, §5). |
| `storage` | yes | The adapter: `bindings` (required, §9) and `migrations` (optional, §11). |

---

## 3. Ids

Option ids, group ids, section ids, target ids and migration ids all use the same syntax:

- One or more segments separated by `.`.
- Each segment starts with a lowercase ASCII letter, followed by ASCII letters, digits or `_`.
- At most 8 segments and 128 characters in total.

Examples: `panel.height`, `idle.lock_timeout`, `example_shell`. Not valid: `Panel.height`
(uppercase start), `example-shell` (`-` is not allowed), `panel..height` (empty segment).

Rules:

- An option id is HyprConfig's own name for the option. It does not have to match the key in
  the target's file; that is what `storage` is for.
- An option id MUST NOT be `target` or `group`. Translation keys start with these words (§10):
  `target:title` could be the title of the target or of that option. Longer ids, such as
  `group.insert_after_current`, are fine.
- **Option ids are stable.** Once released, an id keeps its meaning in every later file of the
  same target. If a target changes an option's meaning, the schema adds a new id and removes
  the old one (with a migration, §11.3). Translations and the UI rely on this.

---

## 4. Option definitions

`options` is an object. Each key is an option id and each value is an **option definition**:
a JSON Schema (from the subset in §5) with optional extension keywords.

```json
"panel.height": {
  "type": "integer",
  "minimum": 16,
  "maximum": 96,
  "default": 32,
  "title": "Panel height",
  "description": "Height of the panel.",
  "x-unit": "px",
  "x-step": 2,
  "x-scopes": ["global", "monitor"],
  "x-apply": "live",
  "x-keywords": ["size", "thickness"],
  "x-when": { "option": "panel.enabled", "equals": true }
}
```

Every option definition MUST have `type` (or `x-anyType`, §5.8, or `$ref`), `default` and
`title`. The `default` MUST be valid against the option's own schema.

### Keywords allowed at the root of an option definition only

| Keyword | Type | Default | Meaning |
|---|---|---|---|
| `x-scopes` | array of scope names | `["global"]` | Where the option can have its own value (§7). |
| `x-apply` | `"live"` \| `"reload"` \| `"restart"` | `"live"` | How a change takes effect (§8). |
| `x-tryFirst` | boolean | `false` | A change is tried before it is saved (§8). |
| `x-when` | condition | none | The option only matters when the condition holds (§8). |
| `x-whenHint` | string | none | When the option matters, in words (§8). |
| `x-keywords` | array of strings | `[]` | Extra search words, in English (§10). |
| `x-advanced` | boolean | `false` | Hidden unless the user shows advanced options. |
| `x-sensitive` | boolean | `false` | Secret or personal value (§8). |
| `x-defaultFromTarget` | boolean | `false` | The target works out the default at run time; `default` is only an example (§8). |
| `x-since` | version | none | First target version that has this option (§11.2). |
| `x-until` | version | none | First target version that no longer has it (§11.2). |
| `x-deprecation` | object | none | Message and replacement for a deprecated option (§8). |

---

## 5. Values: the JSON Schema subset

### 5.1 Allowed JSON Schema keywords

Only these JSON Schema keywords are allowed, at any nesting level:

| Group | Keywords |
|---|---|
| Type | `type` (a single string, never an array; for a value that can take one of several types, see `x-anyType` in §5.8) |
| Choices | `enum` |
| Numbers | `minimum`, `maximum`, `exclusiveMinimum`, `exclusiveMaximum` |
| Strings | `minLength`, `maxLength`, `format` (values from §5.3 only) |
| Lists | `items`, `minItems`, `maxItems`, `uniqueItems` |
| Groups | `properties`, `required` |
| Maps | `additionalProperties` (schema only), `propertyNames`, `minProperties`, `maxProperties` |
| Annotations | `title`, `description`, `default`, `deprecated`, `readOnly`, `$comment` |
| Reuse | `$ref` (local only, §5.6) |

Everything else in JSON Schema is **not allowed**, including: `$id`, `$schema`, `$anchor`,
`$dynamicRef`, `allOf`, `anyOf`, `oneOf`, `not`, `if`/`then`/`else`, `dependentRequired`,
`dependentSchemas`, `const`, `pattern`, `patternProperties`, `contains`, `prefixItems`,
`unevaluatedItems`, `unevaluatedProperties`, `multipleOf`, `examples`, `writeOnly`,
`contentEncoding` and `contentMediaType`.

Rules that hold wherever these keywords are used:

- A node MUST NOT have both `minimum` and `exclusiveMinimum`, nor both `maximum` and
  `exclusiveMaximum`.
- Bounds MUST leave at least one valid value. A range that holds no value of the node's type
  makes the file invalid: `minimum` 5 with `maximum` 3, or an `integer` with
  `exclusiveMinimum` 0 and `exclusiveMaximum` 1. In the same way, `minLength`, `minItems` and
  `minProperties` MUST NOT be greater than `maxLength`, `maxItems` and `maxProperties`.
- Every `default`, at every level, MUST be valid against the node it is on: at the root of an
  option, inside `items`, `properties` and `additionalProperties`, next to `$ref` (against
  the definition it points to) and inside `$defs`.

Why:

- **No `pattern`**: a regular expression from a data file can take exponential time on some
  inputs and freeze the app. The closed list of formats in §5.3 covers the real needs. A value
  that is itself a regular expression for the target is a different thing: it uses
  `format: regex` (§5.3), and HyprConfig never compiles it.
- **No combinators** (`oneOf`, `if`/`then`, …): the UI could not draw one clear control for
  "one of these shapes", and the validator in C++ stays small enough to audit. The one real
  need, a value that can be a string or a list of strings, is covered by `x-anyType` (§5.8),
  which takes only names from a closed list.
- **No remote `$ref`**: the app has no network access, and every file must be readable on
  its own.
- **`$comment`** is how schema authors leave notes, since JSON has no comments. It is never
  shown in the UI.

### 5.2 Scalar types

| `type` | Values | Notes |
|---|---|---|
| `boolean` | `true`, `false` | Toggle. |
| `integer` | whole numbers | A number with no fractional part is an integer however it is written (`1`, `1.0`, `1e2`), as in JSON Schema (validation §6.1.1). MUST stay within ±(2^53 − 1), the range a double (and QML) holds exactly. |
| `number` | finite numbers | No NaN or infinity. |
| `string` | UTF-8 text | MUST NOT contain a control character (§2) other than tab (U+0009) and newline (U+000A). At most 4096 characters; `maxLength` MAY lower this limit, never raise it. |

`null` is not a type in this format. "No value" is expressed by the option being absent from
the target's file (§12).

Two values are equal as in JSON Schema (core §4.2.2): numbers when they have the same
mathematical value (`1` and `1.0`), strings when they have the same code points, arrays when
they have equal items in the same order, and objects when they have the same keys with equal
values. This equality applies to duplicates in `enum`, to `uniqueItems` and to `x-when`, with one
exception for enums that are read without regard to case (§8).

### 5.3 Formats

`format` gives a string a meaning, so the UI can choose a better control. Only these values
are allowed:

| `format` | Value syntax | UI hint |
|---|---|---|
| `color` | `#RRGGBB` or `#RRGGBBAA`, hex digits in either case | Color picker. See `x-alpha` below. |
| `path` | A file system path as the target expects it | Text field; the UI MAY offer a file picker that only fills in the text. Never opened or loaded (§13). |
| `font-family` | A font family name | Font list. |
| `icon-name` | An icon name from the icon theme | Text field, with no preview. Never resolved or loaded (§13). |
| `monitor` | A monitor (output) name, e.g. `DP-1`, that passes the check in §13, rule 3 | List of connected monitors. |
| `workspace` | A workspace name or number (rule below), e.g. `3`, `name:web` or `e+1` | Text field. |
| `identifier` | ASCII letters, digits, `_` and `-`, starting with a letter | Text field. |
| `hyprland-option` | A Hyprland option name (rule below), e.g. `general:gaps_in` | Text field. |
| `regex` | A regular expression that the target compiles | Text field, with a note that the target interprets the value. HyprConfig never compiles, runs or checks it (§13). |
| `key-combination` | The keys of a shortcut (rule below), e.g. `SUPER + SHIFT + Q` | A field that takes the keys the user presses. |
| `monitor-mode` | `preferred`, `highres`, `highrr`, `1920x1080` or `1920x1080@59.94` | The modes of the monitor. |
| `monitor-position` | `auto`, `auto-left`, `auto-right`, `auto-up`, `auto-down`, or `<x>x<y>`, e.g. `-1920x0` | The picture of the monitors. |
| `input-device` | The name of a mouse, touchpad or keyboard, as the target lists it | List of devices. |
| `global-shortcut` | A shortcut that a running program offers, e.g. `caelestia:launcher` | List of the ones on offer. |
| `environment-value` | The value of an environment variable: no `/` and no control character | Text field. |
| `xkb-layouts` | Codes of keyboard layouts, e.g. `br` or `us,br` | List of layouts by name (below). |
| `xkb-variants` | A variant for each of those layouts, e.g. `,dvorak` | Part of the same list. |
| `xkb-options` | Options of the keyboard, e.g. `grp:alt_shift_toggle` | List of options by name. |
| `command` | A command that the user chose in HyprConfig (rules below) | A field that shows all of it, with ways to pick a program. |

`x-alpha` (boolean, default `true`) MAY be used next to `"format": "color"`. When `false`,
the color has no alpha channel and the UI MUST NOT offer one.

- With `x-alpha` `true`, both forms are valid, and `#RRGGBB` is an opaque color (`AA` is
  `FF`).
- With `x-alpha` `false`, only `#RRGGBB` and `#RRGGBBFF` are valid.
- These are the forms a schema and the value check accept. The core then holds every color
  as `#RRGGBBAA`, and in the target's files the form follows `colorEncoding` (§9.3).

A `monitor` value or map key MUST pass the same check as a monitor name in §13, rule 3: ASCII
letters, digits, `_`, `-` and `.`, 1 to 64 characters, and not `.` or `..`. Hyprland can also
name a monitor by its description (`desc:` followed by the make and model). Those names do
not fit this check and are not supported in format version 1.

`hyprland-option` names a Hyprland option the way `hyprctl` and several shells write it, with
`:` between the parts:

- One to 8 segments, separated by `:`, at most 128 characters in total.
- Each segment starts with a lowercase ASCII letter, followed by lowercase ASCII letters,
  digits, `_`, `.` or `-`.
- A segment MUST NOT contain `--` or `..`. Why: a target may use the segments in Lua code, where
  `--` starts a comment and `..` joins strings, so either one could change the code the target
  builds.
- A segment MUST NOT end in `.` or `-`. Otherwise a target that joins the segments with one of
  these characters would make the same thing: `a.:b` would become `a..b`.
- Examples: `general:gaps_in`, `decoration:shadow:enabled`, `general:col.active_border`,
  `input:touchpad:tap-to-click`. All 353 option names in Hyprland 0.56.2 match (§16), and all
  407 in 0.57.2.
- Spaces, quotes, brackets, `;`, `=` and `,` are not allowed. A name can therefore never carry
  a second keyword, a value or code when a target passes it on to Hyprland.
- The core checks the syntax only. It does not check that the option exists.
- It covers option names only, not per-device settings, whose names include a device name.
  Hyprland lowercases device names but keeps `:` and digits at the start of a part (a touchpad
  named `ELAN0001:00 04F3:3140 Touchpad` becomes `elan0001:00-04f3:3140-touchpad`), so they do
  not fit this format. Per-device settings are an open question (§17).

`key-combination` has one form for each combination, so that two equal ones are the same text:

- The modifiers come first: `SUPER`, `CTRL`, `ALT` and `SHIFT`, each at most once and in this order.
  Then comes one key. ` + ` is between the parts: a space, a plus sign and a space.
- The key is one of: the name that XKB gives it (ASCII letters, digits and `_`, at most 64), such as
  `Q`, `Return` or `XF86AudioMute`; `code:` and a number from 1 to 65535; `mouse:` and a number from
  272 to 65535; or `mouse_up`, `mouse_down`, `mouse_left` or `mouse_right`.
- A word that is a modifier for the target is no key: the four above, `CONTROL`, `CAPS`, `WIN`,
  `LOGO`, `META` and `MOD1` to `MOD5`, in either case. `Super_L` is one.
- `all` and `catchall` are no keys either, in either case. Hyprland takes the first one for every
  shortcut there is, and the second one for any key.
- The core checks the syntax only. It does not check that a keyboard has the key.

`workspace`: when the first word of the text has only digits, it is a number from 1 to 2147483647, with
no `0` in front. Hyprland 0.56 crashes with a larger one, also with spaces around it or with `silent`
after it. For any other text, only the general string rules apply (§5.2).

`monitor-mode`: the width and the height have 1 to 5 digits, and the refresh rate 1 to 4, with at
most 3 after a point. None starts with `0`. `monitor-position`: each number has 1 to 6 digits, after
a `-` when it is negative.

`input-device` has 1 to 128 characters: no space, comma, uppercase ASCII letter or control character.
Hyprland takes those out of the names it lists. `global-shortcut` has at most 256 characters, none of
them a control character, and a `:` with something on both sides. `environment-value` has 1 to 256.

**Keyboard layouts.** The three `xkb-` formats keep the text that the target's file has today: codes
with a `,` between them and no spaces.

- A layout has 1 to 64 ASCII letters, digits, `_` or `-`. A variant is the same, and may also be
  empty. An option may also have `:`, `+` and `.`.
- An empty text is valid, and means none.
- The core checks the syntax only. A code that the system does not know is kept, and can still be
  typed (bridge contract, [`ui-bridge.md`](ui-bridge.md), §4.1).
- The variants belong to the layouts by position: in `us,br` and `,dvorak`, `br` has the variant
  `dvorak`. So a control needs both. They belong together when they are options of the same section
  (§6) or fields of the same group. A section or a group MUST NOT have two of the same `xkb-` format,
  and one with `xkb-variants` MUST have `xkb-layouts`.

**Commands that the user chooses.** `command` is for one that the user picks or types in HyprConfig,
and that the target then runs in a shell, such as the program of a shortcut (`CLAUDE.md`, "Commands
chosen by the user"). It is not for the commands in a target's own files. Those are `x-executes`, and
nobody changes them here (§13, rule 4).

- It has 1 to 1000 characters, and each of them shows on the screen: no line break or other control
  character, no space but the normal one, no character without a width, and no mark that changes the
  direction of the text. In the words of Unicode, that leaves out the categories `Z` (all but U+0020)
  and `C`, and some letters, marks and symbols that show nothing: U+034F, U+115F, U+1160, U+17B4,
  U+17B5, U+180B to U+180F, U+2800, U+3164, U+FE00 to U+FE0F, U+FFA0, U+FFFC, U+13441, U+13442,
  U+16FE4, U+1D159 and U+E0100 to U+E01EF.
- There is no space at its ends, and no `[` at the start. Hyprland reads what is between that one and
  the next `]` as rules for the window, and does not run it.
- **A schema says where a command can be, and never has one.** The node is one field of the groups in
  the option's own list, and the only one with this format. It has no `default`, no `enum` and no
  `x-executes`, and no `default` of the list or of its items has a value for it.
- The option is not `x-sensitive`, has no `x-tryFirst` and only the global scope, and its location
  joins (§9.1). So the command goes into a file that only HyprConfig writes.
- Nothing is written before the user has seen the whole command and confirmed it (bridge contract
  §8.5).

### 5.4 Enums

`enum` lists the allowed values. Values MUST all be strings or all be integers, matching
`type`, with no duplicates (equality as in §5.2). Each value MUST also be valid against the
node's other keywords (`format`, `minLength`, `maxLength`, `minimum`, `maximum`, …). The
values are exactly what the target stores, so no mapping is needed when writing.

Labels and help for each value use two extension keywords, parallel to `enum`:

| Keyword | Meaning |
|---|---|
| `x-enumLabels` | Array of display labels, same length and order as `enum`. Required when `enum` is used. |
| `x-enumDescriptions` | Optional array of descriptions, same length and order as `enum`. |

```json
"panel.position": {
  "type": "string",
  "enum": ["top", "bottom", "left", "right"],
  "x-enumLabels": ["Top", "Bottom", "Left", "Right"],
  "default": "top",
  "title": "Position"
}
```

Integer enums cover targets that store choices as numbers:

```json
"pointer.focus_mode": {
  "type": "integer",
  "enum": [0, 1, 2],
  "x-enumLabels": ["Disabled", "Follow pointer", "Click to focus"],
  "default": 1,
  "title": "Focus mode"
}
```

Some targets read string enums without regard to case (Caelestia accepts `"shapes"` for
`"Shapes"`). `x-enumCaseInsensitive` (boolean, default `false`, string enums only) says so:

- A value read from the user's files matches an enum value when the two are equal after
  ASCII case folding (`A`–`Z` to `a`–`z`, nothing else). It is valid, and the UI shows the
  matching enum value as selected.
- The core keeps the value as it was read until the user picks another one. Then it writes
  the spelling listed in `enum`. It never rewrites a value only to change its case.
- The enum values of such an option MUST NOT differ only by case.

Without the flag, enum values match exactly, case included.

### 5.5 Composite types: list, group, map

| Kind | Schema shape | Example use |
|---|---|---|
| **List** | `"type": "array"` with `items` | Names of hidden tray items, a list of idle timeouts |
| **Group** | `"type": "object"` with `properties` | A gradient (`colors` + `angle`), CSS-style gaps (`top/right/bottom/left`) |
| **Map** | `"type": "object"` with `additionalProperties` | Named instances, e.g. one entry per named bar |

Rules for **lists**:

- `items` is required and is a single schema; all items have the same shape.
- `maxItems` is required (at most 1000), so the UI and the writer always have a bound.
- `x-ordered` (boolean, default `false`): when `true`, the order of items is meaningful
  and the UI MUST offer a way to reorder them. The core always keeps the order it read,
  whatever this flag says.
- `x-itemKey` (string): for lists of groups, the name of the property whose value labels
  each item in the UI. It is a **label, not a unique key**: values MAY repeat (Caelestia's
  default bar has two `spacer` entries on purpose). When a value repeats, the UI numbers the
  items that share it, in list order, for example "spacer (1)" and "spacer (2)". It plays no
  part in matching items when writing (§12, rule 3).
- `uniqueItems` MAY be used for lists of scalars. Items are compared as in §5.2.
- The property named by `x-itemKey` MUST be listed in `required` and be a `string` or an
  `integer`.
- `default` values inside `items` are used to fill a new item when the user adds one. They
  are never written on their own (§12), and they never fill an `x-executes` field (§13).
- `x-uniqueBy` (an array of 1 to 4 field names), for lists of groups: no two items may have the same
  values in all of these fields. Each one MUST be a field of the items, with a `type` that is not a
  list, a group or a map. The later of two equal items is a `DuplicateItem`. A field that an item
  does not have counts as its `default`, and without one, it equals only a field that is not there
  either. Two `key-combination` texts are also equal when only the case of their letters differs.

Rules for **groups**:

- `properties` is required. `additionalProperties` MUST NOT be present.
- Property names use the path segment syntax of §9.2: an ASCII letter or `_`, then ASCII
  letters, digits, `_` or `-`, at most 64 characters. A name therefore never holds `/` or `:`,
  which separate the parts of a translation key (§10). When any binding of the option uses a
  `lua` location, the property names in its value MUST also be valid Lua names and not Lua
  reserved words, as path segments are, so the Lua writer never quotes them.
- `x-order` (array of property names) gives the display order and MUST list every property
  when there are two or more.
- `required` lists the properties a valid value MUST contain.
- Fields that the schema does not list are not an error. They are preserved as they are
  (§12), because a newer target version may have added them.
- **`x-when` on a field** says that it only counts with certain values of another field of the same
  group: a shortcut only has a direction when its action needs one.

  ```json
  "direction": {
    "type": "string",
    "enum": ["left", "right", "up", "down"],
    "x-enumLabels": ["Left", "Right", "Up", "Down"],
    "default": "left",
    "title": "Direction",
    "x-when": { "field": "action", "in": ["focus_direction", "move_window", "swap_window"] }
  }
  ```

  - It has `field` and exactly one of `equals`, `notEquals`, `in` or `notIn`. There is no `all` or
    `any`. The values follow the rules of §8 for the type and the `enum` of the other field.
  - `field` MUST name a field that comes earlier in `x-order`, with `type` `boolean`, `integer`,
    `number` or `string`. So conditions never form a cycle.
  - The other field counts with its value, or its `default` when it is not there. When it has
    neither, or does not count itself, the condition is false.
  - A field with `x-when` MUST NOT be in `required`. One that the rest makes no sense without SHOULD
    have a `default`.
  - A field that does not count is still kept and still valid, like a disabled option (§8): the user
    may go back to the other value. The UI does not show it (ui-bridge.md §7).

Rules for **maps**:

- `additionalProperties` is required and is the schema of every value. `properties` MUST NOT
  be present. It MAY use `x-anyType` (§5.8) when values of one map have different types.
- `propertyNames` MAY restrict keys, using only `format` (`identifier`, `monitor`,
  `workspace` or `hyprland-option`), `minLength` and `maxLength`. No other keyword is allowed
  in it, annotations included. Without it, keys use the `identifier` format.
- `maxProperties` is required (at most 1000). It and `minProperties` are for maps only: a group
  has the fields its schema lists.
- Entries are matched by key when writing. When the user renames a key, the entry keeps its
  unknown fields under the new key.

Lists, groups and maps MAY nest inside one another, at most **3 levels** deep. For example, a
list of groups whose fields include a list of strings uses all 3 levels. Levels are counted
after `$ref` is resolved: a `$ref` counts as the list, group or map it points to. An
`x-anyType` that lists `array-of-string` counts as a list.

Example: a gradient, as a group.

```json
"border.active_color": {
  "type": "object",
  "title": "Active border",
  "properties": {
    "colors": {
      "type": "array",
      "title": "Colors",
      "items": { "type": "string", "format": "color" },
      "minItems": 1,
      "maxItems": 10,
      "x-ordered": true
    },
    "angle": {
      "type": "integer",
      "title": "Angle",
      "minimum": 0,
      "maximum": 360,
      "x-unit": "degrees"
    }
  },
  "x-order": ["colors", "angle"],
  "required": ["colors"],
  "default": { "colors": ["#33CCFFEE", "#00FF99EE"], "angle": 45 }
}
```

Example: a list of groups.

```json
"idle.steps": {
  "type": "array",
  "title": "Idle steps",
  "maxItems": 10,
  "x-itemKey": "name",
  "items": {
    "type": "object",
    "properties": {
      "name": { "type": "string", "format": "identifier", "title": "Name", "maxLength": 32 },
      "seconds": { "type": "integer", "title": "After", "minimum": 1, "maximum": 86400, "x-unit": "s" },
      "enabled": { "type": "boolean", "title": "Enabled", "default": true }
    },
    "x-order": ["name", "seconds", "enabled"],
    "required": ["name", "seconds"]
  },
  "default": [ { "name": "dim", "seconds": 120, "enabled": true } ]
}
```

### 5.6 Reuse with `$ref`

The top-level `$defs` object holds named value schemas that several options share (for
example, one gradient shape for many border colors).

- `$ref` MUST have the form `#/$defs/<name>`, where `<name>` uses the id syntax (§3).
- A schema inside `$defs` MUST NOT contain `$ref`. There are no chains, so there are no cycles.
- Next to `$ref`, only these keywords are allowed: the annotations `title`, `description`,
  `default`, `deprecated`, `readOnly` and `$comment`, and, when the `$ref` is at the root of
  an option, the keywords of §4 (`x-scopes`, `x-apply`, `x-when`, `x-keywords`, `x-advanced`,
  `x-sensitive`, `x-defaultFromTarget`, `x-since`, `x-until`, `x-deprecation`).
- No other keyword is allowed next to `$ref`, and no keyword of §5.7 either (`x-unit`,
  `x-step`, `x-alpha`, `x-enumLabels`, `x-enumDescriptions`, `x-enumCaseInsensitive`,
  `x-ordered`, `x-itemKey`, `x-uniqueBy`, `x-order`, `x-anyType`, `x-executes`, and `x-when` on a
  field). Those shape the value or
  how it is edited, and a shared definition is never changed for one use. A use that needs a
  different shape needs its own definition.

### 5.7 Extension keywords allowed at any nesting level

| Keyword | Applies to | Meaning |
|---|---|---|
| `x-unit` | `integer`, `number` | Display unit: `px`, `pt`, `ms`, `s`, `min`, `percent`, `degrees` or `hz`. A label only; the UI never converts the stored number. |
| `x-step` | `integer`, `number` | Step for sliders and spin boxes. A positive number. It does not restrict valid values. |
| `x-alpha` | `string` with `format: color` | §5.3. |
| `x-enumLabels`, `x-enumDescriptions` | `enum` | §5.4. |
| `x-enumCaseInsensitive` | `string` with `enum` | §5.4. |
| `x-ordered`, `x-itemKey`, `x-uniqueBy` | `array` | §5.5. |
| `x-when`, with `field` | a field of a group | §5.5. |
| `x-order` | `object` with `properties` | §5.5. |
| `x-anyType` | in place of `type` | §5.8. |
| `x-executes` | `string`, an `array` of `string`, or an `x-anyType` that lists only `string` and `array-of-string` | The target runs this value as a command or a program. Read-only in format version 1. The rule applies to each such field on its own, at any nesting level, for example a `command` field inside the items of a list (§13, rule 4). |

### 5.8 Values with more than one type: `x-anyType`

Some targets accept one value in several forms. Caelestia's idle actions are either a string
(`"lock"`) or a list of strings (`["suspendThenHibernate"]`). `x-anyType` describes this with
a closed list of type names, instead of `oneOf`:

```json
"action": {
  "x-anyType": ["string", "array-of-string"],
  "title": "Action",
  "maxLength": 256,
  "maxItems": 32,
  "x-executes": true
}
```

- `x-anyType` takes the place of `type`. A schema has exactly one of `type`, `x-anyType` or
  `$ref`.
- Its value is an array of 2 to 5 distinct names from this closed list: `boolean`,
  `integer`, `number`, `string`, `array-of-string` (a list whose items are all strings).
- A value is valid when it is valid for one of the listed types. The value's JSON type picks
  the type: `true` or `false` is a `boolean`; a whole number is an `integer` when `integer` is
  listed, otherwise a `number`; any other number is a `number`; a string is a `string`; an
  array is an `array-of-string`, and every item must be a string.
- Only these keywords are allowed next to it, each applying to the types it fits:

  | Keywords | Apply to |
  |---|---|
  | `minimum`, `maximum`, `exclusiveMinimum`, `exclusiveMaximum`, `x-unit`, `x-step` | `integer`, `number` |
  | `minLength`, `maxLength` | `string`, and every item of `array-of-string` |
  | `minItems`, `maxItems`, `x-ordered` | `array-of-string`. `maxItems` is required when `array-of-string` is listed. |
  | `title`, `description`, `default`, `deprecated`, `readOnly`, `$comment`, `x-executes` | the value as a whole |

  At the root of an option, the keywords of §4 are allowed too. `enum`, `format`, `items`,
  `properties` and `additionalProperties` are not.
- The UI shows the control for the value's current type and a way to switch to another listed
  type. A new value starts with the first listed type. Switching is an edit by the user; the
  core never converts a value from one type to another on its own (`"lock"` stays a string).
- `x-when` (§8) cannot refer to an option that uses `x-anyType`.

Example: a map whose keys are Hyprland option names and whose values are booleans or numbers,
like Caelestia's game mode options. The target passes them on to Hyprland, so the schema leaves
out `string` (§13, rule 4).

```json
"game_mode.options": {
  "type": "object",
  "title": "Game mode options",
  "propertyNames": { "format": "hyprland-option" },
  "additionalProperties": { "x-anyType": ["integer", "number", "boolean"], "title": "Value" },
  "maxProperties": 100,
  "default": { "animations:enabled": 0, "general:gaps_in": 0, "general:border_size": 1 }
}
```

---

## 6. Groups: the UI layout

`groups` is an ordered array of **pages**. Each page has an ordered array of **sections**, and
each section lists option ids in display order.

```json
"groups": [
  {
    "id": "panel",
    "title": "Panel",
    "description": "The bar at the edge of the screen.",
    "icon": "panel",
    "sections": [
      { "id": "layout", "title": "Layout", "options": ["panel.enabled", "panel.position", "panel.height"] },
      { "id": "colors", "title": "Colors", "options": ["panel.accent"] }
    ]
  }
]
```

- Page and section ids use the id syntax (§3). Page ids are unique across all pages; section
  ids are unique within their page.
- Every page has at least one section, and every section lists at least one option.
- `title` is required on pages and optional on sections; `description` is optional on both.
- `icon` is optional and names an icon from the UI's own fixed set. It uses the id syntax with
  a single segment (§3). An unknown name falls back to a generic icon. It is never a path or
  URL.
- **Every option appears in exactly one section.** Group placement is presentation only: it
  does not have to follow the option id or the storage path.

---

## 7. Scopes: global and monitor

`x-scopes` lists where an option can have its own value:

| Scope | Meaning |
|---|---|
| `global` | One value for the whole target. |
| `monitor` | A value for one monitor, overriding the global value. |

- `x-scopes` MUST NOT be empty. An option MAY omit `global` when it only exists per monitor.
- **Inheritance:** the effective value is the first one present in this order: monitor,
  global, set outside HyprConfig (below), `default` (or, with `x-defaultFromTarget`, whatever
  the target works out; §8).
- **Set outside HyprConfig.** Some targets can also be configured in files the app never reads,
  such as the user's own `hyprland.lua`. The core asks the running target which options are set
  there, and never reads those files to find out. When it cannot tell, `default` stands in as
  the effective value, and the UI does not present it as the value in use (ui-bridge.md §6.8).
  An option in a location that joins (§9.1) is never set outside: what other files have there comes
  next to it, not in its place.
- **Presence matters.** An override that equals the inherited value is still an override; the
  UI MUST show it as one. "Reset" at the monitor scope removes the override, so the value is
  inherited again.
- The catalog only says **whether** an option can vary per monitor. The storage binding (§9)
  says **how** the target stores that.
- The UI offers per-monitor editing only when the loaded schema has at least one option with
  `monitor` in `x-scopes`.

Targets also document options that ignore per-monitor overrides. Those options simply do not
list `monitor` in `x-scopes`.

A `workspace` scope is not part of format version 1: no version-1 target uses one (§17).

### Monitors that are not connected

Per-monitor values can exist for a monitor that is not connected right now: a per-monitor
file the module finds, or an override HyprConfig wrote earlier.

- They stay where they are. The core never deletes or moves them on its own.
- The UI lists such a monitor as "not connected" and lets the user view, edit and remove its
  overrides. It never hides them.
- A monitor name that fails the check in §13 (rule 3) is shown as unsupported, and its
  values are left alone.

---

## 8. Conditions and metadata

### Conditions: `x-when`

`x-when` says the option only has an effect when another option has a certain value. The
format is data with a fixed set of operators. There is no expression language.

```json
"x-when": { "option": "panel.enabled", "equals": true }
"x-when": { "option": "panel.position", "in": ["left", "right"] }
"x-when": { "option": "panel.mode", "notEquals": "hidden" }
"x-when": { "all": [ { "option": "a.b", "equals": true }, { "option": "c.d", "notEquals": 0 } ] }
"x-when": { "any": [ { "option": "a.b", "equals": true }, { "option": "c.d", "equals": true } ] }
```

- A leaf condition has `option` and exactly one of `equals`, `notEquals` or `in`.
- `in` is an array with at least one value and no duplicates (equality as in §5.2).
- Every value in `equals`, `notEquals` and `in` MUST have the referenced option's type (a
  whole number for `integer`, any finite number for `number`). When the referenced option
  has an `enum`, every value MUST be one of its `enum` values, spelled the same way.
- When the referenced option has `x-enumCaseInsensitive`, its effective value is compared as in
  §5.4, without regard to case. With `"equals": "Left"`, a `"left"` in the user's file makes the
  condition true, because the target reads it as `Left`.
- `all` and `any` each hold an array of at least one condition.
- `all` and `any` combine conditions. The condition tree is at most 3 levels deep: a lone
  leaf is 1 level, and each `all` or `any` adds one. An `all` that holds an `any` that holds
  leaves uses all 3 levels.
- The referenced option MUST exist in the same file and have `type` `boolean`, `integer`,
  `number` or `string` (not `x-anyType`). It MUST NOT use `x-defaultFromTarget`, because its
  effective value is unknown while it is unset. Conditions MUST NOT form cycles.
- Conditions are evaluated on the **effective** value (§7) in the scope being edited.
- A false condition **disables** the option. The next section says what that means.
- `x-whenHint` says in one plain sentence when the option has an effect, such as "Only used for a
  panel at the top or bottom." It is only allowed next to `x-when`. A schema SHOULD have it when the
  names of the other options are not enough to understand the condition. It never changes when the
  option is disabled.

### Hidden or disabled

This is the only place that decides when the UI hides an option and when it disables it.
In short: **version ranges and deprecation hide, conditions disable.**

| Reason | Effect |
|---|---|
| The detected version is outside the option's `x-since`/`x-until` (§11.2). | **Hidden.** The option does not exist in that version. |
| `"deprecated": true` and the user's files do not set the option. | **Hidden.** When the files set it, it is shown with its deprecation message. |
| `"x-advanced": true` | Hidden until the user chooses to show advanced options. |
| `x-when` is false. | **Disabled.** Shown greyed out, with a hint: its `x-whenHint`, or the option or options it depends on. |

- A disabled option keeps its value. The value is still validated, written as it is and
  preserved.
- When a disabled option has a value in the user's files, the UI says that it is set but has
  no effect while the condition is false.
- A section whose options are all hidden is not shown. A section whose shown options are all
  disabled MAY be collapsed, with the same hint.

### Metadata

| Keyword | Meaning |
|---|---|
| `x-apply` | `live`: the target picks up the change by itself. `reload`: the core asks the target to reload, through the module's fixed IPC call (never a command from the schema). `restart`: the target must be restarted; for Hyprland this means a new session. The UI tells the user which one applies. |
| `x-tryFirst` | A wrong value can leave the user without a picture, so a change is tried before it is saved: the target gets it without a file being written, and it goes away by itself unless the user keeps it (ui-bridge.md §8.4). Only for an option whose only scope is `global`, in a location that joins. |
| `x-keywords` | Extra English words for search. At most 16, each at most 32 characters. |
| `x-advanced` | Hidden unless the user chooses to show advanced options. |
| `x-sensitive` | API keys, locations and other personal data. The UI masks the value until the user reveals it. The core MUST NOT write it to logs, diagnostics or exports. Backups keep it, with the same file permissions as the original. |
| `x-executes` | The target runs this value as a command or a program. Read-only in format version 1 (§13, rule 4). Allowed at any nesting level, on strings, lists of strings and `x-anyType` values of those two (§5.7). |
| `x-defaultFromTarget` | The target works out the default at run time, for example from the user's XDG folders or locale. `default` is still required and valid, but it is only an example: the UI shows "set by the target, for example …" and never presents it as the effective value. Reset removes the key as usual. |
| `readOnly` | The UI shows the value but offers no way to change it. |
| `deprecated` | `true` when the target still reads the option but plans to drop it. Hidden unless the user's file sets it, as VS Code does (see "Hidden or disabled" above). |
| `x-deprecation` | `{ "message": "…", "replacement": "<option id>" }`. Both fields are optional; `message` is plain text (§10). Only allowed with `"deprecated": true`. |

---

## 9. The `storage` section: where options are stored

### 9.1 Locations

A **location** is a place the target's module knows how to read and write: a whole file, a part
of a file, or a set of files (one per monitor, for example).

- Locations are defined **by the module, in C++**, and documented in the module's own docs.
  Each has an id (§3), a file format (`json`, `toml` or `lua`), a scope (`global` or
  `monitor`) and a path root. A location of the `monitor` scope also says how it keeps the
  monitors apart:
  - `files`: each monitor has a file of its own, or a separate part of one, and the module
    picks it by the monitor's name.
  - `keys`: all monitors are in one file, in one tree of keys, and the path names the monitor
    with `{monitor}` (§9.2).
- The **path root** is an id (§3) that names the point in a file where the location's paths
  start. Locations whose paths start at the same point of the same file MUST have the same
  path root, even when their scopes differ, so the overlap rule (§9.2) sees all of them
  together. Locations with the same path root MUST have the same file format. Locations whose
  values can never meet, such as two different files or two separate parts of one file, have
  different path roots. Two locations of one file MUST either have the same path root or
  start at points where neither lies inside the other's tree. A location that would start
  inside another one's tree (for example one at the file root and one at its `panel` table)
  uses that location's path root instead, with longer paths. A location that shares its paths
  with no other location uses its own id as its path root. Module docs list every path root,
  and `files` or `keys` for every `monitor` location, so the schema checker (§17, item 6) can
  apply the same rules.
- A location **joins** when what is there comes on top of what the user's own files have, and never
  takes its place as a whole, such as the shortcuts of Hyprland. The module says which ones do. Only
  a location in a file that HyprConfig owns can join, with the `global` scope.
- **Schemas refer to locations only by id. A schema never contains a file path.** If schemas
  could hold paths, a bad schema could point the writer at `hyprland.lua`, at a file that
  `hyprland.lua` requires, or at `~/.bashrc`.
- The core MUST reject a schema that uses a location id its module does not define.

Non-normative examples of what module docs could define:

| Module | Location id | Format | Scope | Monitors in | Path root | Meaning |
|---|---|---|---|---|---|---|
| hyprland | `config` | lua | global | | `config` | The `hl.config` table in the generated `hyprconfig.lua` |
| hyprland | `calls` | lua | global | | `config` | The other calls in that file ([`hyprland-lists.md`](hyprland-lists.md)). It joins. |
| a shell | `main` | json | global | | `main` | The shell's main config file |
| a shell | `main_monitor` | json | monitor | `files` | `main_monitor` | The shell's per-monitor config files |
| a shell | `extras` | lua | global | | `extras` | A Lua file the shell reads |
| a shell | `extras_monitor` | lua | monitor | `keys` | `extras` | The same Lua file: per-monitor values in its `monitors` table |

### 9.2 Bindings

`storage.bindings` maps every option id to one entry per scope in the option's `x-scopes`.

```json
"bindings": {
  "panel.height": {
    "global":  { "location": "main", "path": ["panel", "size"] },
    "monitor": { "location": "main_monitor", "path": ["panel", "size"] }
  },
  "panel.accent": {
    "global": { "location": "main", "path": ["panel", "accentColor"] },
    "colorEncoding": "hex_argb"
  }
}
```

- Every option MUST have exactly one binding, with one entry for each of its scopes and no
  others. A binding for an id that is not in `options` is an error.
- `location` MUST be a location of the matching scope.
- `path` is an array of 1 to 16 key segments inside the location. Each segment starts with an
  ASCII letter or `_`, followed by ASCII letters, digits, `_` or `-`, at most 64 characters.
  (Lua refuses a file whose tables are nested almost 200 levels deep, so a path without a limit
  could give a file that does not load.)
- For `lua` locations, segments MUST also be valid Lua names and not Lua reserved words.
  The Lua writer then never has to quote a key it got from a schema.
- In a location that keeps its monitors in `keys` (§9.1), every binding path MUST contain the
  placeholder segment `{monitor}` exactly once. Without it, every monitor would write to the
  same key. No other path may contain it. It is how targets that keep overrides inside the
  same file (for example a `monitor.<name>` table) are described. The core replaces it with
  the monitor name, which MUST first pass the `monitor` format check. In Lua it is written as
  an escaped string key, never as a bare name.
- Paths never contain list indexes: a list is always read and written as one value.
- Among all the locations with the same path root (§9.1), no binding path may equal another,
  or be the start of another (for example `["panel"]` and `["panel", "height"]`). Otherwise
  two options would write over each other. For this check, `{monitor}` matches any one
  segment, since a monitor can have any name: with `extras` and `extras_monitor` from the
  table in §9.1, a global binding at `["monitors"]` or `["monitors", "default"]` overlaps a
  monitor binding at `["monitors", "{monitor}", "gaps"]`.
- The table that holds `{monitor}` holds only monitors, because the module finds per-monitor
  values by listing its keys (§7). So when one path has `{monitor}` at some position and
  another path with the same path root has a literal segment at that position, with the
  segments before it equal, the two overlap, whatever follows: `["monitors", "default", "x"]`
  overlaps `["monitors", "{monitor}", "gaps"]`. Two monitor bindings that share the
  placeholder and differ after it (`[…, "{monitor}", "gaps"]` and
  `[…, "{monitor}", "position"]`) do not overlap.
- The core MUST reject a schema that breaks either overlap rule.

### 9.3 Color encodings

Inside HyprConfig, colors are always `#RRGGBBAA`. `colorEncoding` says how the target stores
them. It applies to every `format: color` string inside the option's value, including colors
inside lists and groups.

| `colorEncoding` | Stored form | Notes |
|---|---|---|
| `hex_rgba` (default) | `#RRGGBBAA` | |
| `hex_argb` | `#AARRGGBB` | The form Qt uses. |
| `hex_rgb` | `#RRGGBB` | Only for options with `"x-alpha": false`. |
| `hypr_rgba` | `rgba(RRGGBBAA)` | Hyprland color strings. |

- `colorEncoding` is only allowed on an option whose value holds at least one `format: color`
  string, after `$ref` is resolved.
- `hex_rgb` is only allowed when every color inside the option's value has `"x-alpha": false`.

The conversion code lives in the core. Adding an encoding is a change to this contract.

---

## 10. Text and translation

### Text fields

`title`, `description`, `x-enumLabels`, `x-enumDescriptions`, `x-keywords`, group and section
titles and descriptions, `x-whenHint`, `x-deprecation.message` and migration `note` are all **plain
text in English**.

- The UI MUST render them as plain text (`Text.PlainText` in QML). This rule matters:
  Qt's default `AutoText` renders text that looks like HTML, and an `<img src="https://…">`
  in a description would make the app load something from the network.
- Control characters (§2): titles, labels (`x-enumLabels`) and keywords MUST NOT contain any.
  Descriptions (`description`, `x-enumDescriptions`), `x-whenHint`, `x-deprecation.message`,
  migration notes and `$comment` MAY contain newline (U+000A) and no other control character.
- No markup and no links. These texts, `$comment` and every string in a translation file
  MUST NOT contain:
  - `://` right after one or more ASCII letters (a URL scheme, such as `https://`);
  - `www.` at the start of the text or right after a character that is not an ASCII letter
    or digit (so `www.example` is caught, and a word that only ends in `www` is not);
  - `<` followed by an ASCII letter, `/`, `!` or `?` (the start of an HTML or XML tag, a
    comment or a processing instruction). A `<` followed by anything else, as in `a < b`, is
    allowed;
  - the bidirectional controls U+202A to U+202E and U+2066 to U+2069, which can make a text
    read differently from what it holds.

  Option values and defaults are not structure, so this check does not apply to them (§13,
  rule 2).
- Lengths: titles and labels at most 80 characters; descriptions, `x-whenHint`,
  `x-deprecation.message`, notes and `$comment` at most 1000.

### Displayed values

The plain-text rule also covers **every value the UI displays**, not only schema texts:
values read from the user's files, defaults, enum values, map keys, list item labels and
monitor names. Real defaults contain markup (a Caelestia battery warning message has
`<b>now</b>`), and a value is shown as exactly those characters, never rendered.

### Translation keys

Translation keys are **derived from ids**, so no schema needs an extra field. A key is a
location in the file, then `:`, then the field:

| Text | Key |
|---|---|
| Target title | `target:title` |
| Page title / description | `group/<pageId>:title`, `group/<pageId>:description` |
| Section title / description | `group/<pageId>/<sectionId>:title`, `…:description` |
| Option title / description | `<optionId>:title`, `<optionId>:description` |
| Option search words | `<optionId>:keywords` |
| Enum value label / description | `<optionId>:enum.<value>`, `<optionId>:enumDescription.<value>` |
| Hint for `x-when` | `<optionId>:whenHint` |
| Deprecation message | `<optionId>:deprecation` |
| Nested field | `<optionId>` + one step per level, then the field: `/items`, `/properties/<name>`, `/additionalProperties`. Example: `idle.steps/items/properties/seconds:title` |
| `$defs` entry | `$defs/<name>` + the same steps. |
| Migration note | `migration/<migrationId>:note` |

`<value>` is the enum value written as text (`top`, `2`).

The part before the first `:` never contains `:`, since ids, property names (§5.5) and
`$defs` names cannot. A key is therefore split at its first `:`.

**Keys under `$ref`.** A node with `$ref`, at the root of an option or below it, has its own
keys only for the text it sets next to `$ref` (`title`, `description`). Text it does not set,
and all text inside the definition it points to, uses the `$defs/<name>` keys. In the full
example (§14), `panel.border` sets its title, so it uses `panel.border:title`. The title of
its `colors` field uses `$defs/gradient/properties/colors:title`, and a key such as
`panel.border/properties/colors:title` matches nothing.

### Translation files

`schemas/<target>/i18n/<locale>.json`, where `<locale>` is a name like `pt_BR` or `de`. It
MUST match `[a-z]{2,3}(_[A-Z]{2})?`: a language code, then optionally `_` and a region code.
The file's `locale` field MUST equal `<locale>`.

```json
{
  "hyprconfigTranslation": 1,
  "locale": "pt_BR",
  "strings": {
    "group/panel:title": "Painel",
    "panel.height:title": "Altura do painel",
    "panel.position:enum.top": "Em cima",
    "panel.height:keywords": ["tamanho", "espessura"]
  }
}
```

- One file per target and locale, shared by all version ranges. Ids are stable (§3), so a
  translation keeps working across target versions.
- Values are plain text with the same rules and limits as above. `:keywords` keys take an
  array of strings; every other key takes a string.
- A missing key falls back to the English text in the schema. A key that matches nothing is
  ignored and reported as a warning; CI SHOULD warn about it. This includes a key whose part
  after `:` is not one this contract lists, such as `panel.height:tooltip`. Its value MUST
  still follow the rules above: those of its field, and those of descriptions for a field this
  contract does not list.
- Translation files hold text only. Anything else in them makes the file invalid.

---

## 11. Versions and migrations

### 11.1 Version ranges and choosing a file

- `versions.min` is inclusive and required. `versions.max` is exclusive, and `null` means
  "no upper bound yet".
- Versions are `MAJOR.MINOR.PATCH`, digits only, compared number by number. Each part is `0`
  or a number with no leading zero (`1.02.0` is not valid), at most 2^32 − 1 (4294967295).
  This holds for every version in a schema: `versions`, `x-since`, `x-until` and migration
  `in`. The module turns what it detects (for example a package version with a release
  suffix) into this form before matching.
- When `versions.max` is not `null`, it MUST be greater than `versions.min`.
- Ranges of files of the same target MUST NOT overlap. CI checks this.

The core reports one of three states for the detected version:

| State | When | Behavior |
|---|---|---|
| `exact` | A file's range contains the version. | Normal. |
| `untested` | The version is newer than every range, or falls in a gap. The newest file whose `min` is at most the version is used. | The UI warns, and saving needs one explicit confirmation per detected version. |
| `unsupported` | The version is older than every range, or could not be detected. | No schema is loaded. The UI explains why and changes nothing. |

### 11.2 Options added or removed inside a range

A range can span several target releases. When an option appears or disappears inside the
range:

- `x-since`: the first version that has the option. The UI hides the option on older versions
  (§8, "Hidden or disabled").
- `x-until`: the first version that no longer has it. The UI hides it from that version on,
  and a `remove` migration (§11.3) tells the user about the leftover key.
- Both MUST lie inside the file's range: `x-since` at least `min` and less than `max`;
  `x-until` greater than `min` and at most `max`. When `max` is `null`, only the limits on
  `min` apply. When an option has both, `x-since` MUST be less than `x-until`.

The UI MAY mark options whose `x-since` is recent as "new".

### 11.3 Migrations

Migrations describe how the target's **stored** keys changed, so the app can offer to update the
user's files. They live in `storage.migrations`, an ordered array.

```json
"migrations": [
  {
    "id": "panel_size_renamed",
    "in": "1.4.0",
    "op": "rename",
    "from": { "location": "main", "path": ["panel", "size"] },
    "to":   { "location": "main", "path": ["panel", "height"] }
  },
  {
    "id": "token_moved",
    "in": "1.5.0",
    "op": "rename",
    "from": { "location": "main", "path": ["weather", "token"] },
    "to":   { "location": "secrets", "path": ["weather", "token"] },
    "note": "The token now lives in a separate file."
  },
  {
    "id": "legacy_mode_removed",
    "in": "1.6.0",
    "op": "remove",
    "at": { "location": "main", "path": ["panel", "legacyMode"] }
  },
  {
    "id": "timeout_now_in_ms",
    "in": "1.6.5",
    "op": "rename",
    "from": { "location": "main", "path": ["idle", "timeout"] },
    "to":   { "location": "main", "path": ["idle", "timeoutMs"] },
    "convert": { "name": "scale", "factor": 1000 }
  },
  {
    "id": "follow_became_mode",
    "in": "1.7.0",
    "op": "retype",
    "at": { "location": "main", "path": ["pointer", "follow"] },
    "convert": { "name": "bool_to_int" }
  },
  {
    "id": "style_values_renamed",
    "in": "1.8.0",
    "op": "rename_value",
    "at": { "location": "main", "path": ["panel", "style"] },
    "values": { "flat": "plain", "round": "rounded" }
  }
]
```

| `op` | Fields | Applies when | Effect |
|---|---|---|---|
| `rename` | `from`, `to`, optional `convert` | `from` exists and the value can move (below) | Moves the value, also across locations, converting it on the way when `convert` is given. |
| `remove` | `at` | `at` exists | Reports a key the target no longer reads. |
| `retype` | `at`, `convert` | the value at `at` has the converter's input type and can be converted (below) | Converts the value in place. |
| `rename_value` | `at`, `values` | the value at `at` is a key of `values` | Replaces the old enum value with the new one. |

Converters for `retype`, a closed list implemented in the core:

| `convert.name` | Input → output | Allowed in |
|---|---|---|
| `bool_to_int` | `false` → `0`, `true` → `1` | `retype`, `rename` |
| `int_to_bool` | `0` → `false`, anything else → `true` | `retype`, `rename` |
| `wrap_in_list` | a scalar `x` → `[x]` | `retype`, `rename` |
| `scale` | number × `convert.factor` (a finite number); rounded when the option is an `integer` | `rename` only |

`scale` keeps the type, so applying it in place could multiply the same value twice. Tied to
a `rename`, it runs once: after the first run, the old key is gone.

Rules:

- Every migration has a unique `id` (§3), an `in` version (the first target version that reads
  the new form) and an `op`. `note` is optional plain text.
- Paths in `from`, `to` and `at` follow the path rules of §9.2, but MUST NOT contain
  `{monitor}` in format version 1. For the same reason, their locations MUST NOT be ones that
  keep their monitors in `keys` (§9.1).
- In a `rename`, the locations of `from` and `to` MUST have the same scope: between a global
  value and a per-monitor one, nothing says which monitor is meant. Between two `monitor`
  locations, each monitor's value stays with that monitor.
- In a `rename`, `from` and `to` MUST NOT overlap (§9.2). With `["panel"]` and
  `["panel", "height"]`, or with two equal paths, `from` would still exist afterwards, and the
  migration would apply again.
- In `rename_value`, `values` is an object whose keys and values are strings. Every new value
  MUST be a valid string value (§5.2), since it is written to the user's file. The same schema
  file MUST store an option there: a binding entry, of any scope, with the same path root and
  path as `at`. That option MUST have a string `enum`, and every new value MUST be one of its
  `enum` values. So a `rename_value` never writes the schema's own text to a key that no option
  describes, such as the old key of a command that an older version still runs. Other files of
  the target do not count here: an older file can still list the old values.
- **Migrations never run on their own.** The core finds the migrations that apply to the user's
  files and the UI shows them, with notes. Only after the user confirms does the core make a
  backup and apply them.
- Order: sorted by `in`, then by their order in the file. The core collects, from every file
  of the target, the migrations whose `in` is at most the detected version, so a user who
  skips several releases still gets all of them.
- Migrations are idempotent: each one checks its own "applies when" condition, so running
  them twice changes nothing. For this to hold, a `rename_value` map MUST NOT use a value as
  both an old and a new value (no chains such as `a → b`, `b → c`).
- **Conflicts:** if `rename` finds a value at both `from` and `to`, the value at `to` wins.
  The old one is kept and reported, and the user decides.
- **A value that cannot move.** A `rename` does not apply, and the old key stays, when the file
  has something other than an object where the path of `to` goes through. Writing there would drop
  it.
- **A value that cannot be converted.** A migration with `convert` does not apply, and the old
  value stays, when the converter does not take the value, when the result is a number that JSON
  cannot hold exactly (§5.2) or that is so small that it would become 0, or when the result is not
  valid for the option at the new key (§12, rule 5). The same schema file MUST store an option there,
  at `to` in a `rename` and at `at` in a `retype`: a binding entry as for `rename_value` above.
  Without one, nothing would say what is valid.
- **A key still in use.** A migration does not apply, and the value stays, where the installed
  version still uses the old key (`from` or `at`). That is so when the schema file for the detected
  version (§11.1) has an option, that version has it too (§11.2), and one of these is true:
  - the option is stored at that same key, and the value there is valid for it (§12, rule 5);
  - the old key is inside the option: it is a field of a group or an entry of a map, and the value
    there is valid for that field or entry;
  - the option is stored inside the old key, for any monitor, and the file has a valid value for it.

  A list, group or map counts as valid here as soon as a part of it is: one item, field or entry.
  One bad item does not make the rest of a list unused.

  Otherwise a key that comes back in a later version would be offered for removal, two migrations
  that undo each other would take turns forever, and removing an old switch `panel` would delete the
  table `panel` that replaced it.
  - An option or a field with `"deprecated": true` does not count. The target still reads it, but its
    value should move to the replacement.
- **A key that another migration still needs.** A migration does not apply to a file while another
  one that applies to it, and is not a `remove`, has its old key (`from` or `at`) inside the old key
  of the first. For a `remove`, a migration at the very same key counts too. The other one goes
  first, whatever the order above, and then the first is checked again.

  Otherwise removing an old switch `panel` would also delete the `panel.height` that a later `rename`
  moves to `panel.size`, even when the user accepts both.
- Two files of a target can have the same migration, with the same `id`. The user sees it once: the
  first one that applies, in the order above.
- `remove` never deletes on its own. The UI shows the key as unused and offers to delete it.
- **Migrations leave commands alone.** A migration MUST be a `remove` when the path in any of
  its `from`, `to` or `at` overlaps any binding path, global or per-monitor, of an option whose
  schema has `x-executes` or `format: command` anywhere, after `$ref` is resolved. Overlap is as in
  §9.2: the same path root, with `{monitor}` matching as described there. The versions in `in` make
  no difference.
  - Why: commands are read-only in format version 1 (§13, rule 4). Converting one could change
    what it runs. Even a plain `rename` to one could carry text from the schema into it: a value
    that a `rename_value` wrote at the old key, or one that the user picked from the `enum` of an
    option stored there.
  - A command that the user chose (§5.3) is confirmed for the option it is in (bridge contract §8.5).
    In another one, the core would refuse to write it, and a migration asks nothing.
  - When a target moves a command to another key, the schema describes the old key with a
    `remove`, and its `note` says where the command goes now. The user copies it by hand
    before deleting the old key.
- The rule above is about **all the files of a target together**, because the core runs
  migrations from every one of them: a migration of one file MUST respect the commands of all.
  CI checks this. The core checks each file when it loads it, and all of them together before it
  offers any migration. When the files break the rule together, or when one of them cannot be
  loaded, the core offers no migrations and says why.

---

## 12. Writing rules

These rules bind the core and every module.

They apply in two ways:

- **Files the target owns** (a shell's config files): the module reads them, changes only
  the keys the user changed, and writes them back.
- **Files HyprConfig owns** (the generated `~/.config/hypr/hyprconfig.lua`): the module keeps
  the user's changes in its own state and regenerates the whole file from it. It never parses
  Lua, and it never reads or writes the user's `hyprland.lua` (`CLAUDE.md`). Rules 3 and 6
  do not apply to these files, because nothing in them comes from anywhere else.

1. **Only changes are written.** The app writes an option only when the user set it. The
   `default` of any other option is never written to a target's file.

   A group, list or map counts as one value. When the user edits a part of one that is not set in
   the scope, the edit starts from what the scope inherits (§7), and the whole value is written:
   the part the user changed, and the inherited values of the others, which can be defaults. The
   core refuses the edit when that would write a command (§13, rule 4).

   That value holds only fields the schema knows, because an unknown one could be a command, and
   it must be valid as a whole: if an inherited part is not, the edit is refused. When nothing is
   inherited (`x-defaultFromTarget`), only the whole value can be set.
2. **Reset removes.** Resetting an option deletes its key (global scope) or its override
   (narrower scope). What applies then follows §7, so it is not always the `default`. A parent
   object left empty by a reset MAY be removed, only if its path is part of a binding.
3. **Unknown content is preserved.** Keys the schema does not describe stay as they are.
   Unknown fields inside groups, including groups inside lists, are kept. To keep them in
   lists, the core matches each item it writes with the item it read **by original
   position**: it remembers where each item came from and follows the moves the user makes in
   the UI. An item keeps its unknown fields when the user moves it or edits any of its fields,
   the `x-itemKey` field included. New items have no unknown fields, and a removed item takes
   its own with it. `x-itemKey` plays no part in this (§5.5).
4. **Lists are written whole.** Changing one item writes the full list, in order. Any
   `x-executes` field inside it is copied exactly as it was read (§13, rule 4).
5. **Validate before writing.** Every value is validated against its option definition. An
   invalid value is not written; the core reports the error to the UI as a value, never as
   an exception.
6. **Invalid values in the user's files are left alone.** A value that does not match the
   schema is shown as invalid and preserved. It is never "fixed" silently; the UI offers to
   reset it.
7. **Backups:** every save makes a timestamped backup first, and the UI offers undo
   (`CLAUDE.md`).
8. **Files changed outside HyprConfig are never overwritten blindly.** Targets can write their
   own files while HyprConfig has them open (Caelestia watches `shell.json` and writes it
   back), and users edit them by hand. A backup does not protect against this: the other
   program's change would still be lost from the live file. So:
   - When the core reads a file, it remembers what it read (for example size, modification
     time and a hash of the content).
   - It watches the files it has open. When one changes and the user has no unsaved edits in
     it, the core reloads it and the UI shows the new values.
   - Right before every save, the core checks the file again. If it changed, the core does
     not write. It reloads the file, puts the user's unsaved edits back on top of the new
     content, and the UI says that another program changed the file. When the other program
     changed an option that the user also edited, the UI shows both values and the user picks
     one. Nothing is written until the user saves again.
   - For files HyprConfig owns, the core keeps its own state and does not merge. If the file is
     not the one that the state remembers (module contract,
     [`module-interface.md`](module-interface.md), §4), the UI warns before saving, and the
     backup keeps the changed version.
9. **In a location that joins** (§9.1), the module writes each item of a list in its own way. For it,
   a field that an item does not have counts as its `default`, when it has one that holds no command
   (§13, rule 4), and a field that does not count (§5.5) is as if it were not there. The core hands the
   values over like this. In the app's own state, the items stay as the user left them.

---

## 13. Security rules

These rules come on top of the security rules in `CLAUDE.md`. Reviewers MUST check them on
every PR that touches `schemas/` or this contract.

1. **Closed format.** Any field, keyword, format, unit, scope, location id, color encoding,
   converter or operator not listed here makes the file invalid. The core rejects the whole
   file; it never skips the unknown part.
2. **Nothing executable in the structure.** No code, commands, templates, expressions,
   regular expressions or URLs in the schema's structure: keywords, ids, location ids, path
   segments, texts (§10), `$comment`, or translation files. §10 lists the exact checks for
   texts. Option values and defaults are different. They are the target's data and MAY hold
   what the target accepts, such as a command (`x-executes`), a regular expression
   (`format: regex`) or a path (`format: path`, including target-specific forms such as
   `root:/assets/…`). HyprConfig never runs, compiles, opens or loads them (rule 8). A default is
   shown, and written only as part of an option the user edits (§12, rule 1). The default of a
   command is never written (rule 4).
3. **No paths in the structure.** Files are reached through module-defined location ids
   (§9.1). A monitor name used to build a file path MUST match: ASCII letters, digits, `_`,
   `-` and `.`, 1 to 64 characters, and not `.` or `..`. If a name fails, per-monitor
   overrides are not offered for that monitor, and existing ones are left alone (§7).
4. **Commands are read-only in format version 1.** The rule applies **per field**: every
   value whose schema has `"x-executes": true`, at any nesting level, is a command field.
   - The UI shows its current value and a note that it can only be changed by editing the
     target's file. Other fields next to it, in the same group or list item, stay editable when
     the option is set in that scope, or when the inherited value holds no command (ui-bridge
     §6.6).
   - The core MUST NOT write, reset, move or convert a command field, apart from deleting one
     with a `remove` migration the user confirmed (§11.3). It never fills one from a `default`.
   - When the core rewrites a value that contains command fields (for example a list whose
     items each hold a command, which is written whole under §12, rule 4), it MUST copy each
     command field **byte for byte** from what it read: the same JSON type, the same UTF-8
     bytes in every string, the same items in the same order. Only the file format's own
     escaping MAY differ (`\u00e9` written back as `é`), since the target decodes both to the
     same bytes. A command field the file does not set stays unset. A command field that does
     not match the schema is copied too (§12, rule 6).
   - In a list or map whose items contain a command field, the UI offers no way to add,
     remove or reorder items or entries, and no way to reset an option that contains a
     command field. Those actions would create, delete or move commands; they come with
     editable commands (§17). The UI explains this on screen, next to the list or option,
     instead of only disabling the controls.
   - A value that the target pastes into code without escaping it counts as a command. The
     schema either marks it `x-executes`, or allows only `boolean`, `integer` and `number`
     there, which cannot carry code (§5.8).
   - The core never runs command fields.
   - Making them editable needs a new contract version, approved by both maintainers.
   - All of this is about the commands in a target's own files. One that the user chooses in
     HyprConfig is `format: command` (§5.3), and it is no command field. Its option is edited like any
     other, but nothing of it is written without a yes (bridge contract §8.5).
5. **Lua output.** For `lua` locations, keys come only from validated path segments
   (§9.2). Strings, placeholder names and map keys go through the core's single escaping
   function; map keys are always written as escaped string keys (`["general:gaps_in"] = …`),
   never as bare names. Composite values become Lua tables made only of the scalar types
   listed in §5.2. This matches security rule 2 in `CLAUDE.md`.
6. **Plain text only** in every text field and every displayed value (§10).
7. **No network.** No remote `$ref`, no URLs in the structure, no downloads. Schemas and
   translations ship with the app.
8. **Values are never loaded.** HyprConfig stores and shows values as text. It never opens,
   resolves, loads or previews a `path` or `icon-name` value, never compiles or matches a
   `regex` value, never runs a command field, and never passes any value to something that
   accepts a URL (in QML, an `Image` source, for example). A value such as `https://…` can
   therefore never turn into a network request.
9. **Sensitive values** never reach logs, diagnostics or exports (§8).
10. **Limits** (below) are checked before anything else, so a huge or deeply nested file
    cannot exhaust memory.

### Limits

| Item | Limit |
|---|---|
| Schema file size | 2 MiB |
| Translation file size | 1 MiB |
| JSON nesting depth in a schema file | 32. Every object and array on the path from the root counts one level; the root object is level 1. |
| Lists, groups and maps inside one another | 3 levels, counted after `$ref` is resolved (§5.5) |
| Options per file | 5000 |
| Segments in a path | 16 |
| Values in an `enum` | 256 |
| `maxItems`, `maxProperties` | at most 1000 |
| Strings in values | 4096 characters (`maxLength` can only lower it). All lengths are in code points (§2). |
| Titles and labels | 80 characters |
| Descriptions, notes and `$comment` | 1000 characters |
| `x-keywords` | 16 words of up to 32 characters |
| `x-when` nesting | 3 levels: the depth of the condition tree, a lone leaf being 1 (§8) |

---

## 14. Full example

A complete, generic file. The target, ids and keys are made up.

```json
{
  "hyprconfigSchema": 1,
  "target": "example_shell",
  "title": "Example Shell",
  "versions": { "min": "1.0.0", "max": "2.0.0" },

  "$defs": {
    "gradient": {
      "type": "object",
      "properties": {
        "colors": {
          "type": "array",
          "title": "Colors",
          "items": { "type": "string", "format": "color" },
          "minItems": 1,
          "maxItems": 10,
          "x-ordered": true
        },
        "angle": { "type": "integer", "title": "Angle", "minimum": 0, "maximum": 360, "x-unit": "degrees" }
      },
      "x-order": ["colors", "angle"],
      "required": ["colors"]
    }
  },

  "groups": [
    {
      "id": "panel",
      "title": "Panel",
      "sections": [
        { "id": "layout", "title": "Layout", "options": ["panel.enabled", "panel.position", "panel.height", "panel.hidden_items"] },
        { "id": "look", "title": "Look", "options": ["panel.accent", "panel.border"] }
      ]
    },
    {
      "id": "system",
      "title": "System",
      "sections": [
        { "id": "idle", "title": "Idle", "options": ["idle.steps", "idle.lock_command"] },
        { "id": "game_mode", "title": "Game mode", "options": ["game_mode.options"] },
        { "id": "weather", "title": "Weather", "options": ["weather.token"] }
      ]
    }
  ],

  "options": {
    "panel.enabled": {
      "type": "boolean",
      "default": true,
      "title": "Show the panel",
      "x-scopes": ["global", "monitor"]
    },
    "panel.position": {
      "type": "string",
      "enum": ["top", "bottom", "left", "right"],
      "x-enumLabels": ["Top", "Bottom", "Left", "Right"],
      "default": "top",
      "title": "Position",
      "x-scopes": ["global", "monitor"],
      "x-apply": "restart",
      "x-when": { "option": "panel.enabled", "equals": true }
    },
    "panel.height": {
      "type": "integer",
      "minimum": 16,
      "maximum": 96,
      "default": 32,
      "title": "Height",
      "x-unit": "px",
      "x-step": 2,
      "x-scopes": ["global", "monitor"],
      "x-keywords": ["size", "thickness"],
      "x-when": { "option": "panel.enabled", "equals": true }
    },
    "panel.hidden_items": {
      "type": "array",
      "items": { "type": "string", "format": "identifier", "maxLength": 64 },
      "maxItems": 100,
      "uniqueItems": true,
      "default": [],
      "title": "Hidden items",
      "x-since": "1.2.0"
    },
    "panel.accent": {
      "type": "string",
      "format": "color",
      "x-alpha": false,
      "default": "#3366FF",
      "title": "Accent color"
    },
    "panel.border": {
      "$ref": "#/$defs/gradient",
      "title": "Border",
      "default": { "colors": ["#33CCFFEE", "#00FF99EE"], "angle": 45 }
    },
    "idle.steps": {
      "type": "array",
      "title": "Idle steps",
      "maxItems": 10,
      "x-itemKey": "name",
      "items": {
        "type": "object",
        "properties": {
          "name": { "type": "string", "format": "identifier", "maxLength": 32, "title": "Name" },
          "seconds": { "type": "integer", "minimum": 1, "maximum": 86400, "title": "After", "x-unit": "s" },
          "enabled": { "type": "boolean", "default": true, "title": "Enabled" },
          "action": {
            "x-anyType": ["string", "array-of-string"],
            "maxLength": 256,
            "maxItems": 32,
            "title": "Action",
            "x-executes": true
          }
        },
        "x-order": ["name", "seconds", "enabled", "action"],
        "required": ["name", "seconds"]
      },
      "default": [ { "name": "dim", "seconds": 120, "enabled": true, "action": "example-dim" } ]
    },
    "game_mode.options": {
      "type": "object",
      "propertyNames": { "format": "hyprland-option" },
      "additionalProperties": { "x-anyType": ["integer", "number", "boolean"], "title": "Value" },
      "maxProperties": 100,
      "default": { "animations:enabled": 0, "general:gaps_in": 0 },
      "title": "Hyprland options in game mode"
    },
    "idle.lock_command": {
      "type": "array",
      "items": { "type": "string", "maxLength": 256 },
      "maxItems": 32,
      "default": ["example-lock"],
      "title": "Lock command",
      "description": "Program the shell runs to lock the screen.",
      "x-executes": true
    },
    "weather.token": {
      "type": "string",
      "maxLength": 256,
      "default": "",
      "title": "Weather service token",
      "x-sensitive": true,
      "x-advanced": true
    }
  },

  "storage": {
    "bindings": {
      "panel.enabled": {
        "global": { "location": "main", "path": ["panel", "enabled"] },
        "monitor": { "location": "main_monitor", "path": ["panel", "enabled"] }
      },
      "panel.position": {
        "global": { "location": "main", "path": ["panel", "position"] },
        "monitor": { "location": "main_monitor", "path": ["panel", "position"] }
      },
      "panel.height": {
        "global": { "location": "main", "path": ["panel", "height"] },
        "monitor": { "location": "main_monitor", "path": ["panel", "height"] }
      },
      "panel.hidden_items": { "global": { "location": "main", "path": ["panel", "hiddenItems"] } },
      "panel.accent": {
        "global": { "location": "main", "path": ["panel", "accent"] },
        "colorEncoding": "hex_rgb"
      },
      "panel.border": {
        "global": { "location": "main", "path": ["panel", "border"] },
        "colorEncoding": "hex_argb"
      },
      "idle.steps": { "global": { "location": "main", "path": ["idle", "steps"] } },
      "idle.lock_command": { "global": { "location": "main", "path": ["idle", "lockCommand"] } },
      "game_mode.options": { "global": { "location": "main", "path": ["gameMode", "options"] } },
      "weather.token": { "global": { "location": "secrets", "path": ["weather", "token"] } }
    },
    "migrations": [
      {
        "id": "panel_size_renamed",
        "in": "1.4.0",
        "op": "rename",
        "from": { "location": "main", "path": ["panel", "size"] },
        "to": { "location": "main", "path": ["panel", "height"] }
      },
      {
        "id": "panel_size_renamed_monitor",
        "in": "1.4.0",
        "op": "rename",
        "from": { "location": "main_monitor", "path": ["panel", "size"] },
        "to": { "location": "main_monitor", "path": ["panel", "height"] }
      }
    ]
  }
}
```

---

## 15. Changes from the draft in `schemas/README.md`

| Draft | This contract |
|---|---|
| `bool`, `int`, `float`, `string` | JSON Schema `boolean`, `integer`, `number`, `string` |
| `color` | `"type": "string", "format": "color"` |
| `enum` with `values` | JSON Schema `enum` plus `x-enumLabels` |
| no lists or objects | lists, groups and maps (§5.5) |
| `key` (the stored path) | option id (§3) plus a binding in `storage` (§9) |
| `label` | JSON Schema `title` |
| `groups` holding options | `groups` holding ordered option ids, in pages and sections (§6) |
| `versions` | unchanged, now with exact matching rules (§11.1) |

---

## 16. Research behind the decisions

This contract was designed from public sources only, read on 2026-12-17:

- **Hyprland 0.56.2.** Option registry in
  [`src/config/values/`](https://github.com/hyprwm/Hyprland/tree/v0.56.2/src/config/values)
  and Lua types in [`src/config/lua/types/`](https://github.com/hyprwm/Hyprland/tree/v0.56.2/src/config/lua/types)
  (tag `v0.56.2`, commit `efb509937800`). Options carry a type, default, min/max, named
  integer choices and the parts of the compositor to refresh. Value types are bool, int,
  float, string, color, gradient (`colors` + `angle`), CSS gap (`top/right/bottom/left`),
  vec2 and font weight. The 353 option names in
  [`ConfigValues.cpp`](https://github.com/hyprwm/Hyprland/blob/v0.56.2/src/config/values/ConfigValues.cpp)
  have 1 to 3 parts separated by `:`, at most 49 characters, only lowercase letters, digits,
  `_`, `.` and `-`; 15 of them use `.` or `-` (`general:col.active_border`,
  `input:touchpad:tap-to-click`). The [wiki for 0.56](https://wiki.hypr.land/0.56.0/Configuring/Start/)
  documents the `hl.config` tables, workspace rules and monitor rules, and the
  [Lua announcement](https://hypr.land/news/26_lua/) the end of hyprlang.
- **Caelestia.** [README](https://github.com/caelestia-dots/shell/blob/39fab9b5c7d8/README.md#configuring)
  (commit `39fab9b5c7d8`): a JSON file where omitted options use their defaults (the docs ask
  users to add only what they change), per-monitor files that override it, a documented list
  of options that ignore those overrides, and a separate advanced tokens file. Its source at
  the same commit, under [`plugin/src/Caelestia/`](https://github.com/caelestia-dots/shell/tree/39fab9b5c7d8/plugin/src/Caelestia),
  shows: commands inside lists of groups (`launcher.actions[].command`,
  `utilities.vpn.provider[].connectCmd`, `general.idle.timeouts[].idleAction`); values that
  are a string or a list of strings (`unionTypes<QString, QStringList>`); a map keyed by
  Hyprland option names (`utilities.gameMode.options`); an ordered bar list with `spacer`
  twice; regex-valued fields (`IconRule` in `Config/common.hpp`); paths with its own `root:/`
  prefix (`Config/userpaths.hpp`); enums read without regard to case (`EnumCodec::decode` in
  `Settings/codecs.cpp`); and a file watcher that writes `shell.json` back
  (`Settings/settingsfile.hpp`).
- **Noctalia.** [`widget_schema.h`](https://github.com/noctalia-dev/noctalia/blob/eb5fdb2fbfef/src/config/schema/widget_schema.h)
  and [`config_migrations.cpp`](https://github.com/noctalia-dev/noctalia/blob/eb5fdb2fbfef/src/config/config_migrations.cpp)
  (commit `eb5fdb2fbfef`): TOML config, a schema that describes what a setting is apart from
  how it is shown, ranges with a GUI step, per-monitor tables, "an override equal to the
  default is still an override", and 20 numbered migrations (renames, moves, value renames,
  type changes, removals, conflicts).
- **DankMaterialShell** (repository now at `duxlabs-dev/dux-shell`). [`SettingsSpec.js`](https://github.com/duxlabs-dev/dux-shell/blob/ca32d36cd711/quickshell/Common/settings/SettingsSpec.js)
  and [`SettingsStore.js`](https://github.com/duxlabs-dev/dux-shell/blob/ca32d36cd711/quickshell/Common/settings/SettingsStore.js)
  (commit `ca32d36cd711`): JSON with a `configVersion` and migrations. Since version 14 it
  stores only changed values, it moved sensitive data into a separate file, change effects
  are named from a fixed list, and a Hyprland option changed from bool to modes 0–2.
- **illogical-impulse (end-4).** [`Config.qml`](https://github.com/end-4/dots-hyprland/blob/cbd6bd02f805/dots/.config/quickshell/ii/modules/common/Config.qml)
  (commit `cbd6bd02f805`): the whole config object is written back to one JSON file, allowed
  values are only listed in code comments, choices are stored as integers, there are lists of
  objects, and the terminal is a command string.
- **JSON Schema 2020-12.** [Core](https://json-schema.org/draft/2020-12/json-schema-core) and
  [validation](https://json-schema.org/draft/2020-12/json-schema-validation): unknown keywords
  are treated as annotations, `format` is an annotation by default, and implementations are
  not expected to fetch remote `$ref`s.
- **VS Code settings.** [`contributes.configuration`](https://code.visualstudio.com/api/references/contribution-points#contributes.configuration):
  the same approach of JSON Schema plus settings metadata (`scope`, `enumItemLabels`,
  `enumDescriptions`, `deprecationMessage`, `order`).

What the research changed compared to the first draft:

- Every target keeps options differently (JSON, TOML, Lua; one file or several; overrides in
  separate files or inside the same file). Hence the `storage` section and location ids.
- Most targets store only what changed. Hence "reset removes" and "defaults are never
  written" for an option the user did not change, which is also a safety property: a bad default
  in a schema does not reach a file on its own.
- All five use composite values. Hence lists, groups and maps in format version 1.
- Three of the shells rename, move and retype keys between releases, and handle conflicts.
  Hence migrations as data, always confirmed by the user.
- Several values are commands the target runs, and some are secrets. Hence `x-executes`
  (read-only for now) and `x-sensitive`.

---

## 17. Open questions and follow-ups

These are not decided by this contract:

1. **Workspace scope.** Not in format version 1: no version-1 target uses one (Caelestia has
   only global and per-monitor values, and Hyprland workspace rules belong to item 5). If a
   later version adds it, the module declares the precedence between monitor and workspace
   values, and the UI offers only the scopes the loaded schema uses (§7).
2. **Per-device options.** Decided: they are a list, not a scope
   ([`hyprland-lists.md`](hyprland-lists.md), §6).
3. **Editing `x-executes` fields**, including adding, removing and reordering list items or
   map entries that hold them (§13, rule 4), and moving them to another key with a migration
   (§11.3). This is the first item for format version 2:
   version 1 freezes real lists such as Caelestia's idle timeouts, launcher actions and VPN
   providers.
4. **A shared catalog** of options common to several shells. Not in version 1: the same idea
   (for example "bar position") has different values and defaults in each shell.
5. **Hyprland objects that are not options**: keybinds, window rules, monitor rules. Decided: each
   kind is one option that holds a list ([`hyprland-lists.md`](hyprland-lists.md)).
6. **Tooling** (follow-up PRs, `tools/` and CI): a machine-readable meta-schema for this format
   and a checker for the cross-references JSON Schema cannot express (every option in exactly
   one section, one binding per scope, `x-when` targets and cycles, non-overlapping ranges,
   translation keys). The core's loader and the Python checker run the same conformance cases
   in `tests/data/schemas/conformance/`, so they accept and reject the same files.
7. **Conditions inside a list item.** Decided: `x-when` on a field (§5.5). It has no `all` or `any`,
   and it cannot refer to an option.
8. **Fixed-length number lists**, such as animation curves of 6 numbers, render as generic
   lists, without a label for each position.
9. **Global values next to per-monitor tables.** A layout with global values in
   `monitors.default` next to per-monitor values in `monitors.<name>` cannot be described in
   format version 1, because the table that holds `{monitor}` holds only monitors (§9.2). No
   version-1 target uses one; Caelestia keeps per-monitor values in separate files.
10. **Migrations of per-monitor values in one shared file**, and of a value that moves into a
    table at its own old key (`panel` to `panel.height`). Format version 1 cannot describe
    either (§11.3).
11. **A key that becomes a command.** When a new version of a target starts to run a key that
    was a plain option before, a value the user picked earlier is still there after the update.
    No migration is involved, and format version 1 has no rule for it. The checker prints a
    warning when a binding path of an option without `x-executes` anywhere in its schema (after
    `$ref` is resolved) overlaps one of an option that has it, in another file of the target.
    Both maintainers then decide what to do with the old option.
