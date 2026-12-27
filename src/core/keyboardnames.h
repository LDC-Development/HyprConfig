#pragma once

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

// The keyboard layouts that the system knows, by name (docs/contracts/ui-bridge.md §4.1), for the
// formats `xkb-layouts`, `xkb-variants` and `xkb-options`. The list is that of xkeyboard-config,
// read with libxkbregistry, which every desktop uses for this. It opens nothing on the network.
//
// Only the system's own list. A layout that the user wrote in their own folder is not in it, so
// that the app never reads a file of the user that it has no other reason to touch. Its code can
// still be typed.
namespace hyprconfig::core {

struct KeyboardChoice
{
    std::string code; // such as `br`
    std::string name; // such as "Portuguese (Brazil)". The code, when the system has none

    friend bool operator==(const KeyboardChoice &, const KeyboardChoice &) = default;
};

struct KeyboardLayout
{
    std::string code;
    std::string name;
    std::vector<KeyboardChoice> variants;

    friend bool operator==(const KeyboardLayout &, const KeyboardLayout &) = default;
};

// Options that belong together, such as the keys that switch to another layout.
struct KeyboardOptionGroup
{
    std::string name;
    bool several = false; // more than one of them can be on
    std::vector<KeyboardChoice> options;

    friend bool operator==(const KeyboardOptionGroup &, const KeyboardOptionGroup &) = default;
};

// All in the order of their names.
struct KeyboardNames
{
    std::vector<KeyboardLayout> layouts;
    std::vector<KeyboardOptionGroup> options;

    friend bool operator==(const KeyboardNames &, const KeyboardNames &) = default;
};

// Where the system keeps its list: what its administrator added, and what xkeyboard-config has.
[[nodiscard]] std::vector<std::filesystem::path> keyboardFolders();

// Reads the list from `folders`, the ones that exist. Empty when there is none, or it can't be
// read. A layout that is in two of them has the variants of both, and its name from the last one.
//
// `language` is the locale of the app's texts, such as "pt_BR", or empty for English. A name that
// the system has no translation of is in English. A code that no value can hold is left out.
//
// It changes the locale of the calling thread while it runs.
[[nodiscard]] KeyboardNames readKeyboardNames(const std::vector<std::filesystem::path> &folders,
                                              std::string_view language);

} // namespace hyprconfig::core
