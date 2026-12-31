#pragma once

#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// The installed programs, for picking a command instead of typing it (docs/contracts/ui-bridge.md
// §4.2). They come from the `.desktop` files that the menus of every desktop use (Desktop Entry
// Specification 1.5, freedesktop.org).
//
// Any program can add such a file, so a command from one is only an offer: the user sees it whole
// and confirms it, like one that they type (§8.5 there). The app never runs it.
namespace hyprconfig::core {

struct CommandChoice
{
    std::string name;    // such as "Firefox"
    std::string command; // as a shell takes it

    friend bool operator==(const CommandChoice &, const CommandChoice &) = default;
};

struct ProgramPlaces
{
    // With the `.desktop` files. A file in one of them counts instead of one with the same name in
    // a later one.
    std::vector<std::filesystem::path> entries;
    std::vector<std::filesystem::path> programs; // $PATH
    std::vector<std::string> desktops;           // the running ones: $XDG_CURRENT_DESKTOP
};

// Whether the program is in one of these folders, or at its absolute path, and can be run.
[[nodiscard]] bool isInstalled(std::string_view program,
                               std::span<const std::filesystem::path> folders);

// The command that starts a program with exactly these arguments, the first one being the program.
// Each is quoted where the shell would read something else in it.
[[nodiscard]] std::string shellCommand(std::span<const std::string> arguments);

// The programs that a menu shows in the running desktop, in the order of their names. `language` is
// the locale of the app's texts, such as "pt_BR", or empty for English.
//
// Left out: a program that is no longer there or needs a terminal, a file that does not follow the
// specification, and a command that the app would refuse (core/commandtext.h).
[[nodiscard]] std::vector<CommandChoice> installedPrograms(const ProgramPlaces &places,
                                                           std::string_view language);

} // namespace hyprconfig::core
