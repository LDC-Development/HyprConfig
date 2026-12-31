#include "fakeschema.h"

#include "core/scalarcheck.h"
#include "core/scalarschema.h"

#include <cmath>
#include <QJSEngine>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonValue>
#include <QVariantMap>
#include <string>
#include <utility>
#include <variant>

namespace hyprconfig::testing {

namespace {

namespace json = core::json;
namespace schema = core::schema;

QString toQString(std::string_view text)
{
    return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size()));
}

QStringList toQStringList(const std::vector<std::string> &texts)
{
    QStringList list;
    list.reserve(static_cast<qsizetype>(texts.size()));
    for (const auto &text : texts) {
        list.append(toQString(text));
    }
    return list;
}

std::optional<json::Value> cloneOptional(const std::optional<json::Value> &value)
{
    if (!value) {
        return std::nullopt;
    }
    return value->clone();
}

// ScalarSchema holds move-only JSON values, so a copy clones them one by one.
schema::ScalarSchema cloneScalar(const schema::ScalarSchema &from)
{
    schema::ScalarSchema to;
    to.type = from.type;
    to.anyTypes = from.anyTypes;
    to.number = from.number;
    to.string = from.string;
    to.minItems = from.minItems;
    to.maxItems = from.maxItems;
    to.ordered = from.ordered;
    to.enumValues.reserve(from.enumValues.size());
    for (const auto &value : from.enumValues) {
        to.enumValues.push_back(value.clone());
    }
    to.enumLabels = from.enumLabels;
    to.enumDescriptions = from.enumDescriptions;
    to.enumCaseInsensitive = from.enumCaseInsensitive;
    to.unit = from.unit;
    to.step = from.step;
    to.executes = from.executes;
    to.title = from.title;
    to.description = from.description;
    to.comment = from.comment;
    to.deprecated = from.deprecated;
    to.readOnly = from.readOnly;
    to.defaultValue = cloneOptional(from.defaultValue);
    return to;
}

FakeValueSchema::Format toFormat(std::optional<schema::Format> format)
{
    if (!format) {
        return FakeValueSchema::NoFormat;
    }
    switch (*format) {
    case schema::Format::Color:
        return FakeValueSchema::Color;
    case schema::Format::Path:
        return FakeValueSchema::Path;
    case schema::Format::FontFamily:
        return FakeValueSchema::FontFamily;
    case schema::Format::IconName:
        return FakeValueSchema::IconName;
    case schema::Format::Monitor:
        return FakeValueSchema::MonitorName;
    case schema::Format::Workspace:
        return FakeValueSchema::Workspace;
    case schema::Format::Identifier:
        return FakeValueSchema::Identifier;
    case schema::Format::HyprlandOption:
        return FakeValueSchema::HyprlandOption;
    case schema::Format::Regex:
        return FakeValueSchema::Regex;
    case schema::Format::KeyCombination:
        return FakeValueSchema::KeyCombination;
    case schema::Format::MonitorMode:
        return FakeValueSchema::MonitorMode;
    case schema::Format::MonitorPosition:
        return FakeValueSchema::MonitorPosition;
    case schema::Format::InputDevice:
        return FakeValueSchema::InputDevice;
    case schema::Format::GlobalShortcut:
        return FakeValueSchema::GlobalShortcut;
    case schema::Format::EnvironmentValue:
        return FakeValueSchema::EnvironmentValue;
    case schema::Format::XkbLayouts:
        return FakeValueSchema::XkbLayouts;
    case schema::Format::XkbVariants:
        return FakeValueSchema::XkbVariants;
    case schema::Format::XkbOptions:
        return FakeValueSchema::XkbOptions;
    case schema::Format::Command:
        return FakeValueSchema::Command;
    }
    return FakeValueSchema::NoFormat;
}

