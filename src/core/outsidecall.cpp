#include "core/outsidecall.h"

#include <QTimer>
#include <utility>

namespace hyprconfig::core {

namespace {

constexpr std::chrono::seconds kDefaultTimeout{10};

} // namespace

OutsideCall::OutsideCall(Module &module, QObject *parent)
    : QObject(parent), m_module(module), m_timer(new QTimer(this))
{
    m_timer->setSingleShot(true);
    m_timer->setInterval(kDefaultTimeout);
    connect(m_timer, &QTimer::timeout, this, [this] {
        OutsideAnswer none;
        none.number = m_number;
        onAnswered(std::move(none));
    });
    // Queued, so that a module that answers from inside askOutside() does no harm.
    connect(&m_module, &Module::outsideAnswered, this, &OutsideCall::onAnswered,
            Qt::QueuedConnection);
}

void OutsideCall::setTimeout(std::chrono::milliseconds timeout)
{
    m_timer->setInterval(timeout);
}

void OutsideCall::ask(std::vector<OutsideQuestion::Option> options)
{
    m_running = true;
    m_asked = options.size();
    m_timer->start();
    m_module.askOutside({.number = ++m_number, .options = std::move(options)});
}

void OutsideCall::cancel()
{
    m_running = false;
    m_timer->stop();
}

void OutsideCall::onAnswered(OutsideAnswer answer)
{
    // Late, or a second one.
    if (!m_running || answer.number != m_number) {
        return;
    }
    cancel();
    if (!answer.known || answer.values.size() != m_asked) {
        answer.known = false;
        answer.values.clear();
    }
    emit finished(answer);
}

} // namespace hyprconfig::core
