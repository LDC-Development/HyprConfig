#pragma once

#include <cstddef>
#include <string_view>

// The text of a command that the user chooses in HyprConfig (docs/contracts/schema-format.md §5.3,
// `command`). The target runs it in a shell, so the user has to see all of it before it is saved.
namespace hyprconfig::core::schema {

inline constexpr std::size_t kMaxCommandLength = 1000; // in code points

// Whether the code point shows on the screen as itself. That leaves out line breaks, control
// characters, characters without a width, marks that change the direction of the text, every space
// but the normal one, and what Unicode has not assigned.
[[nodiscard]] bool showsOnScreen(char32_t codePoint);

// Whether `text`, in which every code point shows on the screen, can be a command: not empty, not
// too long, without a space at its ends, and without a `[` at the start. Hyprland reads what is
// between that one and the next `]` as rules for the window, and does not run it.
[[nodiscard]] bool isCommandForm(std::string_view text);

// Both of them: whether `text` is a command, for code that has no schema.
[[nodiscard]] bool isCommand(std::string_view text);

} // namespace hyprconfig::core::schema
