#include "core/bridge/valueschemabridge.h"

#include "core/bridge/qmlvalue.h"
#include "core/groupfields.h"
#include "core/json.h"
#include "core/scalarcheck.h"
#include "core/scalarschema.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <optional>
#include <QHash>
#include <QLocale>
#include <QVariantMap>
#include <string>
#include <utility>
#include <variant>

namespace hyprconfig::bridge {

namespace {

namespace schema = core::schema;

using Shape = schema::ValueSchema::Kind;

ValueSchemaBridge::Format toFormat(std::optional<schema::Format> format)
{
    if (!format) {
        return ValueSchemaBridge::NoFormat;
    }
    switch (*format) {
    case schema::Format::Color:
        return ValueSchemaBridge::Color;
    case schema::Format::Path:
        return ValueSchemaBridge::Path;
    case schema::Format::FontFamily:
        return ValueSchemaBridge::FontFamily;
    case schema::Format::IconName:
        return ValueSchemaBridge::IconName;
    case schema::Format::Monitor:
        return ValueSchemaBridge::MonitorName;
    case schema::Format::Workspace:
        return ValueSchemaBridge::Workspace;
    case schema::Format::Identifier:
        return ValueSchemaBridge::Identifier;
    case schema::Format::HyprlandOption:
        return ValueSchemaBridge::HyprlandOption;
    case schema::Format::Regex:
        return ValueSchemaBridge::Regex;
    case schema::Format::KeyCombination:
        return ValueSchemaBridge::KeyCombination;
    case schema::Format::MonitorMode:
        return ValueSchemaBridge::MonitorMode;
    case schema::Format::MonitorPosition:
        return ValueSchemaBridge::MonitorPosition;
    case schema::Format::InputDevice:
        return ValueSchemaBridge::InputDevice;
    case schema::Format::GlobalShortcut:
        return ValueSchemaBridge::GlobalShortcut;
    case schema::Format::EnvironmentValue:
        return ValueSchemaBridge::EnvironmentValue;
    case schema::Format::XkbLayouts:
        return ValueSchemaBridge::XkbLayouts;
    case schema::Format::XkbVariants:
        return ValueSchemaBridge::XkbVariants;
    case schema::Format::XkbOptions:
        return ValueSchemaBridge::XkbOptions;
    case schema::Format::Command:
        return ValueSchemaBridge::Command;
    }
    return ValueSchemaBridge::NoFormat;
}

ValueSchemaBridge::Unit toUnit(std::optional<schema::Unit> unit)
{
    if (!unit) {
        return ValueSchemaBridge::NoUnit;
    }
    switch (*unit) {
    case schema::Unit::Px:
        return ValueSchemaBridge::Px;
    case schema::Unit::Pt:
        return ValueSchemaBridge::Pt;
    case schema::Unit::Ms:
        return ValueSchemaBridge::Ms;
    case schema::Unit::S:
        return ValueSchemaBridge::S;
    case schema::Unit::Min:
        return ValueSchemaBridge::Min;
    case schema::Unit::Percent:
        return ValueSchemaBridge::Percent;
    case schema::Unit::Degrees:
        return ValueSchemaBridge::Degrees;
    case schema::Unit::Hz:
        return ValueSchemaBridge::Hz;
    }
    return ValueSchemaBridge::NoUnit;
}

QString typeName(schema::AnyTypeName type)
{
    switch (type) {
    case schema::AnyTypeName::Boolean:
        return QStringLiteral("boolean");
    case schema::AnyTypeName::Integer:
        return QStringLiteral("integer");
    case schema::AnyTypeName::Number:
        return QStringLiteral("number");
    case schema::AnyTypeName::String:
        return QStringLiteral("string");
    case schema::AnyTypeName::ArrayOfString:
        return QStringLiteral("array-of-string");
    }
    return {};
}

bool lists(const schema::ScalarSchema &scalar, schema::AnyTypeName type)
{
    return std::ranges::find(scalar.anyTypes, type) != scalar.anyTypes.end();
}

bool isText(const QVariant &value)
{
    return value.typeId() == QMetaType::QString;
}

} // namespace

// NOLINTNEXTLINE(misc-no-recursion): bounded by the schema's nesting limit.
ValueSchemaBridge::ValueSchemaBridge(const schema::ValueSchema &node, Place place,
                                     const schema::Translation &translation, QObject *parent)
    : QObject(parent), m_node(node), m_shape(schema::resolved(node)), m_translation(translation),
      m_place(std::move(place))
{
    const std::string &at = m_place.at;
    if (m_shape.kind == Shape::Scalar && schema::listsArrayOfString(m_shape.scalar)) {
        auto item = std::make_unique<schema::ValueSchema>();
        item->scalar.type = schema::ScalarType::String;
        item->scalar.string.minLength = m_shape.scalar.string.minLength;
        item->scalar.string.maxLength = m_shape.scalar.string.maxLength;
        m_stringItem = std::move(item);
        m_items = makeChild(*m_stringItem, schema::itemsPlace(m_node, at));
    }
    if (m_shape.items) {
        m_items = makeChild(*m_shape.items, schema::itemsPlace(m_node, at));
    }
    for (const schema::Field &field : m_shape.fields) {
        m_fields.push_back(makeChild(*field.schema, schema::fieldPlace(m_node, at, field.name),
                                     toQString(field.name), field.required));
    }
    if (m_shape.entries) {
        m_entries = makeChild(*m_shape.entries, schema::entriesPlace(m_node, at));
    }
}

ValueSchemaBridge::~ValueSchemaBridge() = default;

std::unique_ptr<ValueSchemaBridge>
// NOLINTNEXTLINE(misc-no-recursion): bounded by the schema's nesting limit.
ValueSchemaBridge::makeChild(const schema::ValueSchema &node, std::string at, QString name,
                             bool required)
{
    Place place{
        .at = std::move(at),
        .name = std::move(name),
        .required = required,
        .readOnly = readOnly(),
        .executes = executes(),
    };
    // Not std::make_unique: it would be part of the recursion, inside the standard library.
    // NOLINTNEXTLINE(modernize-make-unique)
    return std::unique_ptr<ValueSchemaBridge>(
        new ValueSchemaBridge(node, std::move(place), m_translation, this));
}

ValueSchemaBridge::Kind ValueSchemaBridge::kind() const
{
    switch (m_shape.kind) {
    case Shape::List:
        return List;
    case Shape::Group:
        return Group;
    case Shape::Map:
        return Map;
    case Shape::Scalar:
    case Shape::Ref: // never: `m_shape` is resolved
        break;
    }
    if (!m_shape.scalar.type) {
        return AnyType;
    }
    switch (*m_shape.scalar.type) {
    case schema::ScalarType::Boolean:
        return Boolean;
    case schema::ScalarType::Integer:
        return Integer;
    case schema::ScalarType::Number:
        return Number;
    case schema::ScalarType::String:
        break;
    }
    return String;
}

QString ValueSchemaBridge::title() const
{
    return toQString(schema::nodeTexts(m_node, m_place.at, m_translation).title);
}

QString ValueSchemaBridge::description() const
{
    return toQString(schema::nodeTexts(m_node, m_place.at, m_translation).description);
}

QStringList ValueSchemaBridge::enumLabels() const
{
    return toQStringList(schema::enumTexts(m_node, m_place.at, m_translation).labels);
}

QStringList ValueSchemaBridge::enumDescriptions() const
{
    return toQStringList(schema::enumTexts(m_node, m_place.at, m_translation).descriptions);
}

QVariant ValueSchemaBridge::defaultValue() const
{
    const core::json::Value *value = schema::annotations(m_node).defaultValue;
    return value != nullptr ? toQml(m_node, *value) : QVariant();
}

bool ValueSchemaBridge::readOnly() const
{
    return m_place.readOnly || schema::annotations(m_node).readOnly;
}

bool ValueSchemaBridge::deprecated() const
{
    return schema::annotations(m_node).deprecated;
}

bool ValueSchemaBridge::executes() const
{
    // A scalar keeps the flag in `scalar`, a list in the node; the unused one is false.
    return m_place.executes || m_shape.executes || m_shape.scalar.executes;
}

// NOLINTNEXTLINE(misc-no-recursion): bounded by the schema's nesting limit.
bool ValueSchemaBridge::containsExecutes() const
{
    if (executes() || (m_items && m_items->containsExecutes()) ||
        (m_entries && m_entries->containsExecutes())) {
        return true;
    }
    // A plain loop: with an algorithm, its lambda would be part of the recursion too.
    for (const auto &field : m_fields) { // NOLINT(readability-use-anyofallof)
        if (field->containsExecutes()) {
            return true;
        }
    }
    return false;
}

QVariantList ValueSchemaBridge::enumValues() const
{
    QVariantList values;
    for (const core::json::Value &value : m_shape.scalar.enumValues) {
        values.append(toQml(m_shape, value));
    }
    return values;
}

bool ValueSchemaBridge::enumCaseInsensitive() const
{
    return m_shape.scalar.enumCaseInsensitive;
}

ValueSchemaBridge::Format ValueSchemaBridge::format() const
{
    return toFormat(m_shape.scalar.string.format);
}

bool ValueSchemaBridge::alpha() const
{
    return format() == Color && m_shape.scalar.string.alpha;
}

QVariant ValueSchemaBridge::minimum() const
{
    const schema::NumberRules &rules = m_shape.scalar.number;
    const std::optional<double> bound = rules.minimum ? rules.minimum : rules.exclusiveMinimum;
    return bound ? QVariant(*bound) : QVariant();
}

QVariant ValueSchemaBridge::maximum() const
{
    const schema::NumberRules &rules = m_shape.scalar.number;
    const std::optional<double> bound = rules.maximum ? rules.maximum : rules.exclusiveMaximum;
    return bound ? QVariant(*bound) : QVariant();
}

bool ValueSchemaBridge::minimumExclusive() const
{
    return m_shape.scalar.number.exclusiveMinimum.has_value();
}

bool ValueSchemaBridge::maximumExclusive() const
{
    return m_shape.scalar.number.exclusiveMaximum.has_value();
}

QVariant ValueSchemaBridge::step() const
{
    return m_shape.scalar.step ? QVariant(*m_shape.scalar.step) : QVariant();
}

ValueSchemaBridge::Unit ValueSchemaBridge::unit() const
{
    return toUnit(m_shape.scalar.unit);
}

bool ValueSchemaBridge::hasText() const
{
    return kind() == String || lists(m_shape.scalar, schema::AnyTypeName::String) ||
           schema::listsArrayOfString(m_shape.scalar);
}

int ValueSchemaBridge::minLength() const
{
    return hasText() ? static_cast<int>(m_shape.scalar.string.minLength) : 0;
}

int ValueSchemaBridge::maxLength() const
{
    return hasText() ? static_cast<int>(m_shape.scalar.string.maxLength) : 0;
}

// A list keeps its counts in the node, an `array-of-string` in `scalar`; the unused ones are 0.
int ValueSchemaBridge::minItems() const
{
    return static_cast<int>(m_shape.minItems + m_shape.scalar.minItems);
}

int ValueSchemaBridge::maxItems() const
{
    return static_cast<int>(m_shape.maxItems + m_shape.scalar.maxItems);
}

bool ValueSchemaBridge::uniqueItems() const
{
    return m_shape.uniqueItems;
}

bool ValueSchemaBridge::ordered() const
{
    return m_shape.ordered || m_shape.scalar.ordered;
}

QString ValueSchemaBridge::itemKey() const
{
    return toQString(m_shape.itemKey);
}

QStringList ValueSchemaBridge::uniqueBy() const
{
    return toQStringList(m_shape.uniqueBy);
}

QList<ValueSchemaBridge *> ValueSchemaBridge::fields() const
{
    QList<ValueSchemaBridge *> fields;
    fields.reserve(static_cast<qsizetype>(m_fields.size()));
    for (const auto &field : m_fields) {
        fields.append(field.get());
    }
    return fields;
}

ValueSchemaBridge::Format ValueSchemaBridge::keyFormat() const
{
    return m_entries ? toFormat(m_shape.keys.format) : NoFormat;
}

int ValueSchemaBridge::keyMinLength() const
{
    return m_entries ? static_cast<int>(m_shape.keys.minLength) : 0;
}

int ValueSchemaBridge::keyMaxLength() const
{
    return m_entries ? static_cast<int>(m_shape.keys.maxLength) : 0;
}

int ValueSchemaBridge::minEntries() const
{
    return static_cast<int>(m_shape.minEntries);
}

int ValueSchemaBridge::maxEntries() const
{
    return static_cast<int>(m_shape.maxEntries);
}

QStringList ValueSchemaBridge::anyTypes() const
{
    QStringList names;
    for (const schema::AnyTypeName type : m_shape.scalar.anyTypes) {
        names.append(typeName(type));
    }
    return names;
}

ValueSchemaBridge *ValueSchemaBridge::field(const QString &name) const
{
    const auto found = std::ranges::find(m_fields, name, &ValueSchemaBridge::name);
    return found != m_fields.end() ? found->get() : nullptr;
}

QList<ValueSchemaBridge *> ValueSchemaBridge::fieldsFor(const QVariant &value) const
{
    const core::json::Value group = toJson(value);
    QList<ValueSchemaBridge *> fields;
    for (std::size_t i = 0; i < m_fields.size(); ++i) {
        if (schema::fieldCounts(m_shape, i, group)) {
            fields.append(m_fields[i].get());
        }
    }
    return fields;
}

ValueSchemaBridge *ValueSchemaBridge::below(const core::ValuePathStep &step) const
{
    if (const auto *key = std::get_if<std::string>(&step)) {
        return m_entries ? m_entries.get() : field(toQString(*key));
    }
    return m_items.get();
}

int ValueSchemaBridge::enumIndexOf(const QVariant &value) const
{
    const QVariantList values = enumValues();
    const std::optional<double> number = numberIn(value);
    const auto matches = [&](const QVariant &listed) {
        if (number) {
            return numberIn(listed) == number;
        }
        if (!isText(listed) || !isText(value)) {
            return false;
        }
        const std::string a = listed.toString().toStdString();
        const std::string b = value.toString().toStdString();
        return enumCaseInsensitive() ? schema::equalIgnoringAsciiCase(a, b) : a == b;
    };
    const auto found = std::ranges::find_if(values, matches);
    return found != values.end() ? static_cast<int>(found - values.begin()) : -1;
}

QString ValueSchemaBridge::typeOf(const QVariant &value) const
{
    using Type = schema::AnyTypeName;
    const auto pick = [this](Type type) {
        return lists(m_shape.scalar, type) ? typeName(type) : QString();
    };
    const QVariant plain = fromQml(value);
    if (const std::optional<double> number = numberIn(plain)) {
        if (!std::isfinite(*number)) {
            return {};
        }
        const bool whole = std::trunc(*number) == *number;
        return pick(whole && lists(m_shape.scalar, Type::Integer) ? Type::Integer : Type::Number);
    }
    switch (plain.typeId()) {
    case QMetaType::Bool:
        return pick(Type::Boolean);
    case QMetaType::QString:
        return pick(Type::String);
    case QMetaType::QStringList:
        return pick(Type::ArrayOfString);
    case QMetaType::QVariantList:
        return std::ranges::all_of(plain.toList(), isText) ? pick(Type::ArrayOfString) : QString();
    default:
        return {};
    }
}

QStringList ValueSchemaBridge::itemLabels(const QVariant &list) const
{
    const QString key = itemKey();
    QStringList names;
    for (const QVariant &item : fromQml(list).toList()) {
        const QVariant name = key.isEmpty() ? QVariant() : item.toMap().value(key);
        const std::optional<double> number = numberIn(name);
        names.append(number ? QString::number(*number, 'f', QLocale::FloatingPointShortest)
                            : name.toString());
    }
    QStringList labels;
    QHash<QString, int> seen;
    for (const QString &name : std::as_const(names)) {
        const bool repeats = !name.isEmpty() && names.count(name) > 1;
        labels.append(repeats ? QStringLiteral("%1 (%2)").arg(name).arg(++seen[name]) : name);
    }
    return labels;
}

QString ValueSchemaBridge::itemSummary(const QVariant &item) const
{
    QStringList names = uniqueBy();
    if (names.isEmpty() && !m_shape.itemKey.empty()) {
        names.append(itemKey());
    }
    QStringList parts;
    for (const QString &name : std::as_const(names)) {
        const ValueSchemaBridge *field = m_items != nullptr ? m_items->field(name) : nullptr;
        const QVariant value =
            item.toMap().value(name, field != nullptr ? field->defaultValue() : QVariant());
        if (field == nullptr || !value.isValid()) {
            continue;
        }
        const std::optional<double> number = numberIn(value);
        const QString shown = field->enumLabels().value(
            field->enumIndexOf(value),
            number ? QLocale().toString(*number, 'f', QLocale::FloatingPointShortest)
                   : value.toString());
        parts.append(tr("%1: %2").arg(field->title(), shown));
    }
    return parts.join(QStringLiteral(", "));
}

// NOLINTNEXTLINE(misc-no-recursion): bounded by the schema's nesting limit.
QVariant ValueSchemaBridge::newValue() const
{
    if (executes()) {
        return {};
    }
    if (const QVariant value = defaultValue(); value.isValid() && !containsExecutes()) {
        return value;
    }
    switch (kind()) {
    case List:
        return QVariantList();
    case Map:
        return QVariantMap();
    case AnyType:
        return toQml(m_node, schema::startingValue(m_shape.scalar).value_or(core::json::Value()));
    case Group: {
        QVariantMap value;
        for (const auto &field : m_fields) {
            if (const QVariant part = newField(*field); part.isValid()) {
                value.insert(field->name(), part);
            }
        }
        // Which fields count depends on all the values.
        QVariantMap counting;
        for (const ValueSchemaBridge *field : fieldsFor(value)) {
            if (const auto part = value.constFind(field->name()); part != value.constEnd()) {
                counting.insert(field->name(), *part);
            }
        }
        return counting;
    }
    default:
        return {};
    }
}

// What newValue() puts in a field: a default from the group or from the field itself. Without one,
// only a field the group requires gets an empty list, map or group, or a value of its first type.
// NOLINTNEXTLINE(misc-no-recursion): bounded by the schema's nesting limit.
QVariant ValueSchemaBridge::newField(const ValueSchemaBridge &field) const
{
    if (!field.containsExecutes()) {
        if (const QVariant part = defaultValue().toMap().value(field.name()); part.isValid()) {
            return part;
        }
    }
    const QVariant part = field.newValue();
    const bool filled =
        field.kind() == Group ? !part.toMap().isEmpty() : field.defaultValue().isValid();
    return filled || field.required() ? part : QVariant();
}

} // namespace hyprconfig::bridge
