#pragma once

#include "core/module.h"

#include <chrono>
#include <cstdint>
#include <QObject>
#include <vector>

class QTimer;

namespace hyprconfig::core {

// Has a module try a change before any file has it, one after the other, and gives up on an answer
// that does not come (docs/contracts/module-interface.md §5.4). There is one for each module, in
// the same thread. The module outlives it.
class TrialCall : public QObject
{
    Q_OBJECT

  public:
    explicit TrialCall(Module &module, QObject *parent = nullptr);

    // How long to wait for each answer. Must be set before start(). For tests.
    void setTimeout(std::chrono::milliseconds timeout);

    // Has the target use these values, and then started() says whether it does. Not while a call
    // has no answer.
    void start(std::vector<StoredValue> values);
    // Has the target go back to what its files say, and then ended() says whether it did. After
    // started(), whatever it said.
    void end();

  signals:
    // The answers: one for each call, and never from inside it. False without one in time.
    void started(bool ok);
    void ended(bool ok);

  private:
    enum class Call : std::uint8_t
    {
        None,
        Start,
        End,
    };

    void onAnswer(Call call, std::uint64_t number, bool ok);

    Module &m_module;
    QTimer *m_timer = nullptr; // child of this object
    std::uint64_t m_number = 0;
    Call m_waiting = Call::None;
};

} // namespace hyprconfig::core
