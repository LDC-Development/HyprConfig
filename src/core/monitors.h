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
    // Where it is in Hyprland's layout, in logical pixels: after scale and rotation.
    int x = 0;
    int y = 0;
    int width = 0; // this and the height are at least 1
    int height = 0;

    friend bool operator==(const ConnectedMonitor &, const ConnectedMonitor &) = default;
};

// Nothing when Hyprland can't be asked. No name is there twice.
using ConnectedMonitors = std::optional<std::vector<ConnectedMonitor>>;

} // namespace hyprconfig::core
