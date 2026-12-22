#pragma once

#include "core/bridge/issuebridge.h"
#include "core/bridge/valueschemabridge.h"
#include "core/schemacatalog.h"
#include "core/schematranslation.h"

#include <cstdint>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QtQml/qqmlregistration.h>
#include <QVariant>
#include <QVariantList>

Q_MOC_INCLUDE("core/bridge/pagebridge.h")
Q_MOC_INCLUDE("core/bridge/targetbridge.h")

namespace hyprconfig::bridge {

class OptionPageBridge;
class OptionSectionBridge;
class TargetBridge;

// `Option` of the bridge (docs/contracts/ui-bridge.md §6): one option of the loaded schema.
//
// For now it shows the schema only. The core does not read the user's files yet, so no option is
// set, in any scope, and the methods of §6.3 and §6.7 that read a scope or edit are not here.
class OptionBridge : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Option)
    QML_UNCREATABLE("Made by the core")

  public:
    enum Apply : std::uint8_t
    {
        Live,
        Reload,
        Restart,
    };
    Q_ENUM(Apply)

    enum Source : std::uint8_t
    {
        FromScope,
        FromGlobal,
        FromDefault,
        FromTarget,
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
    // §6.1 and §6.2
    Q_PROPERTY(QString id READ id CONSTANT)
    Q_PROPERTY(QString title READ title CONSTANT)
    Q_PROPERTY(QString description READ description CONSTANT)
    Q_PROPERTY(QStringList keywords READ keywords CONSTANT)
    Q_PROPERTY(hyprconfig::bridge::OptionPageBridge *page READ page CONSTANT)
    Q_PROPERTY(hyprconfig::bridge::OptionSectionBridge *section READ section CONSTANT)
    Q_PROPERTY(hyprconfig::bridge::TargetBridge *target READ target CONSTANT)
    Q_PROPERTY(hyprconfig::bridge::ValueSchemaBridge *schema READ schema CONSTANT)
    Q_PROPERTY(QStringList scopes READ scopes CONSTANT)
    Q_PROPERTY(Apply applyMode READ applyMode CONSTANT)
    Q_PROPERTY(bool advanced READ advanced CONSTANT)
    Q_PROPERTY(bool sensitive READ sensitive CONSTANT)
    Q_PROPERTY(bool defaultFromTarget READ defaultFromTarget CONSTANT)
    Q_PROPERTY(bool readOnly READ readOnly CONSTANT)
    Q_PROPERTY(bool executes READ executes CONSTANT)
    Q_PROPERTY(bool deprecated READ deprecated CONSTANT)
    Q_PROPERTY(QString deprecationMessage READ deprecationMessage CONSTANT)
    Q_PROPERTY(hyprconfig::bridge::OptionBridge *replacement READ replacement CONSTANT)
    Q_PROPERTY(QString since READ since CONSTANT)
    Q_PROPERTY(QString until READ until CONSTANT)
    Q_PROPERTY(QVariant defaultValue READ defaultValue CONSTANT)
    // §6.3
    Q_PROPERTY(bool inScope READ inScope NOTIFY inScopeChanged)
    Q_PROPERTY(bool isSet READ isSet NOTIFY isSetChanged)
    Q_PROPERTY(QVariant value READ value NOTIFY valueChanged)
    Q_PROPERTY(QVariant effectiveValue READ effectiveValue NOTIFY effectiveValueChanged)
    Q_PROPERTY(Source effectiveSource READ effectiveSource NOTIFY effectiveSourceChanged)
    Q_PROPERTY(QStringList overriddenOn READ overriddenOn NOTIFY overriddenOnChanged)
    Q_PROPERTY(QVariant savedValue READ savedValue NOTIFY savedValueChanged)
    Q_PROPERTY(bool isModified READ isModified NOTIFY isModifiedChanged)
    Q_PROPERTY(bool isModifiedInAnyScope READ isModifiedInAnyScope NOTIFY modifiedScopesChanged)
    Q_PROPERTY(QStringList modifiedScopes READ modifiedScopes NOTIFY modifiedScopesChanged)
    // §6.4
    Q_PROPERTY(bool editable READ editable NOTIFY lockReasonChanged)
    Q_PROPERTY(LockReason lockReason READ lockReason NOTIFY lockReasonChanged)
    Q_PROPERTY(bool resettable READ resettable NOTIFY resettableChanged)
    // §6.5
    Q_PROPERTY(bool hidden READ hidden NOTIFY hiddenChanged)
    Q_PROPERTY(bool disabled READ disabled NOTIFY disabledChanged)
    Q_PROPERTY(QList<hyprconfig::bridge::OptionBridge *> disabledBy READ disabledBy CONSTANT)
    Q_PROPERTY(bool ineffective READ ineffective NOTIFY ineffectiveChanged)
    // §6.6
    Q_PROPERTY(bool invalid READ invalid NOTIFY problemsChanged)
    Q_PROPERTY(QList<hyprconfig::bridge::IssueValue> problems READ problems NOTIFY problemsChanged)

  public:
    // `option` is one of the options of `target`'s schema, and `translation` is the one of
    // `target`. Both outlive this object.
    OptionBridge(const core::schema::Option &option, const core::schema::Translation &translation,
                 TargetBridge *target);

    // The section that lists the option. Called once, before QML sees the option.
    void setSection(OptionSectionBridge *section) { m_section = section; }

    [[nodiscard]] QString id() const;
    [[nodiscard]] QString title() const { return m_schema.title(); }
    [[nodiscard]] QString description() const { return m_schema.description(); }
    [[nodiscard]] QStringList keywords() const { return m_keywords; }
    [[nodiscard]] OptionPageBridge *page() const;
    [[nodiscard]] OptionSectionBridge *section() const { return m_section; }
    [[nodiscard]] TargetBridge *target() const { return m_target; }

    [[nodiscard]] ValueSchemaBridge *schema() { return &m_schema; }
    [[nodiscard]] QStringList scopes() const;
    [[nodiscard]] Apply applyMode() const;
    [[nodiscard]] bool advanced() const { return m_option.advanced; }
    [[nodiscard]] bool sensitive() const { return m_option.sensitive; }
    [[nodiscard]] bool defaultFromTarget() const { return m_option.defaultFromTarget; }
    [[nodiscard]] bool readOnly() const { return m_schema.readOnly(); }
    [[nodiscard]] bool executes() const { return m_schema.executes(); }
    [[nodiscard]] bool deprecated() const { return m_schema.deprecated(); }
    [[nodiscard]] QString deprecationMessage() const { return m_deprecationMessage; }
    [[nodiscard]] OptionBridge *replacement() const;
    [[nodiscard]] QString since() const;
    [[nodiscard]] QString until() const;
    [[nodiscard]] QVariant defaultValue() const { return m_schema.defaultValue(); }

    [[nodiscard]] bool inScope() const { return m_option.global; }
    [[nodiscard]] static bool isSet() { return false; }
    [[nodiscard]] static QVariant value() { return {}; }
    [[nodiscard]] QVariant effectiveValue() const;
    [[nodiscard]] Source effectiveSource() const;
    [[nodiscard]] static QStringList overriddenOn() { return {}; }
    [[nodiscard]] static QVariant savedValue() { return {}; }
    [[nodiscard]] static bool isModified() { return false; }
    [[nodiscard]] static bool isModifiedInAnyScope() { return false; }
    [[nodiscard]] static QStringList modifiedScopes() { return {}; }

    [[nodiscard]] bool editable() const { return lockReason() == NotLocked; }
    // What stays true in every scope comes first: a command is a command on every monitor.
    [[nodiscard]] LockReason lockReason() const;
    [[nodiscard]] bool resettable() const;

    [[nodiscard]] bool hidden() const;
    [[nodiscard]] bool disabled() const;
    [[nodiscard]] QList<OptionBridge *> disabledBy() const;
    [[nodiscard]] bool ineffective() const { return isSet() && disabled(); }

    [[nodiscard]] static bool invalid() { return false; }
    [[nodiscard]] static QList<IssueValue> problems() { return {}; }

    // The node for the part of the value at `path`, or null (§6.7).
    Q_INVOKABLE [[nodiscard]] hyprconfig::bridge::ValueSchemaBridge *
    schemaAt(const QVariantList &path);

  signals:
    void inScopeChanged();
    void isSetChanged();
    void valueChanged();
    void effectiveValueChanged();
    void effectiveSourceChanged();
    void overriddenOnChanged();
    void savedValueChanged();
    void isModifiedChanged();
    void modifiedScopesChanged();
    void lockReasonChanged();
    void resettableChanged();
    void hiddenChanged();
    void disabledChanged();
    void ineffectiveChanged();
    void problemsChanged();

  private:
    [[nodiscard]] bool existsInTarget() const;

    const core::schema::Option &m_option;
    ValueSchemaBridge m_schema;
    QStringList m_keywords;
    QString m_deprecationMessage;
    TargetBridge *m_target;
    OptionSectionBridge *m_section = nullptr;
};

} // namespace hyprconfig::bridge
