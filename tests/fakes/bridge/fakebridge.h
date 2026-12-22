#pragma once

// Test-only stand-ins for the bridge's Core, Target and Option (docs/contracts/ui-bridge.md §4 to
// §6), in the QML module HyprConfig.Core, so the controls in qml/controls/ can be tested before
// the real bridge exists. Not part of the app: only tests link this.
//
// What the fake does: one global scope, values kept in memory, edits validated with the core's
// own checks (through FakeValueSchema), x-when evaluated, read-only and command fields refused.
// What it does not do: monitor scopes, saving, files, migrations or conflicts. Those belong to
// the real bridge.
//
// FakeBridge is the test's way in: it builds options from schema nodes. It is not part of the
// contract, and controls never use it.

#include "fakeschema.h"

#include <memory>
#include <optional>
#include <QColor>
#include <QObject>
#include <QQmlEngine>
#include <QString>
#include <QStringList>
#include <QtQml/qqmlregistration.h>
#include <QVariant>
#include <vector>

namespace hyprconfig::testing {

class FakeOption;
class FakeBridge;

class FakeTarget : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Target)
    QML_UNCREATABLE("Made by the core")

  public:
    enum Status : std::uint8_t
    {
        Detecting,
        Loading,
        Ready,
        Unsupported,
        Failed
    };
    Q_ENUM(Status)

  private:
    Q_PROPERTY(QString id READ id CONSTANT)
    Q_PROPERTY(QString title READ title CONSTANT)
    Q_PROPERTY(Status status READ status NOTIFY statusChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(QString scopeMonitor READ scopeMonitor CONSTANT)
    Q_PROPERTY(bool hasMonitorScope READ hasMonitorScope CONSTANT)
    Q_PROPERTY(bool hasUnsavedChanges READ hasUnsavedChanges NOTIFY valuesChanged)

  public:
    explicit FakeTarget(FakeBridge *bridge);

    [[nodiscard]] QString id() const { return QStringLiteral("example_shell"); }
    [[nodiscard]] QString title() const { return QStringLiteral("Example Shell"); }
    [[nodiscard]] Status status() const { return m_status; }
    [[nodiscard]] bool busy() const { return m_busy; }
    [[nodiscard]] QString scopeMonitor() const { return {}; }
    [[nodiscard]] bool hasMonitorScope() const { return false; }
    [[nodiscard]] bool hasUnsavedChanges() const;

    Q_INVOKABLE [[nodiscard]] hyprconfig::testing::FakeOption *option(const QString &id) const;

    void setBusy(bool busy);
    void setStatus(Status status);
    // Every option's state may depend on another one (x-when), so any edit refreshes them all.
    void notifyValuesChanged();

  signals:
    void statusChanged();
    void busyChanged();
    void valuesChanged();

  private:
    FakeBridge *m_bridge;
    Status m_status = Ready;
    bool m_busy = false;
};

