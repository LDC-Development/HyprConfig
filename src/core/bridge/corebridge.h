#pragma once

#include "core/bridge/commandchoicebridge.h"
#include "core/bridge/keyboardbridge.h"
#include "core/bridge/targetbridge.h"
#include "core/installedprograms.h"
#include "core/keyboardnames.h"
#include "core/monitors.h"

#include <chrono>
#include <memory>
#include <optional>
#include <QColor>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QtQml/qqmlregistration.h>
#include <QVariant>
#include <QVariantList>
#include <vector>

class QJSEngine;
class QQmlEngine;
class QTimer;

namespace hyprconfig::bridge {

// `Core` of the bridge (docs/contracts/ui-bridge.md §4), the singleton through which QML reaches
// everything else.
class CoreBridge : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Core)
    QML_SINGLETON
    Q_PROPERTY(int bridgeVersion READ bridgeVersion CONSTANT)
    Q_PROPERTY(QList<hyprconfig::bridge::TargetBridge *> targets READ targets CONSTANT)
    Q_PROPERTY(bool hasUnsavedChanges READ hasUnsavedChanges NOTIFY hasUnsavedChangesChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(QStringList connectedMonitors READ connectedMonitors NOTIFY connectedMonitorsChanged)
    Q_PROPERTY(bool monitorsKnown READ monitorsKnown NOTIFY monitorsKnownChanged)
    Q_PROPERTY(QString language READ language CONSTANT)
    Q_PROPERTY(QList<hyprconfig::bridge::KeyboardLayoutValue> keyboardLayouts READ keyboardLayouts
                   CONSTANT)
    Q_PROPERTY(QList<hyprconfig::bridge::KeyboardOptionGroupValue> keyboardOptions READ
                   keyboardOptions CONSTANT)

  public:
    // The one Core that QML gets while it exists (§2.1). It must be made before any QML is loaded,
    // and outlive the engine. `targets` are in the order the UI shows them. `language` is the
    // locale of the translations they were made with, such as "pt_BR"; empty for English.
    // `programs` is where the ones to pick from are, for this object and for every target.
    explicit CoreBridge(std::vector<std::unique_ptr<TargetBridge>> targets, QString language = {},
                        core::ProgramPlaces programs = {});
    ~CoreBridge() override;
    CoreBridge(const CoreBridge &) = delete;
    CoreBridge &operator=(const CoreBridge &) = delete;
    CoreBridge(CoreBridge &&) = delete;
    CoreBridge &operator=(CoreBridge &&) = delete;

    // The monitors that Hyprland has now, for this object and for every target. Until the first
    // call, they are not known.
    void setConnectedMonitors(const core::ConnectedMonitors &monitors);

    // Whether the user is using the app's window. Each time they come back to it, every target asks
    // again what is set outside HyprConfig (§6.8), once they have stayed for kComeBackTime: with
    // the focus following the pointer, they can also just pass by.
    void setWindowActive(bool active);
    static constexpr std::chrono::milliseconds kComeBackTime{500};

    // Called by the QML engine.
    static CoreBridge *create(QQmlEngine *engine, QJSEngine *scriptEngine);

    [[nodiscard]] static int bridgeVersion() { return 1; }
    [[nodiscard]] QList<TargetBridge *> targets() const;
    [[nodiscard]] bool hasUnsavedChanges() const;
    [[nodiscard]] bool busy() const;
    [[nodiscard]] QStringList connectedMonitors() const { return m_connectedMonitors; }
    [[nodiscard]] bool monitorsKnown() const { return m_monitorsKnown; }
    [[nodiscard]] QString language() const { return m_language; }
    [[nodiscard]] QList<KeyboardLayoutValue> keyboardLayouts();
    [[nodiscard]] QList<KeyboardOptionGroupValue> keyboardOptions();

    Q_INVOKABLE [[nodiscard]] hyprconfig::bridge::TargetBridge *target(const QString &id) const;
    Q_INVOKABLE [[nodiscard]] static QVariant valueAt(const QVariant &value,
                                                      const QVariantList &path);
    // Reads their files each time, so one that was just installed is there too (§4.2).
    Q_INVOKABLE [[nodiscard]] QList<hyprconfig::bridge::CommandChoiceValue>
    installedPrograms() const;
    // An invalid color for a text that is not #RRGGBBAA.
    Q_INVOKABLE [[nodiscard]] static QColor toColor(const QString &value);
    Q_INVOKABLE [[nodiscard]] static QString fromColor(const QColor &c, bool alpha);

  signals:
    void hasUnsavedChangesChanged();
    void busyChanged();
    void connectedMonitorsChanged();
    void monitorsKnownChanged();

  private:
    static CoreBridge *s_instance;

    void tellUnsavedChanges();
    void tellBusy();
    // The keyboard layouts of the system, read the first time that they are asked for (§4.1).
    const core::KeyboardNames &keyboardNames();

    std::vector<std::unique_ptr<TargetBridge>> m_targets;
    QTimer *m_comeBack = nullptr; // child of this object
    bool m_wasLeft = false;
    QString m_language;
    core::ProgramPlaces m_programs;
    QStringList m_connectedMonitors;
    bool m_monitorsKnown = false;
    std::optional<core::KeyboardNames> m_keyboard;
    // When QML was last told.
    bool m_hadUnsavedChanges = false;
    bool m_wasBusy = false;
};

} // namespace hyprconfig::bridge
