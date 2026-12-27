#pragma once

#include "core/module.h"
#include "modules/hyprland/optionanswer.h"

#include <chrono>
#include <cstddef>
#include <functional>
#include <optional>
#include <QObject>
#include <QString>
#include <string>
#include <vector>

namespace hyprconfig::modules::hyprland {

// How long one call may take. Hyprland answers between two frames, so one that takes this long is
// not answering at all.
inline constexpr std::chrono::milliseconds kQueryTimeout{2000};

// The most that Hyprland gets in one call. Hyprland 0.56 reads 1023 bytes at a time, and after a
// full piece it waits for more. With a request of exactly that size, or a multiple of it, the whole
// desktop would stand still for 5 seconds.
inline constexpr std::size_t kMaxRequestBytes = 1000;

// Asks Hyprland which options are set, for one question of the core
// (docs/contracts/module-interface.md §5.3). It starts `hyprctl` one time after the other, each for
// as many options as fit in kMaxRequestBytes:
//
//     hyprctl -j --batch "configerrors;getoption <name>;getoption <name>"
//
// The names are the only part that is not fixed, and optionName() has checked them. An option whose
// name is too long for a call of its own is left out and stays unknown. Hyprland answers all the
// requests of a call in one go, so what it says about its configuration is true for the options
// next to it. Destroying this object stops the program that runs.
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
        std::size_t index = 0; // in the question
        std::string name;
        std::optional<AnswerForm> form;
    };

    void askNext();
    // Takes the answers about the next `count` options.
    void read(const std::string &output, std::size_t count);
    // Runs `hyprctl` and hands over what it printed. When it does not end well, Hyprland does not
    // answer, and that is the end of the query.
    void run(const std::string &requests, const std::function<void(const std::string &)> &next);
    void finish(bool known);

    QString m_hyprctl;
    std::chrono::milliseconds m_timeout;
    std::vector<Option> m_options; // those that Hyprland can be asked about
    std::size_t m_next = 0;        // the first of them without an answer
    std::size_t m_alone = 0;       // how many, from there on, are asked about one by one
    core::OutsideAnswer m_answer;  // as far as it is known
    bool m_started = false;
};

} // namespace hyprconfig::modules::hyprland
