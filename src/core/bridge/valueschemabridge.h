#pragma once

#include "core/issue.h"
#include "core/schematranslation.h"
#include "core/valueschema.h"

#include <cstdint>
#include <memory>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QtQml/qqmlregistration.h>
#include <QVariant>
#include <string>
#include <vector>

namespace hyprconfig::bridge {

// `ValueSchema` of the bridge (docs/contracts/ui-bridge.md §7): a node of a value's schema, with
// `$ref` resolved, and the nodes below it.
//
// It reads from the core's node and from the translation, which must both outlive it. The texts are
// read when asked for, not copied: many options may use one definition of `$defs`, and a copy of
// its texts in each of them adds up.
class ValueSchemaBridge : public QObject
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
        AnyType,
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
        Hz,
    };
    Q_ENUM(Unit)

    // What a node gets from where it is.
    struct Place
    {
        std::string at; // of its texts (core/schematranslation.h): an option's id at the root
        QString name;   // of a group's field
        bool required = false; // a group's field
        bool readOnly = false; // a node above says so
        bool executes = false; // a node above is a command field
    };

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
    Q_PROPERTY(hyprconfig::bridge::ValueSchemaBridge *items READ items CONSTANT)
    Q_PROPERTY(int minItems READ minItems CONSTANT)
    Q_PROPERTY(int maxItems READ maxItems CONSTANT)
    Q_PROPERTY(bool uniqueItems READ uniqueItems CONSTANT)
    Q_PROPERTY(bool ordered READ ordered CONSTANT)
    Q_PROPERTY(QString itemKey READ itemKey CONSTANT)
    Q_PROPERTY(QStringList uniqueBy READ uniqueBy CONSTANT)
    Q_PROPERTY(QList<hyprconfig::bridge::ValueSchemaBridge *> fields READ fields CONSTANT)
    Q_PROPERTY(hyprconfig::bridge::ValueSchemaBridge *entries READ entries CONSTANT)
    Q_PROPERTY(Format keyFormat READ keyFormat CONSTANT)
    Q_PROPERTY(int keyMinLength READ keyMinLength CONSTANT)
    Q_PROPERTY(int keyMaxLength READ keyMaxLength CONSTANT)
    Q_PROPERTY(int minEntries READ minEntries CONSTANT)
    Q_PROPERTY(int maxEntries READ maxEntries CONSTANT)
    Q_PROPERTY(QStringList anyTypes READ anyTypes CONSTANT)

  public:
    ValueSchemaBridge(const core::schema::ValueSchema &node, Place place,
                      const core::schema::Translation &translation, QObject *parent);
    // The translation must not be a temporary.
    ValueSchemaBridge(const core::schema::ValueSchema &node, Place place,
                      core::schema::Translation &&translation, QObject *parent) = delete;
    ~ValueSchemaBridge() override;
    ValueSchemaBridge(const ValueSchemaBridge &) = delete;
    ValueSchemaBridge &operator=(const ValueSchemaBridge &) = delete;
    ValueSchemaBridge(ValueSchemaBridge &&) = delete;
    ValueSchemaBridge &operator=(ValueSchemaBridge &&) = delete;

    [[nodiscard]] Kind kind() const;
    [[nodiscard]] QString name() const { return m_place.name; }
    [[nodiscard]] bool required() const { return m_place.required; }
    [[nodiscard]] QString title() const;
    [[nodiscard]] QString description() const;
    [[nodiscard]] QVariant defaultValue() const;
    [[nodiscard]] bool readOnly() const;
    [[nodiscard]] bool deprecated() const;
    [[nodiscard]] bool executes() const;
    [[nodiscard]] bool containsExecutes() const;
    [[nodiscard]] QVariantList enumValues() const;
    [[nodiscard]] QStringList enumLabels() const;
    [[nodiscard]] QStringList enumDescriptions() const;
    [[nodiscard]] bool enumCaseInsensitive() const;
    [[nodiscard]] Format format() const;
    [[nodiscard]] bool alpha() const;
    [[nodiscard]] QVariant minimum() const;
    [[nodiscard]] QVariant maximum() const;
    [[nodiscard]] bool minimumExclusive() const;
    [[nodiscard]] bool maximumExclusive() const;
    [[nodiscard]] QVariant step() const;
    [[nodiscard]] Unit unit() const;
    [[nodiscard]] int minLength() const;
    [[nodiscard]] int maxLength() const;
    [[nodiscard]] ValueSchemaBridge *items() const { return m_items.get(); }
    [[nodiscard]] int minItems() const;
    [[nodiscard]] int maxItems() const;
    [[nodiscard]] bool uniqueItems() const;
    [[nodiscard]] bool ordered() const;
    [[nodiscard]] QString itemKey() const;
    [[nodiscard]] QStringList uniqueBy() const;
    [[nodiscard]] QList<ValueSchemaBridge *> fields() const;
    [[nodiscard]] ValueSchemaBridge *entries() const { return m_entries.get(); }
    [[nodiscard]] Format keyFormat() const;
    [[nodiscard]] int keyMinLength() const;
    [[nodiscard]] int keyMaxLength() const;
    [[nodiscard]] int minEntries() const;
    [[nodiscard]] int maxEntries() const;
    [[nodiscard]] QStringList anyTypes() const;

    // The pure helpers of §7.
    Q_INVOKABLE [[nodiscard]] hyprconfig::bridge::ValueSchemaBridge *
    field(const QString &name) const;
    Q_INVOKABLE [[nodiscard]] QList<hyprconfig::bridge::ValueSchemaBridge *>
    fieldsFor(const QVariant &value) const;
    Q_INVOKABLE [[nodiscard]] int enumIndexOf(const QVariant &value) const;
    Q_INVOKABLE [[nodiscard]] QString typeOf(const QVariant &value) const;
    Q_INVOKABLE [[nodiscard]] QStringList itemLabels(const QVariant &list) const;
    Q_INVOKABLE [[nodiscard]] QVariant newValue() const;

    // For a list: what tells this item apart from the others, as the user reads it, such as
    // `Fingers: 3, Direction: Left`. The fields of `uniqueBy`, or the one of `itemKey`.
    [[nodiscard]] QString itemSummary(const QVariant &item) const;

    // The node one step below, or null (§6.7, schemaAt()).
    [[nodiscard]] ValueSchemaBridge *below(const core::ValuePathStep &step) const;

  private:
    [[nodiscard]] std::unique_ptr<ValueSchemaBridge>
    makeChild(const core::schema::ValueSchema &node, std::string at, QString name = {},
              bool required = false);
    // The node's own value for strings: a string, or an x-anyType that holds some.
    [[nodiscard]] bool hasText() const;
    [[nodiscard]] QVariant newField(const ValueSchemaBridge &field) const;

    const core::schema::ValueSchema &m_node;  // with what is written next to a `$ref`
    const core::schema::ValueSchema &m_shape; // with the `$ref` resolved
    const core::schema::Translation &m_translation;
    Place m_place;
    // The strings of an `array-of-string` have no node in the schema (schema contract §5.8), so one
    // is made for them.
    std::unique_ptr<const core::schema::ValueSchema> m_stringItem;
    std::unique_ptr<ValueSchemaBridge> m_items;
    std::vector<std::unique_ptr<ValueSchemaBridge>> m_fields;
    std::unique_ptr<ValueSchemaBridge> m_entries;
};

} // namespace hyprconfig::bridge
