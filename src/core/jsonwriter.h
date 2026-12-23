#pragma once

#include "core/json.h"

#include <optional>
#include <string>

// Writing JSON into the files of a target, the way Qt writes it: QJsonDocument::Indented, with the
// keys sorted. Caelestia writes its own files like this (docs/caelestia-module.md §9.3), so a save
// from either program changes only the lines that really changed.
//
// Why not QJsonDocument itself: it goes through QString, which drops a U+FEFF at the start of a
// text. A value or a key that the app does not know would change without anyone asking.
namespace hyprconfig::core::json {

// The text of `value`, which ends with a line break. parse() with the same `limits` reads back an
// equal value, so the app never writes a file that it could not open again. Nothing when that is
// not possible:
// - a number that is not finite, or that is subnormal;
// - a text or a key that is not strict UTF-8, or that has a U+0000;
// - more bytes or a deeper nesting than `limits` allows.
//
// Whole numbers are written without a fraction (5.0 gives 5), and others with the fewest digits
// that give the same double.
[[nodiscard]] std::optional<std::string> write(const Value &value, const Limits &limits);

} // namespace hyprconfig::core::json