FakeValueSchema::Unit toUnit(std::optional<schema::Unit> unit)
{
    if (!unit) {
        return FakeValueSchema::NoUnit;
    }
    switch (*unit) {
    case schema::Unit::Px:
        return FakeValueSchema::Px;
    case schema::Unit::Pt:
        return FakeValueSchema::Pt;
    case schema::Unit::Ms:
        return FakeValueSchema::Ms;
    case schema::Unit::S:
        return FakeValueSchema::S;
    case schema::Unit::Min:
        return FakeValueSchema::Min;
    case schema::Unit::Percent:
        return FakeValueSchema::Percent;
    case schema::Unit::Degrees:
        return FakeValueSchema::Degrees;
    case schema::Unit::Hz:
        return FakeValueSchema::Hz;
    }
    return FakeValueSchema::NoUnit;
}

QString anyTypeName(schema::AnyTypeName type)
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

// NOLINTNEXTLINE(misc-no-recursion): bounded by the 3 levels of nesting (schema contract §5.5)
bool nodeContainsExecutes(const schema::ValueSchema &node)
{
    const auto &shape = schema::resolved(node);
    switch (shape.kind) {
    case schema::ValueSchema::Kind::Scalar:
        return shape.scalar.executes;
    case schema::ValueSchema::Kind::List:
        return shape.executes || nodeContainsExecutes(*shape.items);
    case schema::ValueSchema::Kind::Group:
        for (const auto &field : shape.fields) {
            if (nodeContainsExecutes(*field.schema)) {
                return true;
            }
        }
        return false;
    case schema::ValueSchema::Kind::Map:
        return nodeContainsExecutes(*shape.entries);
    case schema::ValueSchema::Kind::Ref:
        return false; // resolved() never returns a $ref
    }
    return false;
}

} // namespace

EditResult EditResult::accepted()
{
    return {};
}

EditResult EditResult::refused(IssueCodes::Code code, const QVariantList &path,
                               const QString &optionId)
{
    BridgeIssue issue;
    issue.code = code;
    issue.message = issueMessage(code);
    issue.path = path;
    issue.optionId = optionId;
    EditResult result;
    result.ok = false;
    result.issues.append(QVariant::fromValue(issue));
    return result;
}

QString issueMessage(IssueCodes::Code code)
{
    switch (code) {
    case IssueCodes::WrongType:
        return QStringLiteral("This value has the wrong type.");
    case IssueCodes::BelowMinimum:
        return QStringLiteral("This value is below the minimum.");
    case IssueCodes::AboveMaximum:
        return QStringLiteral("This value is above the maximum.");
    case IssueCodes::TooShort:
        return QStringLiteral("This text is too short.");
    case IssueCodes::TooLong:
        return QStringLiteral("This text is too long.");
    case IssueCodes::NotAllowed:
        return QStringLiteral("This value is not one of the choices.");
    case IssueCodes::BadFormat:
        return QStringLiteral("This value does not have the expected form.");
    case IssueCodes::BadCharacter:
        return QStringLiteral("This text holds a character that is not allowed.");
    case IssueCodes::NotFinite:
        return QStringLiteral("This number is not finite.");
    case IssueCodes::ReadOnly:
        return QStringLiteral("This option is read only.");
    case IssueCodes::Command:
        return QStringLiteral("Commands can only be changed in the program's own file.");
    case IssueCodes::CommandInside:
        return QStringLiteral("This value holds commands, which can't be changed here.");
    case IssueCodes::NotInScope:
        return QStringLiteral("This option can't be set here.");
    case IssueCodes::BadPath:
        return QStringLiteral("There is no such part in this value.");
    case IssueCodes::Busy:
        return QStringLiteral("Wait for the current operation to finish.");
    case IssueCodes::TargetNotReady:
        return QStringLiteral("The program's settings are not loaded.");
    default:
        return QStringLiteral("This value is not valid.");
    }
}

IssueCodes::Code fromCoreIssue(core::IssueCode code)
{
    // Both enums list the contract's codes in the same order (ui-bridge.md §9.4).
    const auto value = static_cast<int>(code);
    if (value <= static_cast<int>(IssueCodes::Busy)) {
        return static_cast<IssueCodes::Code>(value);
    }
    return IssueCodes::WrongType;
}

