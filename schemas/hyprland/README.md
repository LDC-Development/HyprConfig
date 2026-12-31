# Hyprland schemas

| File | Versions | Options |
|---|---|---|
| `0.56.json` | 0.56.2 up to, not including, 0.57.0 | `general`, `decoration`, `animations`, `input`, `input_capture`, `gestures`, the layouts (`dwindle`, `master`, `scrolling` and `layout`), `group`, `cursor`, `binds`, `misc`, `render`, `xwayland`, `ecosystem`, `opengl`, `quirks` and `experimental` |
| `0.57.json` | 0.57.0, 0.57.1, 0.57.2 and any later 0.57 | the same, plus what 0.57 added to them, such as blur styles, wobble, `cursor.warp_on_monitor_change` and `layers` |

Both also have the lists of [`docs/contracts/hyprland-lists.md`](../../docs/contracts/hyprland-lists.md),
in the location `calls`: things that the user adds, such as `monitors`. They are the same in both files,
but for what a comment there says. `monitors` is `readOnly` until the window can try a change before it
saves it (#191).

There are two files because 0.57 changed limits, not only added options: corners go up to 20 in 0.56
and up to 100 in 0.57. One file for both would have to keep the smaller limit for everyone.
`scrolling.follow_focus`, `binds.workspace_back_and_forth` and `misc.exit_window_retains_fullscreen`
also changed type: yes or no in 0.56, several choices in 0.57. A value saved for 0.56 is not valid
in 0.57, so each of them has a migration in `0.57.json`. The next change like this needs one too.

## Essentials and Advanced

30 options are **Essentials**: what most people change. Every other option has `x-advanced`, and the
window shows those only when the user asks for them. An option is in the same group in every file.

| Page | Essentials |
|---|---|
| Windows | `general.gaps_in`, `general.gaps_out`, `general.border_size`, `general.col.active_border`, `general.col.inactive_border`, `general.layout` |
| Appearance | `decoration.rounding`, `decoration.active_opacity`, `decoration.inactive_opacity`, `decoration.blur.enabled`, `decoration.blur.size`, `decoration.blur.passes`, `decoration.shadow.enabled`, `decoration.shadow.range`, `decoration.shadow.color` |
| Animations | `animations.enabled` |
| Keyboard | `input.kb_layout`, `input.kb_variant`, `input.kb_options`, `input.repeat_rate`, `input.repeat_delay`, `input.numlock_by_default` |
| Mouse | `input.sensitivity`, `input.accel_profile`, `input.natural_scroll`, `input.follow_mouse` |
| Touchpad | `input.touchpad.tap_to_click`, `input.touchpad.natural_scroll` |
| Mouse pointer | `cursor.inactive_timeout`, `cursor.hide_on_key_press` |

A new option starts with `x-advanced`. It only becomes one of the Essentials when most people would
look for it, so that the list stays short.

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
- **`general.float_gaps`:** the same. In Hyprland, a negative side means "use `general.gaps_out`".
- **`general.layout`:** layouts written in Lua are not listed, because their names are the user's.
- **The options of each layout** do not depend on `general.layout` (`x-when`), because a workspace
  rule can give a workspace another layout. The page says which ones have an effect.
- **`master.mfact`:** 0.05 to 0.95, the limits Hyprland uses when the window is resized. It takes 0
  to 1, which would leave a window with no size.
- **`group.groupbar.col.*`:** colors without an angle. Hyprland takes one and never uses it for the
  tabs.
- **`group.groupbar.font_weight_active`, `group.groupbar.font_weight_inactive`:** only the twelve
  weights that have a name in Hyprland. It takes any number from 0 up.
- **`group.groupbar.font_family`, the text colors of other windows and of locked groups:** empty in
  Hyprland, which then uses another font or color. They use `x-defaultFromTarget`.
- **`cursor.inactive_timeout`:** up to 20 seconds in both files. Of the 0.57 versions, only 0.57.2
  takes more (1000).
- **`cursor.default_monitor`:** empty in Hyprland, which then uses the first monitor it finds. The
  schema uses `x-defaultFromTarget`.
- **`misc.splash_font_family`:** empty in Hyprland, which then uses `misc.font_family`. The schema
  uses `x-defaultFromTarget`.
- **`misc.background_color`:** no alpha, because there is nothing behind the background.
- **`misc.new_float_force_onscreen`, `misc.float_force_onscreen` (0.57):** Hyprland sets no limits.
  The schema lists the three values its code knows.
- **`input.accel_profile`:** `custom` is left out, because it is followed by the points of a curve,
  which the schema cannot describe yet.
- **`input.tablet.active_area_size`, `input.tablet.active_area_position`,
  `input.tablet.region_position`:** in `0.57.json`, the limits of 0.57.0. Later 0.57 versions take
  more.
- **`input.tablet.region_size`:** 1 to 4000 in both files. 0.57.0 refuses more, and from 0.57.1 on
  Hyprland refuses less. Its default is 0 by 0, meaning not set, so it uses `x-defaultFromTarget`.
- **`input.tablet.output`, `input.touchdevice.output`:** until one is set, Hyprland decides. They
  use `x-defaultFromTarget`. For the tablet, Hyprland also takes `current`, the monitor in use,
  which is not the name of a monitor.
- **`input.tablettool.eraser_button_mode`:** 0 and 1. Hyprland takes up to 6 and treats the rest
  as 0.
- **`input.tablettool.eraser_button_override`:** the default and the three buttons a pen has in
  Linux. Hyprland takes the number of any button.
- **`render.cm_sdr_eotf`:** four of the five names. `auto` is left out, because it ends up the same
  as `gamma22`, and so are the numbers from 0 to 3, which are other names for the same four.
- **`touchpad_gestures`, `speed`:** from 0.2. Hyprland announces 0.1 and refuses it, for the reason of
  the last point here.
- **`quirks.skip_non_kms_dmabuf_formats` (0.57):** on in 0.57.0 and off from 0.57.1 on. It uses
  `x-defaultFromTarget`.
- **`input.accel_profile`, `input.scroll_method`, the inactive shadow and glow colors:** Hyprland's
  default is empty, meaning that something else decides. They use `x-defaultFromTarget`.
- **`input.touchpad.tap_button_map`:** the default is empty in Hyprland, which treats it as `lrm`.
- **`decoration.shadow.scale`, `decoration.blur.ripple.duration`, `decoration.blur.fluid_jar.mass`
  (0.57), `dwindle.default_split_ratio`, `dwindle.split_width_multiplier` and
  `scrolling.column_width` (both files):** the minimum here is a little higher, and the maximum of
  `dwindle.default_split_ratio` a little lower. From 0.57 on, Hyprland refuses values outside its
  limits, and it keeps those limits as 32-bit numbers. 0.05 and 0.1 become slightly larger there, so
  it refuses the very minimum it announces. For the shadow, the limit also changed between 0.57.1 and
  0.57.2. Look for this in every new limit that is not a whole number.

## Hints

Every option with an `x-when` has an `x-whenHint`: one sentence, "Only used when …", that names the
other options by their titles and the choices by their labels, in quotes. The same condition always
has the same sentence. When a title or a label changes, change the hints that name it too, also in
the translations.

## Translations

`i18n/pt_BR.json` has the texts of both files in Brazilian Portuguese. Where the two versions say
different things, the text says from which version on it is so.

New texts should use the same words:

| English | Portuguese |
|---|---|
| window in use | janela em uso |
| tiled, floating, pinned window | janela lado a lado, flutuante, fixada |
| workspace, special workspace | área de trabalho, área de trabalho especial |
| full screen | tela cheia |
| gap | espaço |
| snapping | encaixe |
| dimming | escurecimento |
| inner glow | brilho interno |
| main window, stack (Master layout) | janela principal, pilha |
| tab (of a group) | aba |
| app, pointer | aplicativo, ponteiro |
| Only used when … is on, is off, is set to … | Só vale quando … está ligado, está desligado, está em … |

The names of layouts, commands and window rules stay as they are in Hyprland. Numbers have a decimal
comma, as the window shows them, except in `scrolling.explicit_column_widths`: the user types that
text as Hyprland reads it, with a point.

## Not here yet

`input.scroll_points` (it only works with a custom `input.accel_profile`) and
`decoration.screen_shader`: it is the path of a file with code that Hyprland runs on the graphics
card, and the contract does not say yet whether that counts as a command (§13, rule 4).

`debug` stays out, because it is for people who work on Hyprland itself.
`dwindle.special_scale_factor` and `master.special_scale_factor` stay out, because 0.57 deprecated
them, and `group.groupbar.priority`, because it only matters next to the decorations of plugins.

Also out, because changing them does nothing in any of these versions:
`binds.allow_workspace_cycles`, `misc.animate_manual_resizes`, `misc.animate_mouse_windowdragging`,
`misc.layers_hog_keyboard_focus` and `layers.layers_hog_keyboard_focus` (0.57). And
`misc.disable_autoreload`, because with it on Hyprland no longer notices what HyprConfig saves.

Animation curves, key bindings, touchpad gestures, monitors and window rules are not options
(contract §17, item 5).
