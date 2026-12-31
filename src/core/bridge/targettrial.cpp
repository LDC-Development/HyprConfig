// The part of TargetBridge that tries a change before it is saved (docs/contracts/ui-bridge.md
// §8.4): a wrong mode can leave a monitor without a picture, so the change goes away by itself when
// the user does not say in time that they want to keep it. No file is written meanwhile.

#include "core/bridge/targetbridge.h"
#include "core/bridge/targetfiles.h"
#include "core/targetedit.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <Qt>
#include <utility>
#include <variant>
#include <vector>

namespace hyprconfig::bridge {

namespace {

using TakeBack = TargetFiles::TakeBack;

// Often enough to show each second.
constexpr std::chrono::milliseconds kTick{1000};

} // namespace

EditResultValue TargetBridge::tryChanges()
{
    if (m_files == nullptr || m_state.status != Ready) {
        return EditResultValue::refused(core::IssueCode::TargetNotReady);
    }
    if (const auto code = refuseWhileBusy()) {
        return EditResultValue::refused(*code);
    }
    const core::schema::Catalog &catalog = m_loaded->schema.catalog;
    if (std::ranges::none_of(m_loaded->values.modifiedOptions(), [&catalog](std::size_t option) {
            return catalog.options[option].tryFirst;
        })) {
        return EditResultValue::refused(core::IssueCode::NothingToTry);
    }
    if (!m_loaded->values.conflicts().empty()) {
        return EditResultValue::refused(core::IssueCode::UnresolvedConflicts);
    }
    if (m_state.versionState == VersionUntested && !m_state.untestedConfirmed) {
        return EditResultValue::refused(core::IssueCode::UntestedVersion);
    }
    if (!commandsToConfirm().isEmpty()) { // keepTried() saves everything
        return EditResultValue::refused(core::IssueCode::CommandNotConfirmed);
    }
    m_files->outside.cancel(); // endTrial() asks again
    m_files->tryFailed = false;
    m_files->stopTrying = false;
    // As in start().
    QMetaObject::invokeMethod(this, &TargetBridge::runTrial, Qt::QueuedConnection);
    State next = m_state;
    next.busy = true;
    next.trying = true;
    become(std::move(next));
    return {};
}

void TargetBridge::runTrial()
{
    if (!m_files->kept.empty()) {
        // The target adds the new values to those it uses, so what the user kept before would still
        // count where the new ones leave something out.
        m_files->kept.clear();
        m_files->takeBack = TakeBack::BeforeNext;
        m_files->trial.end();
        return;
    }
    auto values = m_files->store.valuesToTry(unsavedChanges());
    if (const auto *refused = std::get_if<std::vector<core::Issue>>(&values)) {
        core::StoreResult result;
        result.issues = *refused;
        endTrial(issuesOf(result));
        return;
    }
    m_files->trial.start(std::move(std::get<std::vector<core::StoredValue>>(values)));
}

void TargetBridge::startCounting(bool ok)
{
    m_files->tryFailed = !ok;
    if (!ok || m_files->stopTrying) {
        m_files->takeBack = TakeBack::AfterTrial;
        m_files->trial.end();
        return;
    }
    m_files->keepUntil.setRemainingTime(m_tryTime, Qt::PreciseTimer);
    m_files->countdown.setTimerType(Qt::PreciseTimer);
    m_files->countdown.start(std::min(kTick, m_tryTime));
    State next = m_state;
    next.trySecondsLeft =
        static_cast<int>(std::chrono::ceil<std::chrono::seconds>(m_tryTime).count());
    become(std::move(next));
}

void TargetBridge::countDown()
{
    // Not one less each time: a tick can come late.
    const auto left = std::chrono::milliseconds(m_files->keepUntil.remainingTime());
    State next = m_state;
    next.trySecondsLeft = static_cast<int>(std::chrono::round<std::chrono::seconds>(left).count());
    if (next.trySecondsLeft == 0) {
        stopTrying();
        return;
    }
    become(std::move(next));
}

EditResultValue TargetBridge::keepTried()
{
    if (!m_state.trying) {
        return EditResultValue::refused(core::IssueCode::NothingToTry);
    }
    // The target has not said that it uses them yet, or the core is taking them back.
    if (!m_files->countdown.isActive()) {
        return EditResultValue::refused(core::IssueCode::Busy);
    }
    m_files->countdown.stop();
    for (const core::ValueChange &change : unsavedChanges()) {
        if (m_loaded->schema.catalog.options[change.option].tryFirst) {
            m_files->kept.insert_or_assign(change.option, change.value);
        }
    }
    // Still busy, so nothing can come between this and the save. tryChanges() has checked what
    // save() would.
    State next = m_state;
    next.trying = false;
    next.trySecondsLeft = 0;
    become(std::move(next));
    start(Operations::Save, [this] { return m_files->store.save(unsavedChanges()); });
    tell([this] { emit tryEnded(true, {}); });
    return {};
}

EditResultValue TargetBridge::stopTrying()
{
    if (!m_state.trying) {
        return EditResultValue::refused(core::IssueCode::NothingToTry);
    }
    m_files->stopTrying = true;
    if (!m_files->countdown.isActive()) {
        return {}; // startCounting() sees it, or the core is taking them back
    }
    m_files->countdown.stop();
    m_files->takeBack = TakeBack::AfterTrial;
    m_files->trial.end();
    State next = m_state;
    next.trySecondsLeft = 0;
    become(std::move(next));
    return {};
}

void TargetBridge::finishTrial(bool ok)
{
    switch (m_files->takeBack) {
    case TakeBack::BeforeNext:
        runTrial();
        return;
    case TakeBack::AfterTrial: {
        QList<IssueValue> issues;
        if (!ok) {
            issues.append(IssueValue::aboutNotTakenBack());
        } else if (m_files->tryFailed) {
            issues.append(IssueValue::about(core::IssueCode::TryFailed));
        }
        endTrial(issues);
        return;
    }
    case TakeBack::Dropped:
        break;
    }
    State next = m_state;
    if (!ok) {
        next.notices.append(IssueValue::aboutNotTakenBack());
    }
    next.busy = false;
    become(std::move(next));
    m_files->watch.checkSoon();
    if (!m_state.busy) {
        askOutside();
    }
}

void TargetBridge::endTrial(const QList<IssueValue> &issues)
{
    State next = m_state;
    next.busy = false;
    next.trying = false;
    next.trySecondsLeft = 0;
    become(std::move(next), [this, issues] { emit tryEnded(false, issues); });
    // As in finish().
    m_files->watch.checkSoon();
    if (!m_state.busy) {
        askOutside();
    }
}

bool TargetBridge::hasUntried() const
{
    const std::vector<core::ValueChange> changes = unsavedChanges();
    return std::ranges::any_of(changes, [this](const core::ValueChange &change) {
        if (!m_loaded->schema.catalog.options[change.option].tryFirst) {
            return false;
        }
        const auto kept = m_files->kept.find(change.option);
        return kept == m_files->kept.end() || !core::schema::sameValue(kept->second, change.value);
    });
}

void TargetBridge::takeBackDropped()
{
    if (m_files == nullptr || m_state.busy) {
        return;
    }
    const core::schema::OptionValues &values = m_loaded->values;
    if (std::ranges::all_of(m_files->kept, [&values](const auto &kept) {
            return values.isModified(kept.first, {});
        })) {
        return;
    }
    // With the others, if there are any: the target goes back to its files, so they have to be
    // tried again.
    m_files->kept.clear();
    m_files->outside.cancel();
    m_files->takeBack = TakeBack::Dropped;
    m_files->trial.end();
    State next = m_state;
    next.busy = true;
    become(std::move(next));
}

} // namespace hyprconfig::bridge
