#include "core/trialcall.h"

#include <QTimer>
#include <utility>

namespace hyprconfig::core {

namespace {

constexpr std::chrono::seconds kDefaultTimeout{5};

} // namespace

TrialCall::TrialCall(Module &module, QObject *parent)
    : QObject(parent), m_module(module), m_timer(new QTimer(this))
{
    m_timer->setSingleShot(true);
    m_timer->setInterval(kDefaultTimeout);
    connect(m_timer, &QTimer::timeout, this, [this] { onAnswer(m_waiting, m_number, false); });
    // Queued, so that a module that answers from inside a call does no harm.
    connect(
        &m_module, &Module::tried, this,
        [this](std::uint64_t number, bool ok) { onAnswer(Call::Start, number, ok); },
        Qt::QueuedConnection);
    connect(
        &m_module, &Module::trialEnded, this,
        [this](std::uint64_t number, bool ok) { onAnswer(Call::End, number, ok); },
        Qt::QueuedConnection);
}

void TrialCall::setTimeout(std::chrono::milliseconds timeout)
{
    m_timer->setInterval(timeout);
}

void TrialCall::start(std::vector<StoredValue> values)
{
    m_waiting = Call::Start;
    m_timer->start();
    m_module.tryValues({.number = ++m_number, .values = std::move(values)});
}

void TrialCall::end()
{
    m_waiting = Call::End;
    m_timer->start();
    m_module.endTrial(m_number);
}

void TrialCall::onAnswer(Call call, std::uint64_t number, bool ok)
{
    // Late, or a second one.
    if (call == Call::None || call != m_waiting || number != m_number) {
        return;
    }
    m_waiting = Call::None;
    m_timer->stop();
    if (call == Call::Start) {
        emit started(ok);
    } else {
        emit ended(ok);
    }
}

} // namespace hyprconfig::core
