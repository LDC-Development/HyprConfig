#include "core/bridge/qmlvalue.h"

#include "core/scalarcheck.h"
#include "core/scalarschema.h"

#include <cmath>
#include <cstddef>
#include <QJSValue>
#include <QVariantList>
#include <QVariantMap>

namespace hyprconfig::bridge {

namespace {

namespace json = core::json;
namespace schema = core::schema;

using Kind = schema::ValueSchema::Kind;

// The largest whole number a JavaScript number holds exactly, 2^53 - 1.
constexpr double kMaxSafeInteger = 9007199254740991.0;

// The value as it is, whatever its schema says.
// NOLINTNEXTLINE(misc-no-recursion): bounded by the nesting limit of the JSON reader.
QVariant asRead(const json::Value &value)
{
    switch (value.kind()) {
    case json::Kind::Null:
        return QVariant::fromValue(nullptr);
    case json::Kind::Boolean:
        return value.boolean();
    case json::Kind::Integer:
    case json::Kind::Number:
        return value.number();
    case json::Kind::String:
        return toQString(value.string());
    case json::Kind::Array: {
        QVariantList list;
        for (const json::Value &item : value.items()) {
            list.append(asRead(item));
        }
        return list;
    }
    case json::Kind::Object: {
        QVariantMap map;
        for (const json::Member &member : value.members()) {
            map.insert(toQString(member.key), asRead(member.value));
        }
        return map;
    }
    }
    return {};
}

QVariant scalarToQml(const schema::ScalarSchema &scalar, const json::Value &value)
{
    constexpr std::size_t kOpaqueLength = 7; // #RRGGBB
    if (value.kind() == json::Kind::String && scalar.string.format == schema::Format::Color &&
        value.string().size() == kOpaqueLength &&
        !schema::checkString(value.string(), scalar.string)) {
        return QString(toQString(value.string()) + QStringLiteral("FF"));
    }
    return asRead(value);
}

} // namespace

QString toQString(std::string_view text)
{
    return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size()));
}

QStringList toQStringList(const std::vector<std::string_view> &texts)
{
    QStringList list;
    list.reserve(static_cast<qsizetype>(texts.size()));
    for (const std::string_view text : texts) {
        list.append(toQString(text));
    }
    return list;
}

QString toQString(schema::Version version)
{
    return QStringLiteral("%1.%2.%3").arg(version.major).arg(version.minor).arg(version.patch);
}

// NOLINTNEXTLINE(misc-no-recursion): bounded by the schema's nesting limit.
QVariant toQml(const schema::ValueSchema &schema, const json::Value &value)
{
    const schema::ValueSchema &shape = schema::resolved(schema);
    if (shape.kind == Kind::Scalar) {
        return scalarToQml(shape.scalar, value);
    }
    if (shape.kind == Kind::List && value.kind() == json::Kind::Array) {
        QVariantList list;
        for (const json::Value &item : value.items()) {
            list.append(toQml(*shape.items, item));
        }
        return list;
    }
    if (shape.kind != Kind::List && value.kind() == json::Kind::Object) {
        QVariantMap map;
        for (const json::Member &member : value.members()) {
            const schema::Field *field = shape.findField(member.key);
            const schema::ValueSchema *node =
                field != nullptr ? field->schema.get() : shape.entries.get();
            if (node != nullptr) {
                map.insert(toQString(member.key), toQml(*node, member.value));
            }
        }
        return map;
    }
    return asRead(value);
}

QVariant fromQml(const QVariant &value)
{
    return value.metaType() == QMetaType::fromType<QJSValue>() ? value.value<QJSValue>().toVariant()
                                                               : value;
}

std::optional<double> numberIn(const QVariant &value)
{
    switch (value.typeId()) {
    case QMetaType::Int:
    case QMetaType::UInt:
    case QMetaType::LongLong:
    case QMetaType::ULongLong:
    case QMetaType::Float:
    case QMetaType::Double:
        return value.toDouble();
    default:
        return std::nullopt;
    }
}

std::optional<core::ValuePathStep> toStep(const QVariant &step)
{
    if (step.typeId() == QMetaType::QString) {
        return step.toString().toStdString();
    }
    const std::optional<double> number = numberIn(step);
    // NaN fails every comparison.
    if (number && *number >= 0 && *number <= kMaxSafeInteger && std::trunc(*number) == *number) {
        return static_cast<std::size_t>(*number);
    }
    return std::nullopt;
}

} // namespace hyprconfig::bridge
