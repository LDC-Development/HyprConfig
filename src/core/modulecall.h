#pragma once

#include "core/module.h"

#include <chrono>
#include <cstdint>
#include <QObject>

class QTimer;

namespace hyprconfig::core {

// Tells a module about one save after the other, and gives up on an answer that does not come
// (docs/contracts/module-interface.md §5.2). There is one for each module, in the same thread. The
// module outlives it.
class ModuleCall : public QObject
{
    Q_OBJECT

  public:
    explicit ModuleCall(Module &module, QObject *parent = nullptr);

    // How long to wait for the answer. Must be set before start(). For tests.
    void setTimeout(std::chrono::milliseconds timeout);

    // Sends the report, with a number of its own in place of the one it has. False, and nothing
    // happens, while the last call has no answer.
    bool start(SaveReport report);

    [[nodiscard]] bool isRunning() const { return m_running; }

  signals:
    // The answer: once for each start(), and never from inside it. Without one in time, the reload
    // counts as failed. The saved files stay as they are in any case.
    void finished(const hyprconfig::core::ApplyResult &result);

  private:
    void onApplied(const ApplyResult &result);

    Module &m_module;
    QTimer *m_timer = nullptr; // child of this object
    std::uint64_t m_number = 0;
    bool m_running = false;
};

} // namespace hyprconfig::core
