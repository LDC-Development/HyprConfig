#include "core/bridge/conflictbridge.h"

#include "core/bridge/optionbridge.h"
#include "core/bridge/qmlvalue.h"
#include "core/bridge/targetbridge.h"

#include <string_view>
#include <utility>

namespace hyprconfig::bridge {

namespace schema = core::schema;

ConflictBridge::ConflictBridge(schema::ValueConflict conflict, TargetBridge *target)
    : QObject(target), m_conflict(std::move(conflict)), m_target(target)
{
    update();
}

bool ConflictBridge::isAbout(const schema::ValueConflict &conflict) const
{
    return conflict.option == m_conflict.option && conflict.monitor == m_conflict.monitor;
}

ConflictBridge::State ConflictBridge::update()
{
    const schema::OptionValues &values = m_target->values();
    return std::exchange(m_state, {
                                      .mine = values.value(m_conflict.option, m_conflict.monitor),
                                      .theirs = values.saved(m_conflict.option, m_conflict.monitor),
                                  });
}

void ConflictBridge::tellChanges(const State &before, const State &now)
{
    if ((before.mine == nullptr) != (now.mine == nullptr)) {
        emit mineSetChanged();
    }
    if (!schema::sameValue(before.mine, now.mine)) {
        emit mineChanged();
    }
    if ((before.theirs == nullptr) != (now.theirs == nullptr)) {
        emit theirsSetChanged();
    }
    if (!schema::sameValue(before.theirs, now.theirs)) {
        emit theirsChanged();
    }
}

OptionBridge *ConflictBridge::option() const
{
    return m_target->optionAt(m_conflict.option);
}

QString ConflictBridge::scopeMonitor() const
{
    return toQString(m_conflict.monitor);
}

QVariant ConflictBridge::mine() const
{
    return option()->forQml(m_state.mine);
}

QVariant ConflictBridge::theirs() const
{
    return option()->forQml(m_state.theirs);
}

EditResultValue ConflictBridge::resolve(bool keepMine)
{
    return option()->change([this, keepMine](schema::OptionValues &values, std::string_view) {
        return values.resolve(m_conflict.option, m_conflict.monitor, keepMine);
    });
}

} // namespace hyprconfig::bridge
