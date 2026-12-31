#include "modules/hyprland/readycommands.h"

#include <array>
#include <QtGlobal>

namespace hyprconfig::modules::hyprland {

namespace {

// Those for the sound, the brightness and the music are the ones of Hyprland's own example
// configuration.
constexpr auto kReadyCommands = std::to_array<core::ReadyCommand>({
    {
        .name = QT_TRANSLATE_NOOP("ReadyCommand", "Louder"),
        .command = "wpctl set-volume -l 1 @DEFAULT_AUDIO_SINK@ 5%+",
        .programs = {"wpctl"},
    },
    {
        .name = QT_TRANSLATE_NOOP("ReadyCommand", "Quieter"),
        .command = "wpctl set-volume @DEFAULT_AUDIO_SINK@ 5%-",
        .programs = {"wpctl"},
    },
    {
        .name = QT_TRANSLATE_NOOP("ReadyCommand", "Sound on or off"),
        .command = "wpctl set-mute @DEFAULT_AUDIO_SINK@ toggle",
        .programs = {"wpctl"},
    },
    {
        .name = QT_TRANSLATE_NOOP("ReadyCommand", "Microphone on or off"),
        .command = "wpctl set-mute @DEFAULT_AUDIO_SOURCE@ toggle",
        .programs = {"wpctl"},
    },
    {
        .name = QT_TRANSLATE_NOOP("ReadyCommand", "Brighter screen"),
        .command = "brightnessctl -e4 -n2 set 5%+",
        .programs = {"brightnessctl"},
    },
    {
        .name = QT_TRANSLATE_NOOP("ReadyCommand", "Darker screen"),
        .command = "brightnessctl -e4 -n2 set 5%-",
        .programs = {"brightnessctl"},
    },
    {
        .name = QT_TRANSLATE_NOOP("ReadyCommand", "Play or pause"),
        .command = "playerctl play-pause",
        .programs = {"playerctl"},
    },
    {
        .name = QT_TRANSLATE_NOOP("ReadyCommand", "Next track"),
        .command = "playerctl next",
        .programs = {"playerctl"},
    },
    {
        .name = QT_TRANSLATE_NOOP("ReadyCommand", "Previous track"),
        .command = "playerctl previous",
        .programs = {"playerctl"},
    },
    {
        // Without an area, because the user pressed Escape, what they copied before stays.
        .name = QT_TRANSLATE_NOOP("ReadyCommand", "Copy a picture of an area"),
        .command = "area=$(slurp) && grim -g \"$area\" - | wl-copy -t image/png",
        .programs = {"slurp", "grim", "wl-copy"},
    },
    {
        .name = QT_TRANSLATE_NOOP("ReadyCommand", "Copy a picture of all screens"),
        .command = "grim - | wl-copy -t image/png",
        .programs = {"grim", "wl-copy"},
    },
    {
        .name = QT_TRANSLATE_NOOP("ReadyCommand", "Lock the screen"),
        .command = "hyprlock",
        .programs = {"hyprlock"},
    },
});

} // namespace

std::span<const core::ReadyCommand> readyCommands()
{
    return kReadyCommands;
}

} // namespace hyprconfig::modules::hyprland