class FakeOption : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Option)
    QML_UNCREATABLE("Made by the core")

  public:
    enum Apply : std::uint8_t
    {
        Live,
        Reload,
        Restart
    };
    Q_ENUM(Apply)
    enum Source : std::uint8_t
    {
        FromScope,
        FromGlobal,
        FromDefault,
        FromTarget
    };
    Q_ENUM(Source)
    enum LockReason : std::uint8_t
    {
        NotLocked,
        ReadOnly,
        Command,
        NotInScope,
        NotAvailable,
        TargetNotReady,
    };
    Q_ENUM(LockReason)

  private:
    // §6.1 and §6.2: constant.
    Q_PROPERTY(QString id READ id CONSTANT)
    Q_PROPERTY(QString title READ title CONSTANT)
    Q_PROPERTY(QString description READ description CONSTANT)
    Q_PROPERTY(QStringList keywords READ keywords CONSTANT)
    Q_PROPERTY(hyprconfig::testing::FakeTarget *target READ target CONSTANT)
    Q_PROPERTY(hyprconfig::testing::FakeValueSchema *schema READ schema CONSTANT)
    Q_PROPERTY(QStringList scopes READ scopes CONSTANT)
    Q_PROPERTY(Apply applyMode READ applyMode CONSTANT)
    Q_PROPERTY(bool advanced READ advanced CONSTANT)
    Q_PROPERTY(bool sensitive READ sensitive CONSTANT)
    Q_PROPERTY(bool defaultFromTarget READ defaultFromTarget CONSTANT)
    Q_PROPERTY(bool readOnly READ readOnly CONSTANT)
    Q_PROPERTY(bool executes READ executes CONSTANT)
    Q_PROPERTY(bool deprecated READ deprecated CONSTANT)
    Q_PROPERTY(QString deprecationMessage READ deprecationMessage CONSTANT)
    Q_PROPERTY(QVariant defaultValue READ defaultValue CONSTANT)
    // §6.3 to §6.6: change with every edit.
    Q_PROPERTY(bool inScope READ inScope CONSTANT)
    Q_PROPERTY(bool isSet READ isSet NOTIFY stateChanged)
    Q_PROPERTY(QVariant value READ value NOTIFY stateChanged)
    Q_PROPERTY(QVariant effectiveValue READ effectiveValue NOTIFY stateChanged)
    Q_PROPERTY(Source effectiveSource READ effectiveSource NOTIFY stateChanged)
    Q_PROPERTY(QStringList overriddenOn READ overriddenOn CONSTANT)
    Q_PROPERTY(QVariant savedValue READ savedValue NOTIFY stateChanged)
    Q_PROPERTY(bool isModified READ isModified NOTIFY stateChanged)
    Q_PROPERTY(bool isModifiedInAnyScope READ isModified NOTIFY stateChanged)
    Q_PROPERTY(QStringList modifiedScopes READ modifiedScopes NOTIFY stateChanged)
    Q_PROPERTY(bool editable READ editable NOTIFY stateChanged)
    Q_PROPERTY(LockReason lockReason READ lockReason NOTIFY stateChanged)
    Q_PROPERTY(bool resettable READ resettable NOTIFY stateChanged)
    Q_PROPERTY(bool hidden READ hidden CONSTANT)
    Q_PROPERTY(bool disabled READ disabled NOTIFY stateChanged)
    Q_PROPERTY(QList<hyprconfig::testing::FakeOption *> disabledBy READ disabledBy CONSTANT)
    Q_PROPERTY(bool ineffective READ ineffective NOTIFY stateChanged)
    Q_PROPERTY(bool invalid READ invalid NOTIFY stateChanged)
    Q_PROPERTY(QVariantList problems READ problems NOTIFY stateChanged)

  public:
    struct Spec
    {
        QString id;
        std::unique_ptr<FakeValueSchema> schema;
        QStringList scopes{QStringLiteral("global")};
        QStringList keywords;
        Apply applyMode = Live;
        bool advanced = false;
        bool sensitive = false;
        bool defaultFromTarget = false;
        QString deprecationMessage;
        std::optional<core::json::Value> when; // the raw x-when condition
        QVariant saved;                        // invalid: the files do not set it
    };

    FakeOption(Spec spec, FakeTarget *target);
    ~FakeOption() override;
    FakeOption(const FakeOption &) = delete;
    FakeOption &operator=(const FakeOption &) = delete;
    FakeOption(FakeOption &&) = delete;
    FakeOption &operator=(FakeOption &&) = delete;

    [[nodiscard]] QString id() const { return m_id; }
    [[nodiscard]] QString title() const { return m_schema->title(); }
    [[nodiscard]] QString description() const { return m_schema->description(); }
    [[nodiscard]] QStringList keywords() const { return m_keywords; }
    [[nodiscard]] FakeTarget *target() const { return m_target; }
    [[nodiscard]] FakeValueSchema *schema() const { return m_schema.get(); }
    [[nodiscard]] QStringList scopes() const { return m_scopes; }
    [[nodiscard]] Apply applyMode() const { return m_applyMode; }
    [[nodiscard]] bool advanced() const { return m_advanced; }
    [[nodiscard]] bool sensitive() const { return m_sensitive; }
    [[nodiscard]] bool defaultFromTarget() const { return m_defaultFromTarget; }
    [[nodiscard]] bool readOnly() const { return m_schema->readOnly(); }
    [[nodiscard]] bool executes() const { return m_schema->executes(); }
    [[nodiscard]] bool deprecated() const { return m_schema->deprecated(); }
    [[nodiscard]] QString deprecationMessage() const { return m_deprecationMessage; }
    [[nodiscard]] QVariant defaultValue() const { return m_schema->defaultValue(); }

    [[nodiscard]] bool inScope() const;
    [[nodiscard]] bool isSet() const { return m_current.isValid(); }
    [[nodiscard]] QVariant value() const { return m_current; }
    [[nodiscard]] QVariant effectiveValue() const;
    [[nodiscard]] Source effectiveSource() const;
    [[nodiscard]] QStringList overriddenOn() const { return {}; }
    [[nodiscard]] QVariant savedValue() const { return m_saved; }
    [[nodiscard]] bool isModified() const;
    [[nodiscard]] QStringList modifiedScopes() const;
    [[nodiscard]] bool editable() const { return lockReason() == NotLocked; }
    [[nodiscard]] LockReason lockReason() const;
    [[nodiscard]] bool resettable() const;
    [[nodiscard]] bool hidden() const { return false; }
    [[nodiscard]] bool disabled() const;
    [[nodiscard]] QList<FakeOption *> disabledBy() const;
    [[nodiscard]] bool ineffective() const { return disabled() && isSet(); }
    [[nodiscard]] bool invalid() const { return !problems().isEmpty(); }
    [[nodiscard]] QVariantList problems() const;

    // §6.7. Values are copies; these are the only way to change one.
    Q_INVOKABLE hyprconfig::testing::EditResult set(const QVariant &value);
    Q_INVOKABLE hyprconfig::testing::EditResult setAt(const QVariantList &path,
                                                      const QVariant &value);
    Q_INVOKABLE hyprconfig::testing::EditResult reset();
    Q_INVOKABLE hyprconfig::testing::EditResult revert();
    Q_INVOKABLE [[nodiscard]] hyprconfig::testing::FakeValueSchema *
    schemaAt(const QVariantList &path) const;

  signals:
    void stateChanged();

  private:
    [[nodiscard]] std::optional<IssueCodes::Code> lockIssue(const FakeValueSchema &node) const;
    [[nodiscard]] bool conditionHolds(const core::json::Value &condition) const;
    void collectRefs(const core::json::Value &condition, QStringList &ids) const;
    void store(QVariant value);

    QString m_id;
    std::unique_ptr<FakeValueSchema> m_schema;
    QStringList m_scopes;
    QStringList m_keywords;
    Apply m_applyMode;
    bool m_advanced;
    bool m_sensitive;
    bool m_defaultFromTarget;
    QString m_deprecationMessage;
    std::optional<core::json::Value> m_when;
    QVariant m_saved;
    QVariant m_current;
    FakeTarget *m_target;
};

