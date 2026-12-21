# Hyprland schemas

| File | Versions | Options |
|---|---|---|
| `0.56.json` | 0.56.2 up to, not including, 0.57.0 | `general`, `decoration`, `animations` and the most used of `input` |

## Sources

Only Hyprland's own, at the tag of the version:

- names, types, defaults, limits and choices:
  [`ConfigValues.cpp`](https://github.com/hyprwm/Hyprland/blob/v0.56.2/src/config/values/ConfigValues.cpp);
- how a value looks in Lua: [`src/config/lua/types/`](https://github.com/hyprwm/Hyprland/tree/v0.56.2/src/config/lua/types);
- what a choice means, when the source does not say: the
  [wiki](https://github.com/hyprwm/hyprland-wiki). It describes the newest version, so never take a
  limit from it: `decoration:rounding` goes up to 20 in 0.56 and up to 100 in the wiki.

In Lua, `:` in a name becomes a level of the table and `-` becomes `_`: `input:touchpad:tap-to-click`
is `input = { touchpad = { tap_to_click = true } }`. The option ids here follow the same rule.

## Where the schema says less than Hyprland

- **`general.gaps_in`, `general.gaps_out`, `input.follow_mouse_threshold`:** Hyprland sets no limits.
  The schema refuses negative numbers.
- **`general.layout`:** layouts written in Lua are not listed, because their names are the user's.
- **`input.accel_profile`:** `custom` is left out until `scroll_points` and custom curves are there.
- **`input.accel_profile`, `input.scroll_method`, the inactive shadow and glow colors:** Hyprland's
  default is empty, meaning that something else decides. They use `x-defaultFromTarget`.
- **`input.touchpad.tap_button_map`:** the default is empty in Hyprland, which treats it as `lrm`.

## Not here yet

`general.locale`, `general.float_gaps`, `decoration.screen_shader`, `input.kb_file`,
`input.scroll_points`, tablets, touch screens, virtual keyboards, and every other category
(`misc`, `binds`, `group`, `cursor`, the layouts, …). Animation curves, key bindings, monitors and
window rules are not options (contract §17, item 5).
