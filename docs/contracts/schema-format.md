# Contract: schema format

| | |
|---|---|
| **Status** | Draft. Needs approval from both maintainers (@nullzeiger507, @Cmos1155). |
| **Format version** | 1 |
| **Connects** | Core (loads, validates, writes) ↔ UI (renders controls) ↔ modules (bind options to files) |
| **Replaces** | The draft in `schemas/README.md` |

A schema file describes the options of one **target** (Hyprland or a shell) for one range of
target versions. The core loads it, the UI builds its controls from it, and the target's module
uses it to read and write the target's own config files.

The words **MUST**, **MUST NOT**, **SHOULD** and **MAY** are used as in RFC 2119.

---

## 1. Principles

1. **Data only.** A schema file is JSON data. It never contains code, commands, templates,
   expressions, regular expressions or file system paths.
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
5. **The app writes only what the user changed.** Defaults are never written to the target's
   files. See [§12](#12-writing-rules).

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
| `storage` | yes | The adapter: bindings and migrations (§9, §11). |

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

Every option definition MUST have `type` (or `$ref`), `default` and `title`. The `default`
MUST be valid against the option's own schema.

### Keywords allowed at the root of an option definition only

| Keyword | Type | Default | Meaning |
|---|---|---|---|
| `x-scopes` | array of scope names | `["global"]` | Where the option can have its own value (§7). |
| `x-apply` | `"live"` \| `"reload"` \| `"restart"` | `"live"` | How a change takes effect (§8). |
| `x-when` | condition | none | The option only matters when the condition holds (§8). |
| `x-keywords` | array of strings | `[]` | Extra search words, in English (§10). |
| `x-advanced` | boolean | `false` | Hidden unless the user shows advanced options. |
| `x-sensitive` | boolean | `false` | Secret or personal value (§8). |
| `x-executes` | boolean | `false` | The target runs this value as a command (§8, §13). |
| `x-since` | version | none | First target version that has this option (§11.2). |
| `x-until` | version | none | First target version that no longer has it (§11.2). |
| `x-deprecation` | object | none | Message and replacement for a deprecated option (§8). |

---

## 5. Values: the JSON Schema subset

### 5.1 Allowed JSON Schema keywords

Only these JSON Schema keywords are allowed, at any nesting level:

| Group | Keywords |
|---|---|
| Type | `type` (a single string, never an array) |
| Choices | `enum` |
| Numbers | `minimum`, `maximum`, `exclusiveMinimum`, `exclusiveMaximum` |
| Strings | `minLength`, `maxLength`, `format` (values from §5.3 only) |
| Lists | `items`, `minItems`, `maxItems`, `uniqueItems` |
| Groups and maps | `properties`, `required`, `additionalProperties` (schema only), `propertyNames`, `minProperties`, `maxProperties` |
| Annotations | `title`, `description`, `default`, `deprecated`, `readOnly`, `$comment` |
| Reuse | `$ref` (local only, §5.6) |

Everything else in JSON Schema is **not allowed**, including: `$id`, `$schema`, `$anchor`,
`$dynamicRef`, `allOf`, `anyOf`, `oneOf`, `not`, `if`/`then`/`else`, `dependentRequired`,
`dependentSchemas`, `const`, `pattern`, `patternProperties`, `contains`, `prefixItems`,
`unevaluatedItems`, `unevaluatedProperties`, `multipleOf`, `examples`, `writeOnly`,
`contentEncoding` and `contentMediaType`.

Why:

- **No `pattern`**: a regular expression from a data file can take exponential time on some
  inputs and freeze the app. The closed list of formats in §5.3 covers the real needs.
- **No combinators** (`oneOf`, `if`/`then`, …): the UI could not draw one clear control for
  "one of these shapes", and the validator in C++ stays small enough to audit.
- **No remote `$ref`**: the app has no network access, and every file must be readable on
  its own.
- **`$comment`** is how schema authors leave notes, since JSON has no comments. It is never
  shown in the UI.

### 5.2 Scalar types

| `type` | Values | Notes |
|---|---|---|
| `boolean` | `true`, `false` | Toggle. |
| `integer` | whole numbers | MUST stay within ±(2^53 − 1), the range a double (and QML) holds exactly. |
| `number` | finite numbers | No NaN or infinity. |
| `string` | UTF-8 text | MUST NOT contain U+0000 or control characters other than tab and newline. At most 4096 characters; `maxLength` MAY lower this limit, never raise it. |

`null` is not a type in this format. "No value" is expressed by the option being absent from
the target's file (§12).

### 5.3 Formats

`format` gives a string a meaning, so the UI can choose a better control. Only these values
are allowed:

| `format` | Value syntax | UI hint |
|---|---|---|
| `color` | `#RRGGBB` or `#RRGGBBAA`, hex digits | Color picker. See `x-alpha` below. |
| `path` | A file system path as the target expects it | Text field; the UI MAY offer a file picker. |
| `font-family` | A font family name | Font list. |
| `icon-name` | An icon name from the icon theme | Icon list or text field. |
| `monitor` | A monitor (output) name, e.g. `DP-1` | List of connected monitors. |
| `workspace` | A workspace name or number | Text field. |
| `identifier` | ASCII letters, digits, `_` and `-`, starting with a letter | Text field. |

`x-alpha` (boolean, default `true`) MAY be used next to `"format": "color"`. When `false`,
the color has no alpha channel and the UI MUST NOT offer one.

### 5.4 Enums

`enum` lists the allowed values. Values MUST all be strings or all be integers, matching
`type`, with no duplicates. The values are exactly what the target stores, so no mapping is
needed when writing.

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
- `x-itemKey` (string): for lists of groups, the name of the property that identifies an
  item. Its values MUST be unique within the list. The UI uses it as the item's label and the
  writer uses it to match items when preserving unknown fields (§12).
- `uniqueItems` MAY be used for lists of scalars.
- The property named by `x-itemKey` MUST be listed in `required` and be a `string` or an
  `integer`.
- `default` values inside `items` are used to fill a new item when the user adds one. They
  are never written on their own (§12).

Rules for **groups**:

- `properties` is required. `additionalProperties` MUST NOT be present.
- `x-order` (array of property names) gives the display order and MUST list every property
  when there are two or more.
- `required` lists the properties a valid value MUST contain.
- Fields that the schema does not list are not an error. They are preserved as they are
  (§12), because a newer target version may have added them.

Rules for **maps**:

- `additionalProperties` is required and is the schema of every value. `properties` MUST NOT
  be present.
- `propertyNames` MAY restrict keys, using only `format` (`identifier`, `monitor` or
  `workspace`), `minLength` and `maxLength`. Without it, keys use the `identifier` format.
- `maxProperties` is required (at most 1000).

Lists, groups and maps MAY nest inside one another, at most **3 levels** deep. For example, a
list of groups whose fields include a list of strings uses all 3 levels.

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
- Next to `$ref`, only `title`, `description`, `default`, `deprecated`, `readOnly`,
  `$comment` and `x-` keywords are allowed.

### 5.7 Extension keywords allowed at any nesting level

| Keyword | Applies to | Meaning |
|---|---|---|
| `x-unit` | `integer`, `number` | Display unit: `px`, `pt`, `ms`, `s`, `min`, `percent`, `degrees` or `hz`. A label only; the UI never converts the stored number. |
| `x-step` | `integer`, `number` | Step for sliders and spin boxes. A positive number. It does not restrict valid values. |
| `x-alpha` | `string` with `format: color` | §5.3. |
| `x-enumLabels`, `x-enumDescriptions` | `enum` | §5.4. |
| `x-ordered`, `x-itemKey` | `array` | §5.5. |
| `x-order` | `object` with `properties` | §5.5. |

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

- Page and section ids use the id syntax (§3); section ids are unique within their page.
- `title` is required on pages and optional on sections; `description` is optional on both.
- `icon` is optional and names an icon from the UI's own fixed set. An unknown name falls back
  to a generic icon. It is never a path or URL.
- **Every option appears in exactly one section.** Group placement is presentation only: it
  does not have to follow the option id or the storage path.

---

## 7. Scopes: global, monitor, workspace

`x-scopes` lists where an option can have its own value:

| Scope | Meaning |
|---|---|
| `global` | One value for the whole target. |
| `monitor` | A value for one monitor, overriding the global value. |
| `workspace` | A value for one workspace, overriding the monitor and global values. |

- `x-scopes` MUST NOT be empty. An option MAY omit `global` when it only exists per monitor or
  per workspace.
- **Inheritance:** the effective value is the first one present in this order: workspace,
  monitor, global, `default`.
- **Presence matters.** An override that equals the inherited value is still an override; the
  UI MUST show it as one. "Reset" at a narrower scope removes the override, so the value is
  inherited again.
- The catalog only says **whether** an option can vary per monitor or workspace. The storage
  binding (§9) says **how** the target stores that.

Targets also document options that ignore per-monitor overrides. Those options simply do not
list `monitor` in `x-scopes`.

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
- `all` and `any` combine conditions, nested at most 3 levels.
- The referenced option MUST exist in the same file and be a `boolean`, an `integer`, a
  `number` or a `string`. Conditions MUST NOT form cycles.
- Conditions are evaluated on the **effective** value (§7) in the scope being edited.
- When the condition is false, the UI shows the option **disabled**, with a hint that names
  the option it depends on. Its value is kept, still validated, and written as it is.

### Metadata

| Keyword | Meaning |
|---|---|
| `x-apply` | `live`: the target picks up the change by itself. `reload`: the core asks the target to reload, through the module's fixed IPC call (never a command from the schema). `restart`: the target must be restarted; for Hyprland this means a new session. The UI tells the user which one applies. |
| `x-keywords` | Extra English words for search. At most 16, each at most 32 characters. |
| `x-advanced` | Hidden unless the user chooses to show advanced options. |
| `x-sensitive` | API keys, locations and other personal data. The UI masks the value until the user reveals it. The core MUST NOT write it to logs, diagnostics or exports. Backups keep it, with the same file permissions as the original. |
| `x-executes` | The target runs this value as a command or a program. Read-only in format version 1 (§13). Allowed only on `string` options and lists of strings. |
| `readOnly` | The UI shows the value but offers no way to change it. |
| `deprecated` | `true` when the target still reads the option but plans to drop it. The UI hides it unless the user's file sets it, as VS Code does. |
| `x-deprecation` | `{ "message": "…", "replacement": "<option id>" }`. Both fields are optional; `message` is plain text (§10). Only allowed with `"deprecated": true`. |

---

## 9. The `storage` section: where options are stored

### 9.1 Locations

A **location** is a place the target's module knows how to read and write: a whole file, a part
of a file, or a set of files (one per monitor, for example).

- Locations are defined **by the module, in C++**, and documented in the module's own docs.
  Each has an id (§3), a file format (`json`, `toml` or `lua`) and a scope (`global`,
  `monitor` or `workspace`).
- **Schemas refer to locations only by id. A schema never contains a file path.** If schemas
  could hold paths, a bad schema could point the writer at `hyprland.lua`, at a file that
  `hyprland.lua` requires, or at `~/.bashrc`.
- The core MUST reject a schema that uses a location id its module does not define.

Non-normative examples of what module docs could define:

| Module | Location id | Format | Scope | Meaning |
|---|---|---|---|---|
| hyprland | `config` | lua | global | The `hl.config` table in the generated `hyprconfig.lua` |
| hyprland | `workspace_rule` | lua | workspace | Workspace rules in the generated `hyprconfig.lua` |
| a shell | `main` | json | global | The shell's main config file |
| a shell | `main_monitor` | json | monitor | The shell's per-monitor config files |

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
- `path` is an array of key segments inside the location. Each segment starts with an ASCII
  letter or `_`, followed by ASCII letters, digits, `_` or `-`, at most 64 characters.
- For `lua` locations, segments MUST also be valid Lua names and not Lua reserved words.
  The Lua writer then never has to quote a key it got from a schema.
- A path MAY contain one placeholder segment, `{monitor}` or `{workspace}`, only in a binding
  for that scope. It is how targets that keep overrides inside the same file (for example a
  `monitor.<name>` table) are described. The core replaces it with the name, which MUST
  first pass the `monitor` or `workspace` format check. In Lua it is written as an escaped
  string key, never as a bare name.
- Paths never contain list indexes: a list is always read and written as one value.
- In one location, no binding path may equal another, or be the start of another (for
  example `["panel"]` and `["panel", "height"]`). Otherwise two options would write over
  each other.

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

The conversion code lives in the core. Adding an encoding is a change to this contract.

---

## 10. Text and translation

### Text fields

`title`, `description`, `x-enumLabels`, `x-enumDescriptions`, `x-keywords`, group and section
titles and descriptions, `x-deprecation.message` and migration `note` are all **plain text in
English**.

- The UI MUST render them as plain text (`Text.PlainText` in QML). This rule matters:
  Qt's default `AutoText` renders text that looks like HTML, and an `<img src="https://…">`
  in a description would make the app load something from the network.
- No markup, no links, no line breaks in titles.
- Lengths: titles and labels at most 80 characters; descriptions and notes at most 1000.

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
| Deprecation message | `<optionId>:deprecation` |
| Nested field | `<optionId>` + one step per level, then the field: `/items`, `/properties/<name>`, `/additionalProperties`. Example: `idle.steps/items/properties/seconds:title` |
| `$defs` entry | `$defs/<name>` + the same steps. Options that use `$ref` inherit these keys unless they set their own text. |
| Migration note | `migration/<migrationId>:note` |

`<value>` is the enum value written as text (`top`, `2`).

### Translation files

`schemas/<target>/i18n/<locale>.json`, where `<locale>` is a name like `pt_BR` or `de`:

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
  ignored; CI SHOULD warn about it.
- Translation files hold text only. Anything else in them makes the file invalid.

---

## 11. Versions and migrations

### 11.1 Version ranges and choosing a file

- `versions.min` is inclusive and required. `versions.max` is exclusive, and `null` means
  "no upper bound yet".
- Versions are `MAJOR.MINOR.PATCH`, digits only, compared number by number. The module turns
  what it detects (for example a package version with a release suffix) into this form
  before matching.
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

- `x-since`: the first version that has the option. The UI hides the option on older versions.
- `x-until`: the first version that no longer has it. The UI hides it from that version on,
  and a `remove` migration (§11.3) tells the user about the leftover key.
- Both MUST lie inside the file's range.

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
| `rename` | `from`, `to`, optional `convert` | `from` exists | Moves the value, also across locations, converting it on the way when `convert` is given. |
| `remove` | `at` | `at` exists | Reports a key the target no longer reads. |
| `retype` | `at`, `convert` | the value at `at` has the converter's input type | Converts the value in place. |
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
- `remove` never deletes on its own. The UI shows the key as unused and offers to delete it.
- A migration whose path holds an `x-executes` value MAY be `rename` or `remove`, never
  `retype` or `rename_value`. Converting a command could change what it runs.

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

1. **Only changes are written.** The app writes a value only when the user set it. A
   schema's `default` is never written to a target's file.
2. **Reset removes.** Resetting an option deletes its key (global scope) or its override
   (narrower scope). A parent object left empty by a reset MAY be removed, only if its path is
   part of a binding.
3. **Unknown content is preserved.** Keys the schema does not describe stay as they are.
   Unknown fields inside groups, including groups inside lists, are kept. Items are matched by
   `x-itemKey` when there is one, otherwise by position.
4. **Lists are written whole.** Changing one item writes the full list, in order.
5. **Validate before writing.** Every value is validated against its option definition. An
   invalid value is not written; the core reports the error to the UI as a value, never as
   an exception.
6. **Invalid values in the user's files are left alone.** A value that does not match the
   schema is shown as invalid and preserved. It is never "fixed" silently; the UI offers to
   reset it.
7. **Backups:** every save makes a timestamped backup first, and the UI offers undo
   (`CLAUDE.md`).

---

## 13. Security rules

These rules come on top of the security rules in `CLAUDE.md`. Reviewers MUST check them on
every PR that touches `schemas/` or this contract.

1. **Closed format.** Any field, keyword, format, unit, scope, location id, color encoding,
   converter or operator not listed here makes the file invalid. The core rejects the whole
   file; it never skips the unknown part.
2. **Nothing executable.** No code, commands, templates, expressions, regular expressions or
   URLs anywhere in schema or translation files.
3. **No paths.** Files are reached through module-defined location ids (§9.1). A monitor name
   used to build a file path MUST match: ASCII letters, digits, `_`, `-` and `.`, 1 to 64
   characters, and not `.` or `..`. If a name fails, per-monitor overrides are not offered
   for that monitor.
4. **Commands are read-only in format version 1.** For `x-executes` options:
   - The UI shows the current value and a note that it can only be changed by editing the
     target's file.
   - The core MUST NOT write, reset or convert these values, apart from `rename` and `remove`
     migrations the user confirmed.
   - The core never runs them.
   - Making them editable needs a new contract version, approved by both maintainers.
5. **Lua output.** For `lua` locations, keys come only from validated path segments
   (§9.2). Strings and placeholder names go through the core's single escaping function.
   Composite values become Lua tables made of the scalar types listed in §5.2.
6. **Plain text only** in every text field (§10).
7. **No network.** No remote `$ref`, no URLs, no downloads. Schemas and translations ship
   with the app.
8. **Sensitive values** never reach logs, diagnostics or exports (§8).
9. **Limits** (below) are checked before anything else, so a huge or deeply nested file
   cannot exhaust memory.

### Limits

| Item | Limit |
|---|---|
| Schema file size | 2 MiB |
| Translation file size | 1 MiB |
| JSON nesting depth in a schema file | 32 |
| Lists, groups and maps inside one another | 3 levels (§5.5) |
| Options per file | 5000 |
| Values in an `enum` | 256 |
| `maxItems`, `maxProperties` | at most 1000 |
| Strings in values | 4096 characters (`maxLength` can only lower it) |
| Titles and labels | 80 characters |
| Descriptions and notes | 1000 characters |
| `x-keywords` | 16 words of up to 32 characters |
| `x-when` nesting | 3 levels |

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
          "enabled": { "type": "boolean", "default": true, "title": "Enabled" }
        },
        "x-order": ["name", "seconds", "enabled"],
        "required": ["name", "seconds"]
      },
      "default": [ { "name": "dim", "seconds": 120, "enabled": true } ]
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
  vec2 and font weight. The [wiki for 0.56](https://wiki.hypr.land/0.56.0/Configuring/Start/)
  documents the `hl.config` tables, workspace rules and monitor rules, and the
  [Lua announcement](https://hypr.land/news/26_lua/) the end of hyprlang.
- **Caelestia.** [README](https://github.com/caelestia-dots/shell/blob/39fab9b5c7d8/README.md#configuring)
  (commit `39fab9b5c7d8`): a JSON file where omitted options use their defaults (the docs ask
  users to add only what they change), per-monitor files that override it, a documented list
  of options that ignore those overrides, and a separate advanced tokens file.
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
  written", which is also a safety property: a bad default in a schema never reaches a file.
- All five use composite values. Hence lists, groups and maps in format version 1.
- Three of the shells rename, move and retype keys between releases, and handle conflicts.
  Hence migrations as data, always confirmed by the user.
- Several values are commands the target runs, and some are secrets. Hence `x-executes`
  (read-only for now) and `x-sensitive`.

---

## 17. Open questions and follow-ups

These are not decided by this contract:

1. **Monitor and workspace precedence.** §7 puts workspace above monitor. A target may resolve
   them differently; if one does, a later version can add a per-target precedence.
2. **Per-device options** (Hyprland input settings per device) could become a `device` scope.
3. **Editing `x-executes` options** after format version 1.
4. **A shared catalog** of options common to several shells. Not in version 1: the same idea
   (for example "bar position") has different values and defaults in each shell.
5. **Hyprland objects that are not options**: keybinds, window rules, monitor rules. They are
   lists of rules with their own meaning and need their own contract section.
6. **Tooling** (follow-up PRs, `tools/` and CI): a machine-readable meta-schema for this format
   and a checker for the cross-references JSON Schema cannot express (every option in exactly
   one section, one binding per scope, `x-when` targets and cycles, non-overlapping ranges,
   translation keys).
7. **`CLAUDE.md`, security rule 2** lists the Lua writer's types as bool, int, float, color,
   enum and string. Format version 1 adds composite values written as Lua tables (§13, rule 5).
   That rule needs a matching update in its own PR, approved by both maintainers.
