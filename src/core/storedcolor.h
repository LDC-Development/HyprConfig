#pragma once

#include "core/json.h"
#include "core/schemabindings.h"
#include "core/valueschema.h"

// The colors of an option's value, between the form in the target's file and HyprConfig's own
// (docs/contracts/schema-format.md §9.3). Both ways, this changes only the strings whose node has
// `format: color`, at any depth, and keeps everything else, unknown fields included.
namespace hyprconfig::core::schema {

// `stored`, as the target's file has it, with its colors in HyprConfig's form: `#RRGGBBAA`, or
// `#RRGGBB` for one that is stored like that. The hex digits keep their case. A text that is no
// color in `encoding` stays as it is, so that the value check refuses it (§12, rule 6).
//
// One case it cannot tell apart: a text in HyprConfig's form that the encoding does not have, such
// as `#RRGGBBFF` with HexRgb. It passes for the color it says.
[[nodiscard]] json::Value readColors(const ValueSchema &schema, const json::Value &stored,
                                     ColorEncoding encoding);

// The other way, to write `value`. A color that is also in `stored`, the option's value in the file
// or null when it has none, gets the text it has there: a color the user did not edit goes back
// exactly as it was read (ui-bridge §16, item 7), also when its item moved in a list. Any other
// one is written in `encoding`.
[[nodiscard]] json::Value writeColors(const ValueSchema &schema, const json::Value &value,
                                      ColorEncoding encoding, const json::Value *stored);

} // namespace hyprconfig::core::schema
