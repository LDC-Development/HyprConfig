#pragma once

// Test-only stand-ins for the bridge's ValueSchema, issue and editResult
// (docs/contracts/ui-bridge.md §7 and §9). They let the QML controls in qml/controls/ be tested
// before the real bridge exists. Not part of the app: only tests link this.
//
// A ValueSchema is built from a node read by the real core reader (core/valueschema.h), so the
// controls see the bounds, formats and enums exactly as the core reads them.

#include "core/issue.h"
#include "core/json.h"
#include "core/valueschema.h"

#include <memory>
#include <optional>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QtQml/qqmlregistration.h>
#include <QVariant>
#include <vector>

namespace hyprconfig::testing {

// Issue codes, in the order and with the names of core::IssueCode (ui-bridge.md §9.4).
namespace IssueCodes {
Q_NAMESPACE
QML_NAMED_ELEMENT(Issue)

enum Code : std::uint8_t
{
    WrongType,
    BelowMinimum,
    AboveMaximum,
    TooShort,
    TooLong,
    NotAllowed,
    BadFormat,
    BadCharacter,
    NotFinite,
    TooFewItems,
    TooManyItems,
    DuplicateItem,
    MissingField,
    BadKey,
    DuplicateKey,
    TooFewEntries,
    TooManyEntries,
    ReadOnly,
    Command,
    CommandInside,
    NotInScope,
    NotAvailable,
    NotOrdered,
    BadPath,
    NoSuchOption,
    NoMonitorScope,
    UnsupportedMonitor,
    TargetNotReady,
    Busy,
};
Q_ENUM_NS(Code)
} // namespace IssueCodes

// The bridge's `issue` value type (§9.1).
class BridgeIssue
{
    Q_GADGET
    QML_VALUE_TYPE(issue)
    Q_PROPERTY(hyprconfig::testing::IssueCodes::Code code MEMBER code)
    Q_PROPERTY(QString message MEMBER message)
    Q_PROPERTY(QVariantList path MEMBER path)
    Q_PROPERTY(QString optionId MEMBER optionId)

  public:
    IssueCodes::Code code = IssueCodes::WrongType;
    QString message;
    QVariantList path;
    QString optionId;
};

// The bridge's `editResult` value type (§9.2). `issues` holds BridgeIssue values.
class EditResult
{
    Q_GADGET
    QML_VALUE_TYPE(editResult)
    Q_PROPERTY(bool ok MEMBER ok)
    Q_PROPERTY(QVariantList issues MEMBER issues)

  public:
    bool ok = true;
    QVariantList issues;

    [[nodiscard]] static EditResult accepted();
    [[nodiscard]] static EditResult refused(IssueCodes::Code code, const QVariantList &path,
                                            const QString &optionId);
};

// A plain English sentence for an issue code. The real core translates it (§9.1).
[[nodiscard]] QString issueMessage(IssueCodes::Code code);
[[nodiscard]] IssueCodes::Code fromCoreIssue(core::IssueCode code);

// Conversions between QML values (QVariant) and the core's JSON values.
[[nodiscard]] std::optional<core::json::Value> toJson(const QVariant &value);
[[nodiscard]] QVariant fromJson(const core::json::Value &value);

class FakeValueSchema : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(ValueSchema)
    QML_UNCREATABLE("Made by the core")

  public:
    enum Kind : std::uint8_t
    {
        Boolean,
        Integer,
        Number,
        String,
        List,
        Group,
        Map,
        AnyType
    };
    Q_ENUM(Kind)
    enum Format : std::uint8_t
    {
        NoFormat,
        Color,
        Path,
        FontFamily,
        IconName,
        MonitorName,
        Workspace,
        Identifier,
        HyprlandOption,
        Regex,
        KeyCombination,
        MonitorMode,
        MonitorPosition,
        InputDevice,
        GlobalShortcut,
        EnvironmentValue,
        XkbLayouts,
        XkbVariants,
        XkbOptions,
        Command,
    };
    Q_ENUM(Format)
    enum Unit : std::uint8_t
    {
        NoUnit,
        Px,
        Pt,
        Ms,
        S,
        Min,
        Percent,
        Degrees,
        Hz
    };
    Q_ENUM(Unit)

