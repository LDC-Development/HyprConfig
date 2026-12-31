#pragma once

#include "core/monitors.h"
#include "core/programrun.h"

#include <chrono>
#include <cstddef>
#include <filesystem>
#include <QObject>
#include <QTimer>
#include <string_view>

namespace hyprconfig::modules::hyprland {

// What `hyprctl -j monitors` said, or nothing when any of it is not as expected. The text is data
// from another program: nothing in it is trusted.
[[nodiscard]] core::ConnectedMonitors parseMonitors(std::string_view output);

// Asks Hyprland for its monitors (docs/hyprland-module.md §2). It never asks by itself: the owner
// calls read() when something may have changed.
class MonitorReader : public QObject
{
    Q_OBJECT

  public:
    // A new monitor makes several changes in a row, so they are read together after this long.
    static constexpr std::chrono::milliseconds kSettleTime{200};
    static constexpr std::chrono::milliseconds kTimeout{3000};
    static constexpr std::size_t kMaxOutputBytes = std::size_t{256} * 1024;

    // `hyprctl` is an absolute path that only main() chooses.
    explicit MonitorReader(const std::filesystem::path &hyprctl, QObject *parent = nullptr);

    // Reads them after kSettleTime. Never two at once: one that is asked for during a run comes
    // after it.
    void read();

  signals:
    // The answer to the last read(), and never from inside it.
    void answered(const hyprconfig::core::ConnectedMonitors &monitors);

  private:
    void start();
    void finish(const core::ProgramResult &result);

    QString m_hyprctl;
    QTimer m_settle;
    bool m_running = false;
    bool m_again = false;
};

} // namespace hyprconfig::modules::hyprland
