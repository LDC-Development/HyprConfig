#include "core/bridge/qmlvalue.h"

#include "core/scalarcheck.h"
#include "core/scalarschema.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <QDir>
#include <QFile>
#include <QJSValue>
#include <QVariantMap>
#include <utility>
#include <variant>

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

// The number `value` holds, as the core keeps it.
json::Value numberToJson(double value)
{
    // NaN fails every comparison.
    const bool whole = std::abs(value) <= kMaxSafeInteger && std::trunc(value) == value;
    return whole ? json::Value::fromInteger(static_cast<std::int64_t>(value))
                 : json::Value::fromNumber(value);
}

// `levels` is how many lists and objects may still be inside one another.
// NOLINTNEXTLINE(misc-no-recursion): bounded by `levels`.
json::Value toJson(const QVariant &value, std::size_t levels)
{
    const QVariant plain = fromQml(value);
    if (const std::optional<double> number = numberIn(plain)) {
        return numberToJson(*number);
    }
    switch (plain.typeId()) {
    case QMetaType::Bool:
        return json::Value::fromBoolean(plain.toBool());
    case QMetaType::QString:
        return json::Value::fromString(toText(plain.toString()));
    case QMetaType::QStringList:
    case QMetaType::QVariantList: {
        if (levels == 0) {
            return {};
        }
        std::vector<json::Value> items;
        for (const QVariant &item : plain.toList()) {
            items.push_back(toJson(item, levels - 1));
        }
        return json::Value::fromItems(std::move(items));
    }
    case QMetaType::QVariantMap: {
        if (levels == 0) {
            return {};
        }
        std::vector<json::Member> members;
        for (const auto &[key, member] : plain.toMap().asKeyValueRange()) {
            members.push_back({.key = toText(key), .value = toJson(member, levels - 1)});
        }
        return json::Value::fromMembers(std::move(members)).value_or(json::Value());
    }
    default:
        return {};
    }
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

QStringList toQStringList(const std::vector<std::string> &texts)
{
    QStringList list;
    list.reserve(static_cast<qsizetype>(texts.size()));
    for (const std::string &text : texts) {
        list.append(toQString(text));
    }
    return list;
}

QString displayName(const std::filesystem::path &file)
{
    const QString path = QFile::decodeName(file.c_str());
    const QString home = QDir::homePath() + u'/';
    return path.startsWith(home) ? u"~/" + path.sliced(home.size()) : path;
}

std::string toText(const QString &text)
{
    std::string utf8 = text.toStdString();
    if (!text.isValidUtf16()) {
        utf8 += '\xFF';
    }
    return utf8;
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

json::Value toJson(const QVariant &value)
{
    return toJson(value, schema::kMaxNesting);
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

std::optional<std::size_t> toIndex(const QVariant &index)
{
    const std::optional<double> number = numberIn(index);
    // NaN fails every comparison.
    if (number && *number >= 0 && *number <= kMaxSafeInteger && std::trunc(*number) == *number) {
        return static_cast<std::size_t>(*number);
    }
    return std::nullopt;
}

std::optional<core::ValuePathStep> toStep(const QVariant &step)
{
    if (step.typeId() == QMetaType::QString) {
        return toText(step.toString());
    }
    return toIndex(step);
}

std::optional<schema::ValuePath> toPath(const QVariantList &path)
{
    schema::ValuePath steps;
    for (const QVariant &part : path) {
        std::optional<core::ValuePathStep> step = toStep(part);
        if (!step) {
            return std::nullopt;
        }
        steps.push_back(*std::move(step));
    }
    return steps;
}

QVariantList toQml(const schema::ValuePath &path)
{
    QVariantList steps;
    for (const core::ValuePathStep &step : path) {
        if (const auto *key = std::get_if<std::string>(&step)) {
            steps.append(toQString(*key));
        } else {
            steps.append(static_cast<double>(std::get<std::size_t>(step)));
        }
    }
    return steps;
}

} // namespace hyprconfig::bridge
