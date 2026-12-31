#pragma once

#include "core/bridge/issuebridge.h"
#include "core/bridge/valueschemabridge.h"
#include "core/issue.h"
#include "core/optionvalues.h"
#include "core/schemacatalog.h"
#include "core/schematranslation.h"
#include "core/valueedit.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QtQml/qqmlregistration.h>
#include <QVariant>
#include <QVariantList>
#include <string_view>
#include <vector>

Q_MOC_INCLUDE("core/bridge/pagebridge.h")
Q_MOC_INCLUDE("core/bridge/targetbridge.h")

namespace hyprconfig::bridge {

class OptionPageBridge;
class OptionSectionBridge;
class TargetBridge;

// `Option` of the bridge (docs/contracts/ui-bridge.md §6): one option of the loaded schema.
//
// What the current scope shows is read from the target's values (core/optionvalues.h) and kept in a
// State, which says what changed since QML last read it: a signal is for a real change only (§14).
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
        FromOutside,
        FromDefault,
        FromTarget,
        NotSetHere,
    };
    Q_ENUM(Source)

    // What sets the option outside HyprConfig (§6.8).
    enum Outside : std::uint8_t
    {
        NotSetOutside,
        SetOutside,
        OutsideUnknown,
    };
    Q_ENUM(Outside)

    enum LockReason : std::uint8_t
    {
        NotLocked,
        ReadOnly,
        Command,
        NotInScope,
        NotAvailable,
        TargetNotReady,
        FileReadOnly,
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
    Q_PROPERTY(bool tryFirst READ tryFirst CONSTANT)
    Q_PROPERTY(bool joins READ joins CONSTANT)
    // §6.3
    Q_PROPERTY(bool inScope READ inScope NOTIFY inScopeChanged)
    Q_PROPERTY(bool isSet READ isSet NOTIFY isSetChanged)
    Q_PROPERTY(QVariant value READ value NOTIFY valueChanged)
    Q_PROPERTY(QVariant effectiveValue READ effectiveValue NOTIFY effectiveValueChanged)
    Q_PROPERTY(Source effectiveSource READ effectiveSource NOTIFY effectiveSourceChanged)
    Q_PROPERTY(Outside outside READ outside NOTIFY outsideChanged)
    Q_PROPERTY(QVariant outsideValue READ outsideValue NOTIFY outsideValueChanged)
    Q_PROPERTY(bool itemsOutsideKnown READ itemsOutsideKnown NOTIFY itemsOutsideChanged)
    Q_PROPERTY(QVariantList itemsOutside READ itemsOutside NOTIFY itemsOutsideChanged)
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
    Q_PROPERTY(QString disabledHint READ disabledHint CONSTANT)
    Q_PROPERTY(bool ineffective READ ineffective NOTIFY ineffectiveChanged)
    // §6.6
    Q_PROPERTY(bool invalid READ invalid NOTIFY problemsChanged)
    Q_PROPERTY(QList<hyprconfig::bridge::IssueValue> problems READ problems NOTIFY problemsChanged)

  public:
    // What the current scope shows.
    struct State
    {
        core::schema::SharedValue value;
        core::schema::SharedValue saved;
        core::schema::EffectiveValue effective;
        core::schema::OutsideValue outside;
        QStringList overriddenOn;
        QStringList modifiedScopes;
        std::vector<core::Issue> problems;
        LockReason lockReason = NotLocked;
        bool inScope = false;
        bool isModified = false;
        bool resettable = false;
        bool hidden = false;
        bool disabled = false;
    };

    // `option` is the one at `index` in the schema of `target`, and `translation` is the one of
    // `target`. Both outlive this object. It has no state before the first update().
    OptionBridge(std::size_t index, const core::schema::Option &option,
                 const core::schema::Translation &translation, TargetBridge *target);
    // The translation must not be a temporary.
    OptionBridge(std::size_t index, const core::schema::Option &option,
                 core::schema::Translation &&translation, TargetBridge *target) = delete;

    // The section that lists the option. Called once, before QML sees the option.
    void setSection(OptionSectionBridge *section) { m_section = section; }

    // For the target, when values or the scope changed. It updates every option that may show
    // something else before one of them tells QML, so a signal handler never reads an old state.
    State update(); // returns the state it had
    [[nodiscard]] const State &state() const { return m_state; }
    // Emits the signals for a change from `before` to `now`.
    void tellChanges(const State &before, const State &now);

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
    [[nodiscard]] QString disabledHint() const { return m_disabledHint; }
    [[nodiscard]] OptionBridge *replacement() const;
    [[nodiscard]] QString since() const;
    [[nodiscard]] QString until() const;
    [[nodiscard]] QVariant defaultValue() const { return m_schema.defaultValue(); }
    [[nodiscard]] bool tryFirst() const { return m_option.tryFirst; }
    [[nodiscard]] bool joins() const;

    [[nodiscard]] bool inScope() const { return m_state.inScope; }
    [[nodiscard]] bool isSet() const { return m_state.value != nullptr; }
    [[nodiscard]] QVariant value() const { return forQml(m_state.value); }
    [[nodiscard]] QVariant effectiveValue() const { return forQml(m_state.effective.value); }
    [[nodiscard]] Source effectiveSource() const;
    [[nodiscard]] Outside outside() const;
    [[nodiscard]] QVariant outsideValue() const { return forQml(outsideValueOf(m_state)); }
    [[nodiscard]] bool itemsOutsideKnown() const { return itemsOutsideOf(m_state) != nullptr; }
    [[nodiscard]] QVariantList itemsOutside() const
    {
        return forQml(itemsOutsideOf(m_state)).toList();
    }
    [[nodiscard]] QStringList overriddenOn() const { return m_state.overriddenOn; }
    [[nodiscard]] QVariant savedValue() const { return forQml(m_state.saved); }
    [[nodiscard]] bool isModified() const { return m_state.isModified; }
    [[nodiscard]] bool isModifiedInAnyScope() const { return !m_state.modifiedScopes.isEmpty(); }
    [[nodiscard]] QStringList modifiedScopes() const { return m_state.modifiedScopes; }
    Q_INVOKABLE [[nodiscard]] QVariant valueIn(const QString &monitor) const;
    Q_INVOKABLE [[nodiscard]] QVariant savedValueIn(const QString &monitor) const;
    Q_INVOKABLE [[nodiscard]] bool isSetIn(const QString &monitor) const;

    [[nodiscard]] bool editable() const { return m_state.lockReason == NotLocked; }
    [[nodiscard]] LockReason lockReason() const { return m_state.lockReason; }
    [[nodiscard]] bool resettable() const { return m_state.resettable; }

    [[nodiscard]] bool hidden() const { return m_state.hidden; }
    [[nodiscard]] bool disabled() const { return m_state.disabled; }
    [[nodiscard]] QList<OptionBridge *> disabledBy() const;
    [[nodiscard]] bool ineffective() const { return isSet() && disabled(); }

    // An issue about a value of this option, and a value of it, or `undefined` for none.
    [[nodiscard]] IssueValue forQml(const core::Issue &issue);
    [[nodiscard]] QVariant forQml(const core::schema::SharedValue &value) const;
    // A notice of the target about an item of the saved list, by its place there.
    [[nodiscard]] IssueValue aboutItem(core::IssueCode code, std::size_t item) const;
    // Runs `change` on the values, for the current scope, and tells the target about it. Changes
    // nothing when the target takes no changes now, or when `change` returns issues, which say why.
    EditResultValue
    change(const std::function<std::vector<core::Issue>(core::schema::OptionValues &values,
                                                        std::string_view scope)> &change);

    [[nodiscard]] bool invalid() const { return !m_state.problems.empty(); }
    [[nodiscard]] QList<IssueValue> problems();

    // The edits of §6.7, in the current scope. A position is no `int`, or QML would make 0 of
    // `undefined` and 1 of 1.9, and the edit would be about another item.
    Q_INVOKABLE hyprconfig::bridge::EditResultValue set(const QVariant &value);
    Q_INVOKABLE hyprconfig::bridge::EditResultValue setAt(const QVariantList &path,
                                                          const QVariant &value);
    Q_INVOKABLE hyprconfig::bridge::EditResultValue
    insertAt(const QVariantList &listPath, const QVariant &index, const QVariant &value);
    Q_INVOKABLE hyprconfig::bridge::EditResultValue removeAt(const QVariantList &path);
    Q_INVOKABLE hyprconfig::bridge::EditResultValue move(const QVariantList &listPath,
                                                         const QVariant &from, const QVariant &to);
    Q_INVOKABLE hyprconfig::bridge::EditResultValue
    addEntry(const QVariantList &mapPath, const QString &key, const QVariant &value);
    Q_INVOKABLE hyprconfig::bridge::EditResultValue
    renameKey(const QVariantList &mapPath, const QString &oldKey, const QString &newKey);
    Q_INVOKABLE hyprconfig::bridge::EditResultValue reset();
    Q_INVOKABLE hyprconfig::bridge::EditResultValue revert();
    // The same for the scope of `monitor`, or for the global one when it is empty.
    Q_INVOKABLE hyprconfig::bridge::EditResultValue revertIn(const QString &monitor);

    // The node for the part of the value at `path`, or null (§6.7).
    Q_INVOKABLE [[nodiscard]] hyprconfig::bridge::ValueSchemaBridge *
    schemaAt(const QVariantList &path);

  signals:
    void inScopeChanged();
    void isSetChanged();
    void valueChanged();
    void effectiveValueChanged();
    void effectiveSourceChanged();
    void outsideChanged();
    void outsideValueChanged();
    void itemsOutsideChanged();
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
    // What is set outside: the value of the option, or the items of a list that joins (§6.9). One
    // of them is always null.
    [[nodiscard]] static core::schema::SharedValue outsideValueOf(const State &state);
    [[nodiscard]] static core::schema::SharedValue itemsOutsideOf(const State &state);
    [[nodiscard]] ValueSchemaBridge *nodeAt(const core::schema::ValuePath &path);
    EditResultValue edit(const core::schema::ValueEdit &edit);
    [[nodiscard]] EditResultValue badPath(const QVariantList &path);

    std::size_t m_index;
    const core::schema::Option &m_option;
    ValueSchemaBridge m_schema;
    QStringList m_keywords;
    QString m_deprecationMessage;
    QString m_disabledHint;
    TargetBridge *m_target;
    OptionSectionBridge *m_section = nullptr;
    State m_state;
};

} // namespace hyprconfig::bridge
