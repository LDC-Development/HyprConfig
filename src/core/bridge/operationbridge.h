#pragma once

#include "core/backupstore.h"
#include "core/bridge/issuebridge.h"

#include <cstdint>
#include <QDateTime>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QtQml/qqmlregistration.h>

// `Operation`, `operationResult` and `Backup` of the bridge (docs/contracts/ui-bridge.md §8.3 and
// §9.3).
namespace hyprconfig::bridge {

namespace Operations {
Q_NAMESPACE
QML_NAMED_ELEMENT(Operation)

// core::BackupReason for QML: the same names, in the same order.
enum Kind : std::uint8_t
{
    Save,
    Restore,
    Migrate,
};
Q_ENUM_NS(Kind)

// core::StoreOutcome for QML: the same names, in the same order.
enum Outcome : std::uint8_t
{
    Done,
    NeedsConfirmation,
    ChangedOnDisk,
    Failed,
};
Q_ENUM_NS(Outcome)

// core::ReloadResult for QML, in the same order.
enum Reload : std::uint8_t
{
    ReloadNotNeeded,
    ReloadDone,
    ReloadFailed,
};
Q_ENUM_NS(Reload)
} // namespace Operations

class OperationResultValue
{
    Q_GADGET
    QML_VALUE_TYPE(operationResult)
    Q_PROPERTY(hyprconfig::bridge::Operations::Kind operation MEMBER operation)
    Q_PROPERTY(hyprconfig::bridge::Operations::Outcome outcome MEMBER outcome)
    Q_PROPERTY(QList<hyprconfig::bridge::IssueValue> issues MEMBER issues)
    Q_PROPERTY(QString backupId MEMBER backupId)
    Q_PROPERTY(hyprconfig::bridge::Operations::Reload reload MEMBER reload)
    Q_PROPERTY(bool restartNeeded MEMBER restartNeeded)

  public:
    Operations::Kind operation = Operations::Save;
    Operations::Outcome outcome = Operations::Failed;
    QList<IssueValue> issues; // with Done, only notes such as a reload that failed
    QString backupId;         // empty when nothing was written
    Operations::Reload reload = Operations::ReloadNotNeeded;
    bool restartNeeded = false; // the operation added options to Target.restartOptions
};

class BackupBridge : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Backup)
    QML_UNCREATABLE("Made by the core")
    Q_PROPERTY(QString id READ id CONSTANT)
    Q_PROPERTY(QDateTime time READ time CONSTANT)
    Q_PROPERTY(Reason reason READ reason CONSTANT)
    Q_PROPERTY(QStringList files READ files CONSTANT)

  public:
    // core::BackupReason for QML: the same names, in the same order.
    enum Reason : std::uint8_t
    {
        Save,
        Restore,
        Migrate,
    };
    Q_ENUM(Reason)

    explicit BackupBridge(const core::BackupInfo &backup, QObject *parent = nullptr);

    [[nodiscard]] QString id() const { return m_id; }
    [[nodiscard]] QDateTime time() const { return m_time; }
    [[nodiscard]] Reason reason() const { return m_reason; }
    [[nodiscard]] QStringList files() const { return m_files; }

  private:
    QString m_id;
    QDateTime m_time;
    Reason m_reason;
    QStringList m_files; // display names
};

} // namespace hyprconfig::bridge
