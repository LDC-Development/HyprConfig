#pragma once

#include <string>
#include <string_view>

namespace hyprconfig::core {

// The single function that turns text into a Lua string literal. Every string the app writes
// into a Lua file must go through it (see the security rules in CLAUDE.md).
//
// `text` is a sequence of bytes, normally UTF-8. The result is a double-quoted Lua string
// literal with these guarantees, for any input:
//
// - It holds only printable ASCII (0x20-0x7E). No newline, carriage return, NUL, other
//   control byte or non-ASCII byte ever appears raw.
// - The first and last characters are the only unescaped `"`, so the literal cannot end early
//   and nothing in `text` can become Lua code. Long brackets (`[[`, `]]`) and comments (`--`)
//   have no meaning inside a quoted string, so they are left as plain text.
// - Every `\` starts one of these escapes: `\"`, `\\`, `\n`, `\r`, `\t`, or `\ddd` with
//   exactly three decimal digits. Always three digits, so a digit that follows in `text` is
//   never read as part of the escape.
// - Bytes outside printable ASCII (other control bytes, UTF-8 sequences, invalid UTF-8) become
//   `\ddd`, one per byte. Nothing is dropped or replaced: Lua reads back exactly the same bytes.
//
// It does not decide whether `text` is an acceptable value for an option (length, allowed
// values, valid UTF-8): the validator checks that against the schema before writing.
[[nodiscard]] std::string luaStringLiteral(std::string_view text);

} // namespace hyprconfig::core
