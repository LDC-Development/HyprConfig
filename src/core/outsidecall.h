#pragma once

#include "core/module.h"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <QObject>
#include <vector>

class QTimer;

namespace hyprconfig::core {

// Asks a module about the values that are set outside HyprConfig, one question after the other, and
// gives up on an answer that does not come (docs/contracts/module-interface.md §5.3). There is one
// for each module, in the same thread. The module outlives it.
class OutsideCall : public QObject
{
    Q_OBJECT

  public:
    explicit OutsideCall(Module &module, QObject *parent = nullptr);

    // How long to wait for the answer. Must be set before ask(). For tests.
    void setTimeout(std::chrono::milliseconds timeout);

    // Asks about these options. The question before, if it still waits, gets no answer any more.
    void ask(std::vector<OutsideQuestion::Option> options);
    // Stops waiting. The module goes on until the next ask() or apply(), but nobody hears it.
    void cancel();

  signals:
    // The answer: at most once for each ask(), and never from inside it. It has a value for each
    // option that was asked about, or `known` is false, also when no answer came in time.
    void finished(const hyprconfig::core::OutsideAnswer &answer);

  private:
    void onAnswered(OutsideAnswer answer);

    Module &m_module;
    QTimer *m_timer = nullptr; // child of this object
    std::uint64_t m_number = 0;
    std::size_t m_asked = 0; // how many options
    bool m_running = false;
};

} // namespace hyprconfig::core