std::optional<json::Value> toJson(const QVariant &value)
{
    if (!value.isValid()) {
        return std::nullopt;
    }
    // QML numbers that are whole arrive as doubles; JSON text keeps them whole ("5", not "5.0").
    QJsonArray wrapper;
    wrapper.append(QJsonValue::fromVariant(value));
    const QByteArray text = QJsonDocument(wrapper).toJson(QJsonDocument::Compact);
    auto parsed = json::parse(std::string_view(text.constData(), static_cast<size_t>(text.size())),
                              json::Limits{.maxBytes = std::size_t{1024} * 1024, .maxDepth = 32});
    if (const auto *array = std::get_if<json::Value>(&parsed);
        array != nullptr && array->items().size() == 1) {
        return array->items()[0].clone();
    }
    return std::nullopt;
}

// NOLINTNEXTLINE(misc-no-recursion): bounded by the JSON depth limit of toJson() and the schema
QVariant fromJson(const json::Value &value)
{
    switch (value.kind()) {
    case json::Kind::Null:
        return {};
    case json::Kind::Boolean:
        return value.boolean();
    case json::Kind::Integer:
        return static_cast<double>(value.integer().value_or(0));
    case json::Kind::Number:
        return value.number();
    case json::Kind::String:
        return toQString(value.string());
    case json::Kind::Array: {
        QVariantList list;
        for (const auto &item : value.items()) {
            list.append(fromJson(item));
        }
        return list;
    }
    case json::Kind::Object: {
        QVariantMap map;
        for (const auto &member : value.members()) {
            map.insert(QString::fromStdString(member.key), fromJson(member.value));
        }
        return map;
    }
    }
    return {};
}

