# Hyprland schemas

| File | Versions | Options |
|---|---|---|
| `0.56.json` | 0.56.2 up to, not including, 0.57.0 | `general`, `decoration`, `animations` and the most used of `input` |
| `0.57.json` | 0.57.0, 0.57.1, 0.57.2 and any later 0.57 | the same, plus what 0.57 added to them: blur styles, wobble and `input.swallow_focus_click` |

There are two files because 0.57 changed limits, not only added options: corners go up to 20 in 0.56
and up to 100 in 0.57. One file for both would have to keep the smaller limit for everyone.

## Sources

Only Hyprland's own, at the tag of each version:

- names, types, defaults, limits and choices: `src/config/values/ConfigValues.cpp`, at
  [`v0.56.2`](https://github.com/hyprwm/Hyprland/blob/v0.56.2/src/config/values/ConfigValues.cpp),
  [`v0.57.0`](https://github.com/hyprwm/Hyprland/blob/v0.57.0/src/config/values/ConfigValues.cpp),
  [`v0.57.1`](https://github.com/hyprwm/Hyprland/blob/v0.57.1/src/config/values/ConfigValues.cpp) and
  [`v0.57.2`](https://github.com/hyprwm/Hyprland/blob/v0.57.2/src/config/values/ConfigValues.cpp);
- how a value looks in Lua: `src/config/lua/types/`;
- what a choice means, when the source does not say: the
  [wiki](https://github.com/hyprwm/hyprland-wiki). It describes the newest version, so never take a
  limit from it.

In Lua, `:` in a name becomes a level of the table and `-` becomes `_`: `input:touchpad:tap-to-click`
is `input = { touchpad = { tap_to_click = true } }`. The option ids here follow the same rule.

## Where the schema says less than Hyprland

A value the schema accepts must work in every version of its file.

- **`general.gaps_in`, `general.gaps_out`, `input.follow_mouse_threshold`:** Hyprland sets no limits.
  The schema refuses negative numbers.
- **`general.layout`:** layouts written in Lua are not listed, because their names are the user's.
- **`input.accel_profile`:** `custom` is left out until `scroll_points` and custom curves are there.
- **`input.accel_profile`, `input.scroll_method`, the inactive shadow and glow colors:** Hyprland's
  default is empty, meaning that something else decides. They use `x-defaultFromTarget`.
- **`input.touchpad.tap_button_map`:** the default is empty in Hyprland, which treats it as `lrm`.
- **`decoration.shadow.scale`, `decoration.blur.ripple.duration`, `decoration.blur.fluid_jar.mass`
  (0.57):** the minimum here is a little higher. From 0.57 on, Hyprland refuses values outside its
  limits, and it keeps those limits as 32-bit numbers. 0.05 and 0.1 become slightly larger there, so
  it refuses the very minimum it announces. For the shadow, the limit also changed between 0.57.1 and
  0.57.2. Look for this in every new limit that is not a whole number.

## Not here yet

`general.locale`, `general.float_gaps`, `decoration.screen_shader`, `decoration.blur.proportional`
(0.57; it needs `render.use_shader_blur_blend`), `input.kb_file`, `input.scroll_points`, tablets,
touch screens, virtual keyboards, and every other category (`misc`, `binds`, `group`, `cursor`, the
layouts, …). Animation curves, key bindings, monitors and window rules are not options (contract
§17, item 5).