  private:
    Q_PROPERTY(Kind kind READ kind CONSTANT)
    Q_PROPERTY(QString name READ name CONSTANT)
    Q_PROPERTY(bool required READ required CONSTANT)
    Q_PROPERTY(QString title READ title CONSTANT)
    Q_PROPERTY(QString description READ description CONSTANT)
    Q_PROPERTY(QVariant defaultValue READ defaultValue CONSTANT)
    Q_PROPERTY(bool readOnly READ readOnly CONSTANT)
    Q_PROPERTY(bool deprecated READ deprecated CONSTANT)
    Q_PROPERTY(bool executes READ executes CONSTANT)
    Q_PROPERTY(bool containsExecutes READ containsExecutes CONSTANT)
    Q_PROPERTY(QVariantList enumValues READ enumValues CONSTANT)
    Q_PROPERTY(QStringList enumLabels READ enumLabels CONSTANT)
    Q_PROPERTY(QStringList enumDescriptions READ enumDescriptions CONSTANT)
    Q_PROPERTY(bool enumCaseInsensitive READ enumCaseInsensitive CONSTANT)
    Q_PROPERTY(Format format READ format CONSTANT)
    Q_PROPERTY(bool alpha READ alpha CONSTANT)
    Q_PROPERTY(QVariant minimum READ minimum CONSTANT)
    Q_PROPERTY(QVariant maximum READ maximum CONSTANT)
    Q_PROPERTY(bool minimumExclusive READ minimumExclusive CONSTANT)
    Q_PROPERTY(bool maximumExclusive READ maximumExclusive CONSTANT)
    Q_PROPERTY(QVariant step READ step CONSTANT)
    Q_PROPERTY(Unit unit READ unit CONSTANT)
    Q_PROPERTY(int minLength READ minLength CONSTANT)
    Q_PROPERTY(int maxLength READ maxLength CONSTANT)
    Q_PROPERTY(hyprconfig::testing::FakeValueSchema *items READ items CONSTANT)
    Q_PROPERTY(int minItems READ minItems CONSTANT)
    Q_PROPERTY(int maxItems READ maxItems CONSTANT)
    Q_PROPERTY(bool uniqueItems READ uniqueItems CONSTANT)
    Q_PROPERTY(bool ordered READ ordered CONSTANT)
    Q_PROPERTY(QString itemKey READ itemKey CONSTANT)
    Q_PROPERTY(QList<hyprconfig::testing::FakeValueSchema *> fields READ fields CONSTANT)
    Q_PROPERTY(hyprconfig::testing::FakeValueSchema *entries READ entries CONSTANT)
    Q_PROPERTY(QStringList anyTypes READ anyTypes CONSTANT)

  public:
    // `node` must outlive nothing: everything is copied. `inheritedReadOnly` and
    // `inheritedExecutes` come from the parent node (§7: both apply to every node below).
    FakeValueSchema(const core::schema::ValueSchema &node, QString name, bool required,
                    bool inheritedReadOnly, bool inheritedExecutes);
    ~FakeValueSchema() override;
    FakeValueSchema(const FakeValueSchema &) = delete;
    FakeValueSchema &operator=(const FakeValueSchema &) = delete;
    FakeValueSchema(FakeValueSchema &&) = delete;
    FakeValueSchema &operator=(FakeValueSchema &&) = delete;

