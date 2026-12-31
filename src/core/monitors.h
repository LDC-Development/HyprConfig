#pragma once

#include <optional>
#include <string>
#include <vector>

namespace hyprconfig::core {

// A monitor that is connected, as Hyprland reports it (docs/contracts/ui-bridge.md §5.4).
struct ConnectedMonitor
{
    // Such as "DP-1". It comes from another program, and may not pass schema::isMonitorName().
    std::string name;
    std::string description; // such as "Dell Inc. DELL U2720Q"; empty when it is not known
    // The modes it takes, such as "1920x1080@59.94", each once and in the order of Hyprland. Empty
    // when they are not known.
    std::vector<std::string> modes;

    // Hyprland uses it. When it does not, all below is as for no monitor.
    bool turnedOn = true;
    // Where it is in Hyprland's layout, in logical pixels: after scale and rotation.
    int x = 0;
    int y = 0;
    int width = 0; // this and the height are at least 1
    int height = 0;
    std::string mode; // the one in use, as in `modes`
    double scale = 1;
    int rotation = 0;     // 0 to 7, as in Wayland: four quarter turns, and the same mirrored
    std::string mirrorOf; // the name of the monitor whose picture it shows, or empty

    friend bool operator==(const ConnectedMonitor &, const ConnectedMonitor &) = default;
};

// Nothing when Hyprland can't be asked. No name is there twice.
using ConnectedMonitors = std::optional<std::vector<ConnectedMonitor>>;

} // namespace hyprconfig::core
