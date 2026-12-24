#pragma once

#include "core/module.h"
#include "modules/hyprland/optionanswer.h"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <QObject>
#include <QString>
#include <QStringList>
#include <string>
#include <vector>

namespace hyprconfig::modules::hyprland {

// How long one call may take. Hyprland answers between two frames, so one that takes this long is
// not answering at all.
inline constexpr std::chrono::milliseconds kQueryTimeout{2000};

// Asks Hyprland which options are set, for one question of the core
// (docs/contracts/module-interface.md §5.3). It starts `hyprctl` once for the errors of the
// configuration, and then once for each option, one after the other:
//
//     hyprctl -j configerrors
//     hyprctl -j getoption <name>
//
// The name is the only part that is not fixed, and optionName() has checked it. Destroying this
// object stops the program that runs.
class OptionQuery : public QObject
{
    Q_OBJECT

  public:
    // Keeps nothing of the question's schemas. `hyprctl` is the absolute path from main().
    OptionQuery(const core::OutsideQuestion &question, QString hyprctl,
                std::chrono::milliseconds timeout, QObject *parent = nullptr);

    // Only the first call does anything.
    void start();

  signals:
    // The answer, without its `userConfig`: exactly once, and never from inside start().
    void finished(const hyprconfig::core::OutsideAnswer &answer);

  private:
    struct Option
    {
        std::string name; // empty when Hyprland can't be asked about it
        std::optional<AnswerForm> form;
    };

    // Runs `hyprctl` and hands over what it printed. When it does not end well, Hyprland does not
    // answer, and that is the end of the query.
    void run(const QStringList &arguments, const std::function<void(const std::string &)> &next);
    void askNext();

    QString m_hyprctl;
    std::chrono::milliseconds m_timeout;
    std::vector<Option> m_options;
    core::OutsideAnswer m_answer; // as far as it is known
    bool m_started = false;
};

} // namespace hyprconfig::modules::hyprland