    [[nodiscard]] Kind kind() const { return m_kind; }
    [[nodiscard]] QString name() const { return m_name; }
    [[nodiscard]] bool required() const { return m_required; }
    [[nodiscard]] QString title() const { return m_title; }
    [[nodiscard]] QString description() const { return m_description; }
    [[nodiscard]] QVariant defaultValue() const { return m_defaultValue; }
    [[nodiscard]] bool readOnly() const { return m_readOnly; }
    [[nodiscard]] bool deprecated() const { return m_deprecated; }
    [[nodiscard]] bool executes() const { return m_executes; }
    [[nodiscard]] bool containsExecutes() const { return m_containsExecutes; }
    [[nodiscard]] QVariantList enumValues() const { return m_enumValues; }
    [[nodiscard]] QStringList enumLabels() const { return m_enumLabels; }
    [[nodiscard]] QStringList enumDescriptions() const { return m_enumDescriptions; }
    [[nodiscard]] bool enumCaseInsensitive() const { return m_enumCaseInsensitive; }
    [[nodiscard]] Format format() const { return m_format; }
    [[nodiscard]] bool alpha() const { return m_alpha; }
    [[nodiscard]] QVariant minimum() const { return m_minimum; }
    [[nodiscard]] QVariant maximum() const { return m_maximum; }
    [[nodiscard]] bool minimumExclusive() const { return m_minimumExclusive; }
    [[nodiscard]] bool maximumExclusive() const { return m_maximumExclusive; }
    [[nodiscard]] QVariant step() const { return m_step; }
    [[nodiscard]] Unit unit() const { return m_unit; }
    [[nodiscard]] int minLength() const { return m_minLength; }
    [[nodiscard]] int maxLength() const { return m_maxLength; }
    [[nodiscard]] FakeValueSchema *items() const { return m_items.get(); }
    [[nodiscard]] int minItems() const { return m_minItems; }
    [[nodiscard]] int maxItems() const { return m_maxItems; }
    [[nodiscard]] bool uniqueItems() const { return m_uniqueItems; }
    [[nodiscard]] bool ordered() const { return m_ordered; }
    [[nodiscard]] QString itemKey() const { return m_itemKey; }
    [[nodiscard]] QList<FakeValueSchema *> fields() const;
    [[nodiscard]] FakeValueSchema *entries() const { return m_entries.get(); }
    [[nodiscard]] QStringList anyTypes() const { return m_anyTypes; }

    Q_INVOKABLE [[nodiscard]] hyprconfig::testing::FakeValueSchema *
    field(const QString &name) const;
    // All of them: the fake knows no conditions on fields. The tests of the window use the real
    // bridge.
    Q_INVOKABLE [[nodiscard]] QList<hyprconfig::testing::FakeValueSchema *>
    fieldsFor(const QVariant &value) const;
    Q_INVOKABLE [[nodiscard]] int enumIndexOf(const QVariant &value) const;
    Q_INVOKABLE [[nodiscard]] QString typeOf(const QVariant &value) const;
    Q_INVOKABLE [[nodiscard]] QStringList itemLabels(const QVariant &list) const;
    Q_INVOKABLE [[nodiscard]] QVariant newValue() const;

    // Checks a scalar value against this node with the core's own check. Returns nothing when it
    // is valid. Lists, groups and maps only get their JSON type checked: the fake does not
    // need more for the controls of #18.
    [[nodiscard]] std::optional<IssueCodes::Code> check(const QVariant &value) const;

  private:
    [[nodiscard]] static std::unique_ptr<FakeValueSchema>
    makeChild(const core::schema::ValueSchema &node, QString name, bool required, bool readOnly,
              bool executes);

    Kind m_kind = String;
    QString m_name;
    bool m_required = false;
    QString m_title;
    QString m_description;
    QVariant m_defaultValue;
    bool m_readOnly = false;
    bool m_deprecated = false;
    bool m_executes = false;
    bool m_containsExecutes = false;
    QVariantList m_enumValues;
    QStringList m_enumLabels;
    QStringList m_enumDescriptions;
    bool m_enumCaseInsensitive = false;
    Format m_format = NoFormat;
    bool m_alpha = true;
    QVariant m_minimum;
    QVariant m_maximum;
    bool m_minimumExclusive = false;
    bool m_maximumExclusive = false;
    QVariant m_step;
    Unit m_unit = NoUnit;
    int m_minLength = 0;
    int m_maxLength = 0;
    std::unique_ptr<FakeValueSchema> m_items;
    int m_minItems = 0;
    int m_maxItems = 0;
    bool m_uniqueItems = false;
    bool m_ordered = false;
    QString m_itemKey;
    std::vector<std::unique_ptr<FakeValueSchema>> m_fields;
    std::unique_ptr<FakeValueSchema> m_entries;
    QStringList m_anyTypes;
    // The core's scalar node, for check(). Empty for lists, groups and maps.
    std::optional<core::schema::ScalarSchema> m_scalar;
};

} // namespace hyprconfig::testing