// NOLINTNEXTLINE(misc-no-recursion): builds the children, at most 3 levels (schema contract §5.5)
FakeValueSchema::FakeValueSchema(const schema::ValueSchema &node, QString name, bool required,
                                 bool inheritedReadOnly, bool inheritedExecutes)
    : m_name(std::move(name)), m_required(required)
{
    QJSEngine::setObjectOwnership(this, QJSEngine::CppOwnership);

    const auto &shape = schema::resolved(node);
    const bool isRef = node.kind == schema::ValueSchema::Kind::Ref;
    m_containsExecutes = nodeContainsExecutes(node);

    switch (shape.kind) {
    case schema::ValueSchema::Kind::Scalar: {
        const auto &scalar = shape.scalar;
        if (!scalar.anyTypes.empty()) {
            m_kind = AnyType;
            for (const auto type : scalar.anyTypes) {
                m_anyTypes.append(anyTypeName(type));
            }
        } else {
            switch (scalar.type.value_or(schema::ScalarType::String)) {
            case schema::ScalarType::Boolean:
                m_kind = Boolean;
                break;
            case schema::ScalarType::Integer:
                m_kind = Integer;
                break;
            case schema::ScalarType::Number:
                m_kind = Number;
                break;
            case schema::ScalarType::String:
                m_kind = String;
                break;
            }
        }
        m_title = toQString(scalar.title);
        m_description = toQString(scalar.description);
        m_defaultValue = scalar.defaultValue ? fromJson(*scalar.defaultValue) : QVariant();
        m_readOnly = scalar.readOnly;
        m_deprecated = scalar.deprecated;
        m_executes = scalar.executes;
        for (const auto &value : scalar.enumValues) {
            m_enumValues.append(fromJson(value));
        }
        m_enumLabels = toQStringList(scalar.enumLabels);
        m_enumDescriptions = toQStringList(scalar.enumDescriptions);
        m_enumCaseInsensitive = scalar.enumCaseInsensitive;
        m_format = toFormat(scalar.string.format);
        m_alpha = scalar.string.alpha;
        // The core folds exclusive bounds into minimum and maximum (§7).
        if (scalar.number.exclusiveMinimum) {
            m_minimum = *scalar.number.exclusiveMinimum;
            m_minimumExclusive = true;
        } else if (scalar.number.minimum) {
            m_minimum = *scalar.number.minimum;
        }
        if (scalar.number.exclusiveMaximum) {
            m_maximum = *scalar.number.exclusiveMaximum;
            m_maximumExclusive = true;
        } else if (scalar.number.maximum) {
            m_maximum = *scalar.number.maximum;
        }
        if (scalar.step) {
            m_step = *scalar.step;
        }
        m_unit = toUnit(scalar.unit);
        if (m_kind == String || m_anyTypes.contains(QStringLiteral("string")) ||
            m_anyTypes.contains(QStringLiteral("array-of-string"))) {
            m_minLength = static_cast<int>(scalar.string.minLength);
            m_maxLength = static_cast<int>(scalar.string.maxLength);
        }
        m_minItems = static_cast<int>(scalar.minItems);
        m_maxItems = static_cast<int>(scalar.maxItems);
        m_ordered = scalar.ordered;
        m_scalar = cloneScalar(scalar);
        break;
    }
    case schema::ValueSchema::Kind::List:
        m_kind = List;
        m_executes = shape.executes;
        m_minItems = static_cast<int>(shape.minItems);
        m_maxItems = static_cast<int>(shape.maxItems);
        m_uniqueItems = shape.uniqueItems;
        m_ordered = shape.ordered;
        m_itemKey = QString::fromStdString(shape.itemKey);
        break;
    case schema::ValueSchema::Kind::Group:
        m_kind = Group;
        break;
    case schema::ValueSchema::Kind::Map:
        m_kind = Map;
        m_format = toFormat(shape.keys.format.value_or(schema::Format::Identifier));
        m_minItems = static_cast<int>(shape.minEntries);
        m_maxItems = static_cast<int>(shape.maxEntries);
        break;
    case schema::ValueSchema::Kind::Ref:
        break; // resolved() never returns a $ref
    }

    if (shape.kind != schema::ValueSchema::Kind::Scalar) {
        m_title = toQString(shape.title);
        m_description = toQString(shape.description);
        m_defaultValue = shape.defaultValue ? fromJson(*shape.defaultValue) : QVariant();
        m_readOnly = shape.readOnly;
        m_deprecated = shape.deprecated;
    }
    // Annotations set next to a $ref win over the definition's own (schema contract §5.6).
    if (isRef) {
        if (!node.title.empty()) {
            m_title = toQString(node.title);
        }
        if (!node.description.empty()) {
            m_description = toQString(node.description);
        }
        if (node.defaultValue) {
            m_defaultValue = fromJson(*node.defaultValue);
        }
        m_readOnly = m_readOnly || node.readOnly;
        m_deprecated = m_deprecated || node.deprecated;
    }
    m_readOnly = m_readOnly || inheritedReadOnly;
    m_executes = m_executes || inheritedExecutes;

    // Children inherit readOnly and executes (§7).
    if (shape.kind == schema::ValueSchema::Kind::List) {
        m_items = makeChild(*shape.items, QString(), false, m_readOnly, m_executes);
    } else if (shape.kind == schema::ValueSchema::Kind::Group) {
        for (const auto &field : shape.fields) {
            m_fields.push_back(makeChild(*field.schema, QString::fromStdString(field.name),
                                         field.required, m_readOnly, m_executes));
        }
    } else if (shape.kind == schema::ValueSchema::Kind::Map) {
        m_entries = makeChild(*shape.entries, QString(), false, m_readOnly, m_executes);
    }
}

FakeValueSchema::~FakeValueSchema() = default;

// NOLINTNEXTLINE(misc-no-recursion): see the constructor
std::unique_ptr<FakeValueSchema> FakeValueSchema::makeChild(const schema::ValueSchema &node,
                                                            QString name, bool required,
                                                            bool readOnly, bool executes)
{
    // Not std::make_unique: it would join the recursion through the constructor, and
    // misc-no-recursion would then report it inside the standard library, out of NOLINT's reach.
    // NOLINTNEXTLINE(modernize-make-unique)
    return std::unique_ptr<FakeValueSchema>(
        new FakeValueSchema(node, std::move(name), required, readOnly, executes));
}

QList<FakeValueSchema *> FakeValueSchema::fields() const
{
    QList<FakeValueSchema *> list;
    list.reserve(static_cast<qsizetype>(m_fields.size()));
    for (const auto &field : m_fields) {
        list.append(field.get());
    }
    return list;
}

FakeValueSchema *FakeValueSchema::field(const QString &name) const
{
    for (const auto &field : m_fields) {
        if (field->name() == name) {
            return field.get();
        }
    }
    return nullptr;
}

