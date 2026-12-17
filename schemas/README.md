# Schemas

Each file describes the options of one target (Hyprland or a shell) for a range of versions.
The UI builds itself from these files, so new options usually need no code changes.

Schemas are **data only**: never put Lua, shell commands or executable text here.

## Layout

```
schemas/
  hyprland/   one file per supported Hyprland version range
  caelestia/  one file per supported Caelestia version range
```

## Format (draft — to be finalized in the first PR)

```json
{
  "target": "caelestia",
  "versions": { "min": "x.y.z", "max": null },
  "groups": [
    {
      "id": "bar",
      "label": "Bar",
      "options": [
        {
          "key": "bar.example.enabled",
          "type": "bool",
          "default": true,
          "label": "Example toggle",
          "description": "What this option does."
        },
        {
          "key": "bar.example.size",
          "type": "int",
          "default": 32,
          "min": 16,
          "max": 96,
          "label": "Example size"
        }
      ]
    }
  ]
}
```

Allowed types: `bool`, `int`, `float`, `color`, `enum` (with `values`), `string`.
The keys above are placeholders, not real Caelestia options.
