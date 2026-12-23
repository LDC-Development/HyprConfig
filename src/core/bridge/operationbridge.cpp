#include "core/bridge/operationbridge.h"

#include "core/bridge/qmlvalue.h"

#include <chrono>

namespace hyprconfig::bridge {

BackupBridge::BackupBridge(const core::BackupInfo &backup, QObject *parent)
    : QObject(parent), m_id(toQString(backup.id)),
      m_time(
          QDateTime::fromStdTimePoint(std::chrono::floor<std::chrono::milliseconds>(backup.time))),
      m_reason(static_cast<Reason>(backup.reason))
{
    m_files.reserve(static_cast<qsizetype>(backup.files.size()));
    for (const core::BackupFile &file : backup.files) {
        m_files.append(displayName(file.path));
    }
}

} // namespace hyprconfig::bridge