QList<FakeValueSchema *> FakeValueSchema::fieldsFor(const QVariant & /*value*/) const
{
    return fields();
}

int FakeValueSchema::enumIndexOf(const QVariant &value) const
{
    for (qsizetype i = 0; i < m_enumValues.size(); ++i) {
        const QVariant &candidate = m_enumValues.at(i);
        if (candidate.typeId() == QMetaType::QString && value.typeId() == QMetaType::QString) {
            const auto cs = m_enumCaseInsensitive ? Qt::CaseInsensitive : Qt::CaseSensitive;
            // The core folds ASCII letters only (schema contract §5.4); test data stays ASCII.
            if (candidate.toString().compare(value.toString(), cs) == 0) {
                return static_cast<int>(i);
            }
        } else if (candidate.canConvert<double>() && value.canConvert<double>() &&
                   value.typeId() != QMetaType::QString && value.typeId() != QMetaType::Bool &&
                   candidate.toDouble() == value.toDouble()) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

QString FakeValueSchema::typeOf(const QVariant &value) const
{
    if (m_kind != AnyType || !value.isValid()) {
        return {};
    }
    const auto listed = [this](const char *name) {
        return m_anyTypes.contains(QLatin1String(name));
    };
    switch (value.typeId()) {
    case QMetaType::Bool:
        return listed("boolean") ? QStringLiteral("boolean") : QString();
    case QMetaType::QString:
        return listed("string") ? QStringLiteral("string") : QString();
    case QMetaType::QVariantList:
        return listed("array-of-string") ? QStringLiteral("array-of-string") : QString();
    default:
        break;
    }
    if (value.canConvert<double>()) {
        const double number = value.toDouble();
        if (std::floor(number) == number && listed("integer")) {
            return QStringLiteral("integer");
        }
        return listed("number") ? QStringLiteral("number") : QString();
    }
    return {};
}

QStringList FakeValueSchema::itemLabels(const QVariant &list) const
{
    QStringList labels;
    const QVariantList items = list.toList();
    for (const auto &item : items) {
        labels.append(m_itemKey.isEmpty() ? QString() : item.toMap().value(m_itemKey).toString());
    }
    // Numbered when values repeat (schema contract §5.5).
    for (qsizetype i = 0; i < labels.size(); ++i) {
        if (labels.at(i).isEmpty() || labels.count(labels.at(i)) < 2) {
            continue;
        }
        const QString base = labels.at(i);
        int n = 0;
        for (qsizetype j = i; j < labels.size(); ++j) {
            if (labels.at(j) == base) {
                labels[j] = QStringLiteral("%1 (%2)").arg(base).arg(++n);
            }
        }
    }
    return labels;
}

// NOLINTNEXTLINE(misc-no-recursion): bounded by the 3 levels of nesting (schema contract §5.5)
QVariant FakeValueSchema::newValue() const
{
    if (m_executes) {
        return {}; // command fields are never filled (§7)
    }
    if (m_defaultValue.isValid()) {
        return m_defaultValue;
    }
    switch (m_kind) {
    case List:
        return QVariantList();
    case Group: {
        QVariantMap map;
        for (const auto &field : m_fields) {
            const QVariant value = field->newValue();
            if (value.isValid()) {
                map.insert(field->name(), value);
            }
        }
        return map;
    }
    case Map:
        return QVariantMap();
    default:
        return {};
    }
}

std::optional<IssueCodes::Code> FakeValueSchema::check(const QVariant &value) const
{
    switch (m_kind) {
    case List:
        return value.typeId() == QMetaType::QVariantList
                   ? std::nullopt
                   : std::optional<IssueCodes::Code>(IssueCodes::WrongType);
    case Group:
    case Map:
        return value.typeId() == QMetaType::QVariantMap
                   ? std::nullopt
                   : std::optional<IssueCodes::Code>(IssueCodes::WrongType);
    default:
        break;
    }
    const auto json = toJson(value);
    if (!json || !m_scalar) {
        return IssueCodes::WrongType;
    }
    if (const auto issue = schema::checkValue(*m_scalar, *json)) {
        return fromCoreIssue(*issue);
    }
    return std::nullopt;
}

} // namespace hyprconfig::testing