// The QML singleton `Core` (§2, §4): the pure helpers the controls may call.
class FakeCore : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Core)
    QML_SINGLETON
    Q_PROPERTY(int bridgeVersion READ bridgeVersion CONSTANT)
    Q_PROPERTY(bool hasUnsavedChanges READ hasUnsavedChanges CONSTANT)
    Q_PROPERTY(bool busy READ busy CONSTANT)
    Q_PROPERTY(QStringList connectedMonitors READ connectedMonitors CONSTANT)
    Q_PROPERTY(bool monitorsKnown READ monitorsKnown CONSTANT)
    Q_PROPERTY(QString language READ language CONSTANT)

  public:
    using QObject::QObject;

    [[nodiscard]] int bridgeVersion() const { return 1; }
    [[nodiscard]] bool hasUnsavedChanges() const { return false; }
    [[nodiscard]] bool busy() const { return false; }
    [[nodiscard]] QStringList connectedMonitors() const
    {
        return {QStringLiteral("DP-1"), QStringLiteral("HDMI-A-1")};
    }
    [[nodiscard]] bool monitorsKnown() const { return true; }
    [[nodiscard]] QString language() const { return {}; }

    Q_INVOKABLE [[nodiscard]] static QVariant valueAt(const QVariant &value,
                                                      const QVariantList &path);
    Q_INVOKABLE [[nodiscard]] static QColor toColor(const QString &value);
    Q_INVOKABLE [[nodiscard]] static QString fromColor(const QColor &color, bool alpha);
};

// Test helper, not part of the bridge: builds options for the tests.
class FakeBridge : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(FakeBridge)
    QML_SINGLETON
    Q_PROPERTY(hyprconfig::testing::FakeTarget *target READ target CONSTANT)

  public:
    FakeBridge();
    ~FakeBridge() override;
    FakeBridge(const FakeBridge &) = delete;
    FakeBridge &operator=(const FakeBridge &) = delete;
    FakeBridge(FakeBridge &&) = delete;
    FakeBridge &operator=(FakeBridge &&) = delete;

    [[nodiscard]] FakeTarget *target() const { return m_target.get(); }

    // Builds an option from a schema node written as a JavaScript object, as it would appear
    // under "options" in a schema file. `saved` is the value in the user's files (undefined: not
    // set). Returns null when the core refuses the node; the test then fails on it.
    Q_INVOKABLE hyprconfig::testing::FakeOption *
    makeOption(const QString &id, const QVariantMap &node, const QVariant &saved = {});
    // The same for an option of tests/data/schemas/example_shell/1.0.json.
    Q_INVOKABLE hyprconfig::testing::FakeOption *exampleOption(const QString &id,
                                                               const QVariant &saved = {});
    Q_INVOKABLE void setBusy(bool busy);

    [[nodiscard]] FakeOption *find(const QString &id) const;
    [[nodiscard]] bool anyModified() const;

  private:
    FakeOption *build(const QString &id, const core::json::Value &node,
                      const core::schema::Definitions &definitions, const QVariant &saved);

    std::unique_ptr<FakeTarget> m_target;
    std::vector<std::unique_ptr<FakeOption>> m_options;
};

} // namespace hyprconfig::testing
