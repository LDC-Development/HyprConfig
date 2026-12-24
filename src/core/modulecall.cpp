#include "core/modulecall.h"

#include <QTimer>
#include <utility>

namespace hyprconfig::core {

namespace {

constexpr std::chrono::seconds kDefaultTimeout{5};

} // namespace

ModuleCall::ModuleCall(Module &module, QObject *parent)
    : QObject(parent), m_module(module), m_timer(new QTimer(this))
{
    m_timer->setSingleShot(true);
    m_timer->setInterval(kDefaultTimeout);
    connect(m_timer, &QTimer::timeout, this, [this] {
        onApplied({
            .number = m_number,
            .reload = ReloadResult::Failed,
            .needRestart = {},
            .notices = {},
        });
    });
    // Queued, so that a module that answers from inside apply() does no harm.
    connect(&m_module, &Module::applied, this, &ModuleCall::onApplied, Qt::QueuedConnection);
}

void ModuleCall::setTimeout(std::chrono::milliseconds timeout)
{
    m_timer->setInterval(timeout);
}

bool ModuleCall::start(SaveReport report)
{
    if (m_running) {
        return false;
    }
    m_running = true;
    report.number = ++m_number;
    m_timer->start();
    m_module.apply(report);
    return true;
}

void ModuleCall::onApplied(const ApplyResult &result)
{
    // Late, or a second one.
    if (!m_running || result.number != m_number) {
        return;
    }
    m_running = false;
    m_timer->stop();
    emit finished(result);
}

} // namespace hyprconfig::core
