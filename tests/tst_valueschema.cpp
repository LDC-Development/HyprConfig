// Tests for reading list, group and map schema nodes (core/valueschema.h).
//
// The parser must accept every option and `$defs` entry of the example schema (tests/data/schemas),
// keep what it reads (fields in `x-order`, item keys, key formats), and reject each way a
// composite node can break the closed format, with the right error code and the place of the
// member at fault, also deep inside the node. `$ref` and `$defs` (§5.6) have their own tests.

#include "core/json.h"
#include "core/valueschema.h"

#include <cstddef>
#include <filesystem>
#include <optional>
#include <QByteArray>
#include <QTest>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

using namespace hyprconfig::core;
using namespace hyprconfig::core::schema;
using namespace std::string_view_literals;

namespace {

using Kind = ValueSchema::Kind;
using Path = std::vector<std::size_t>;

QByteArray show(std::string_view text)
{
    return {text.data(), static_cast<qsizetype>(text.size())};
}

json::Value parsed(std::string_view text)
{
    auto result = json::parse(text, json::schemaFileLimits);
    if (auto *value = std::get_if<json::Value>(&result)) {
        return std::move(*value);
    }
    qFatal("bad JSON in test: %s", show(text).constData());
}

constexpr NodeContext kRoot{.optionRoot = true};
constexpr NodeContext kNested{.optionRoot = false};

std::optional<SchemaError> errorOf(std::string_view text, NodeContext context = kNested)
{
    const json::Value node = parsed(text);
    auto result = parseValueSchema(node, context);
    if (auto *failure = std::get_if<SchemaError>(&result)) {
        return std::move(*failure);
    }
    return std::nullopt;
}

std::optional<SchemaErrorCode> codeOf(std::string_view text, NodeContext context = kNested)
{
    const std::optional<SchemaError> failure = errorOf(text, context);
    return failure ? std::optional<SchemaErrorCode>(failure->code) : std::nullopt;
}

ValueSchema schemaOf(std::string_view text, NodeContext context = kNested)
{
    const json::Value node = parsed(text);
    auto result = parseValueSchema(node, context);
    if (auto *schema = std::get_if<ValueSchema>(&result)) {
        return std::move(*schema);
    }
    qFatal("node rejected in test: %s", show(text).constData());
}

Definitions definitionsOf(std::string_view text)
{
    const json::Value defs = parsed(text);
    auto result = parseDefinitions(defs);
    if (auto *definitions = std::get_if<Definitions>(&result)) {
        return std::move(*definitions);
    }
    qFatal("$defs rejected in test: %s", show(text).constData());
}

std::optional<SchemaError> definitionsErrorOf(std::string_view text)
{
    const json::Value defs = parsed(text);
    auto result = parseDefinitions(defs);
    if (auto *failure = std::get_if<SchemaError>(&result)) {
        return std::move(*failure);
    }
    return std::nullopt;
}

bool isDefinitionsError(std::string_view text, SchemaErrorCode code, std::size_t member,
                        const Path &path = {})
{
    const std::optional<SchemaError> failure = definitionsErrorOf(text);
    return failure && failure->code == code && failure->member == member && failure->path == path;
}

std::optional<SchemaError> errorWith(std::string_view text, const Definitions &definitions,
                                     NodeContext context = kNested)
{
    const json::Value node = parsed(text);
    auto result = parseValueSchema(node, context, definitions);
    if (auto *failure = std::get_if<SchemaError>(&result)) {
        return std::move(*failure);
    }
    return std::nullopt;
}

ValueSchema schemaWith(std::string_view text, const Definitions &definitions,
                       NodeContext context = kNested)
{
    const json::Value node = parsed(text);
    auto result = parseValueSchema(node, context, definitions);
    if (auto *schema = std::get_if<ValueSchema>(&result)) {
        return std::move(*schema);
    }
    qFatal("node rejected in test: %s", show(text).constData());
}

bool isErrorWith(std::string_view text, const Definitions &definitions, SchemaErrorCode code,
                 std::size_t member, const Path &path = {}, NodeContext context = kNested)
{
    const std::optional<SchemaError> failure = errorWith(text, definitions, context);
    return failure && failure->code == code && failure->member == member && failure->path == path;
}

// Checks the code, the member and the path of an error.
bool isError(std::string_view text, SchemaErrorCode code, std::size_t member, const Path &path = {})
{
    const std::optional<SchemaError> failure = errorOf(text);
    return failure && failure->code == code && failure->member == member && failure->path == path;
}

// Wraps a node as the items of a list, `levels` times.
std::string inLists(std::string node, int levels)
{
    for (int i = 0; i < levels; ++i) {
        std::string wrapped = R"({"type": "array", "maxItems": 5, "items": )";
        wrapped += node;
        wrapped += '}';
        node = std::move(wrapped);
    }
    return node;
}

constexpr std::string_view kList =
    R"({"type": "array", "items": {"type": "string"}, "maxItems": 5})";
constexpr std::string_view kGroup =
    R"({"type": "object", "properties": {"a": {"type": "boolean"}}})";
constexpr std::string_view kMap =
    R"({"type": "object", "additionalProperties": {"type": "integer"}, "maxProperties": 3})";

class TestValueSchema : public QObject
{
    Q_OBJECT

  private slots:
    void exampleSchema();
    void minimalNodes();
    void scalarsPassThrough();
    void texts();
    void keywordPlacement();
    void conflicts();
    void lists();
    void itemKeys();
    void groups();
    void fieldOrder();
    void maps();
    void nesting();
    void defaults();
    void errorPaths();
    void manyFields();
    void definitions();
    void references();
    void outlivesDefinitions();
    void referenceKeywords();
    void referenceNesting();
    void referencesInLists();
};

void TestValueSchema::exampleSchema()
{
    const std::filesystem::path path =
        std::filesystem::path(HYPRCONFIG_TEST_DATA_DIR) / "schemas/example_shell/1.0.json";
    auto bytes = json::readFile(path, json::schemaFileLimits.maxBytes);
    const auto *text = std::get_if<std::string>(&bytes);
    QVERIFY2(text, path.string().c_str());
    const json::Value file = parsed(*text);

    // Every $defs entry and every option read, the options with $ref included.
    const auto defsResult = parseDefinitions(*file.find("$defs"));
    QVERIFY(std::holds_alternative<Definitions>(defsResult));
    const auto &definitions = std::get<Definitions>(defsResult);
    QVERIFY(definitions.find("gradient") != nullptr);
    std::size_t composites = 0;
    std::size_t refs = 0;
    for (const json::Member &option : file.find("options")->members()) {
        const auto result = parseValueSchema(option.value, kRoot, definitions);
        QVERIFY2(std::holds_alternative<ValueSchema>(result), option.key.c_str());
        const auto &schema = std::get<ValueSchema>(result);
        composites += schema.kind != Kind::Scalar ? 1 : 0;
        refs += schema.kind == Kind::Ref ? 1 : 0;
    }
    QVERIFY2(composites >= 11, QByteArray::number(static_cast<qulonglong>(composites)).constData());
    QVERIFY2(refs >= 2, QByteArray::number(static_cast<qulonglong>(refs)).constData());

    const json::Value &options = *file.find("options");
    const auto margins =
        std::get<ValueSchema>(parseValueSchema(*options.find("panel.margins"), kRoot));
    QCOMPARE(margins.kind, Kind::Group);
    QVERIFY(margins.fields.size() >= 2);
    QVERIFY(margins.defaultValue.has_value());

    auto entries = std::get<ValueSchema>(parseValueSchema(*options.find("panel.entries"), kRoot));
    QCOMPARE(entries.kind, Kind::List);
    QCOMPARE(entries.items->kind, Kind::Group);
    QVERIFY(!entries.itemKey.empty());
    QVERIFY(entries.ordered);

    const auto hidden =
        std::get<ValueSchema>(parseValueSchema(*options.find("panel.hidden_items"), kRoot));
    QVERIFY(hidden.uniqueItems);
    const auto lock =
        std::get<ValueSchema>(parseValueSchema(*options.find("idle.lock_command"), kRoot));
    QVERIFY(lock.executes);

    auto game = std::get<ValueSchema>(parseValueSchema(*options.find("game_mode.options"), kRoot));
    QCOMPARE(game.kind, Kind::Map);
    QCOMPARE(game.keys.format, std::optional<Format>(Format::HyprlandOption));
    QCOMPARE(game.entries->kind, Kind::Scalar);

    // idle.steps uses all 3 levels: a list of groups with an x-anyType that lists array-of-string.
    QVERIFY(
        std::holds_alternative<ValueSchema>(parseValueSchema(*options.find("idle.steps"), kRoot)));
}

void TestValueSchema::minimalNodes()
{
    QCOMPARE(schemaOf(kList).kind, Kind::List);
    QCOMPARE(schemaOf(kGroup).kind, Kind::Group);
    QCOMPARE(schemaOf(kMap).kind, Kind::Map);
    QCOMPARE(schemaOf(kMap).keys.format, std::optional<Format>(Format::Identifier));
    QCOMPARE(schemaOf(kMap).keys.maxLength, kMaxStringLength);

    QCOMPARE(codeOf(R"({"type": "array", "maxItems": 5})"), SchemaErrorCode::MissingKeyword);
    QCOMPARE(codeOf(R"({"type": "array", "items": {"type": "string"}})"),
             SchemaErrorCode::MissingKeyword);
    QCOMPARE(codeOf(R"({"type": "object"})"), SchemaErrorCode::MissingKeyword);
    QCOMPARE(codeOf(R"({"type": "object", "maxProperties": 3})"), SchemaErrorCode::MissingKeyword);
    QCOMPARE(codeOf(R"({"type": "object", "additionalProperties": {"type": "integer"}})"),
             SchemaErrorCode::MissingKeyword);

    // At an option's root, title and default are required (§4), for composites too.
    QCOMPARE(codeOf(kList, kRoot), SchemaErrorCode::MissingKeyword);
    QCOMPARE(codeOf(R"({"type": "array", "items": {"type": "string"}, "maxItems": 5,
                        "title": "T", "default": []})",
                    kRoot),
             std::nullopt);
    QCOMPARE(codeOf(R"({"type": "array", "items": {"type": "string"}, "maxItems": 5,
                        "title": "T", "x-scopes": ["global"], "default": []})",
                    kRoot),
             std::nullopt);
    // Root-only keywords are unknown below the root.
    QCOMPARE(codeOf(R"({"type": "array", "items": {"type": "string"}, "maxItems": 5,
                        "x-scopes": ["global"]})"),
             SchemaErrorCode::UnknownKeyword);
    // Children are never roots.
    QCOMPARE(
        codeOf(R"({"type": "array", "maxItems": 5, "items": {"type": "string", "x-scopes": 1}})",
               kRoot),
        SchemaErrorCode::UnknownKeyword);

    const ValueSchema annotated = schemaOf(R"({"type": "object", "title": "T", "description": "D",
        "$comment": "C", "deprecated": true, "readOnly": true,
        "properties": {"a": {"type": "boolean"}}})");
    QCOMPARE(annotated.title, std::string("T"));
    QCOMPARE(annotated.description, std::string("D"));
    QCOMPARE(annotated.comment, std::string("C"));
    QVERIFY(annotated.deprecated && annotated.readOnly);
    QCOMPARE(codeOf(R"({"type": "object", "title": 1, "properties": {"a": {"type": "boolean"}}})"),
             SchemaErrorCode::WrongKeywordType);
    QCOMPARE(
        codeOf(
            R"({"type": "array", "readOnly": "yes", "items": {"type": "string"}, "maxItems": 5})"),
        SchemaErrorCode::WrongKeywordType);
}

void TestValueSchema::scalarsPassThrough()
{
    // Scalar nodes are read by parseScalarSchema(), with the same results.
    const ValueSchema scalar = schemaOf(R"({"type": "integer", "minimum": 1, "x-unit": "px"})");
    QCOMPARE(scalar.kind, Kind::Scalar);
    QCOMPARE(scalar.scalar.number.minimum, std::optional<double>(1));
    QCOMPARE(codeOf(R"({"type": "integer", "minLength": 1})"), SchemaErrorCode::NotForThisType);
    QCOMPARE(codeOf(R"({"type": "null"})"), SchemaErrorCode::BadKeywordValue);
    QCOMPARE(codeOf(R"({"type": 5})"), SchemaErrorCode::WrongKeywordType);
    QCOMPARE(codeOf("[]"), SchemaErrorCode::NotAnObject);
    // parseScalarSchema() alone still refuses composites.
    const json::Value list = parsed(kList);
    auto result = parseScalarSchema(list, kNested);
    QCOMPARE(std::get<SchemaError>(result).code, SchemaErrorCode::NotSupportedYet);
}

void TestValueSchema::keywordPlacement()
{
    // A keyword of another kind, scalar keywords included, is NotForThisType at its member.
    for (const std::string_view keyword : {
             "enum"sv,
             "format"sv,
             "minimum"sv,
             "minLength"sv,
             "x-unit"sv,
             "x-step"sv,
             "x-alpha"sv,
             "x-enumLabels"sv,
             "x-enumCaseInsensitive"sv,
             "properties"sv,
             "required"sv,
             "x-order"sv,
             "additionalProperties"sv,
             "propertyNames"sv,
             "minProperties"sv,
             "maxProperties"sv,
         }) {
        const std::string node = R"({"type": "array", ")" + std::string(keyword) +
                                 R"(": 1, "items": {"type": "string"}, "maxItems": 5})";
        QVERIFY2(isError(node, SchemaErrorCode::NotForThisType, 1), show(keyword).constData());
    }
    for (const std::string_view keyword : {
             "items"sv,
             "minItems"sv,
             "maxItems"sv,
             "uniqueItems"sv,
             "x-ordered"sv,
             "x-itemKey"sv,
             "x-executes"sv,
             "additionalProperties"sv,
             "propertyNames"sv,
             "minProperties"sv,
             "maxProperties"sv,
             "enum"sv,
             "maxLength"sv,
         }) {
        if (keyword == "additionalProperties") {
            continue; // with properties, it is a conflict (below)
        }
        const std::string node = R"({"type": "object", ")" + std::string(keyword) +
                                 R"(": 1, "properties": {"a": {"type": "boolean"}}})";
        QVERIFY2(isError(node, SchemaErrorCode::NotForThisType, 1), show(keyword).constData());
    }
    for (const std::string_view keyword : {
             "items"sv,
             "maxItems"sv,
             "required"sv,
             "x-order"sv,
             "x-executes"sv,
             "x-ordered"sv,
             "format"sv,
         }) {
        const std::string node = R"({"type": "object", ")" + std::string(keyword) +
                                 R"(": 1, "additionalProperties": {"type": "integer"},
                                   "maxProperties": 3})";
        QVERIFY2(isError(node, SchemaErrorCode::NotForThisType, 1), show(keyword).constData());
    }
    // The first misplaced keyword in file order.
    QVERIFY(isError(R"({"type": "array", "items": {"type": "string"}, "maxItems": 5,
                        "format": "color", "enum": [1]})",
                    SchemaErrorCode::NotForThisType, 3));
    // Unknown keywords stay unknown.
    QVERIFY(isError(R"({"type": "array", "items": {"type": "string"}, "maxItems": 5,
                        "contains": {}})",
                    SchemaErrorCode::UnknownKeyword, 3));
    QVERIFY(isError(R"({"type": "object", "patternProperties": {},
                        "properties": {"a": {"type": "boolean"}}})",
                    SchemaErrorCode::UnknownKeyword, 1));
}

void TestValueSchema::conflicts()
{
    QVERIFY(isError(R"({"type": "object", "properties": {"a": {"type": "boolean"}},
                        "additionalProperties": {"type": "integer"}, "maxProperties": 3})",
                    SchemaErrorCode::ConflictingKeywords, 2));
    QVERIFY(isError(R"({"type": "array", "x-anyType": ["string", "integer"],
                        "items": {"type": "string"}, "maxItems": 5})",
                    SchemaErrorCode::ConflictingKeywords, 1));
    QVERIFY(isError(R"({"type": "array", "$ref": "#/$defs/x", "items": {"type": "string"},
                        "maxItems": 5})",
                    SchemaErrorCode::ConflictingKeywords, 0));
    // Without $defs, every $ref names nothing.
    QCOMPARE(codeOf(R"({"$ref": "#/$defs/x"})"), SchemaErrorCode::BadReference);
    // additionalProperties is a schema only (§5.1), items a single schema (§5.5).
    QVERIFY(isError(R"({"type": "object", "additionalProperties": true, "maxProperties": 3})",
                    SchemaErrorCode::WrongKeywordType, 1));
    QVERIFY(isError(R"({"type": "array", "items": [{"type": "string"}], "maxItems": 5})",
                    SchemaErrorCode::WrongKeywordType, 1));
    QVERIFY(
        isError(R"({"type": "object", "properties": []})", SchemaErrorCode::WrongKeywordType, 1));
}

void TestValueSchema::lists()
{
    const ValueSchema list = schemaOf(R"({"type": "array", "items": {"type": "integer"},
        "minItems": 1, "maxItems": 1000, "uniqueItems": true, "x-ordered": true})");
    QCOMPARE(list.minItems, std::size_t{1});
    QCOMPARE(list.maxItems, std::size_t{1000});
    QVERIFY(list.uniqueItems && list.ordered);
    QCOMPARE(list.items->kind, Kind::Scalar);

    QVERIFY(isError(R"({"type": "array", "items": {"type": "string"}, "maxItems": 1001})",
                    SchemaErrorCode::BadKeywordValue, 2));
    QVERIFY(isError(R"({"type": "array", "items": {"type": "string"}, "maxItems": -1})",
                    SchemaErrorCode::BadKeywordValue, 2));
    QVERIFY(isError(R"({"type": "array", "items": {"type": "string"}, "maxItems": 1.5})",
                    SchemaErrorCode::BadKeywordValue, 2));
    QVERIFY(isError(R"({"type": "array", "items": {"type": "string"}, "maxItems": "5"})",
                    SchemaErrorCode::WrongKeywordType, 2));
    QCOMPARE(codeOf(R"({"type": "array", "items": {"type": "string"}, "minItems": 6,
                        "maxItems": 5})"),
             SchemaErrorCode::NoValidValue);
    QCOMPARE(codeOf(R"({"type": "array", "items": {"type": "string"}, "minItems": 5,
                        "maxItems": 5})"),
             std::nullopt);
    QVERIFY(isError(R"({"type": "array", "items": {"type": "string"}, "maxItems": 5,
                        "x-ordered": 1})",
                    SchemaErrorCode::WrongKeywordType, 3));

    // uniqueItems only on lists of scalars (§5.5).
    QVERIFY(isError(R"({"type": "array", "uniqueItems": true, "maxItems": 5,
                        "items": {"type": "object", "properties": {"a": {"type": "boolean"}}}})",
                    SchemaErrorCode::NotForThisType, 1));
    QVERIFY(isError(R"({"type": "array", "uniqueItems": false, "maxItems": 5,
                        "items": {"type": "array", "items": {"type": "string"}, "maxItems": 5}})",
                    SchemaErrorCode::NotForThisType, 1));
    QVERIFY(isError(R"({"type": "array", "uniqueItems": true, "maxItems": 5,
                        "items": {"x-anyType": ["string", "array-of-string"], "maxItems": 5}})",
                    SchemaErrorCode::NotForThisType, 1));
    QCOMPARE(codeOf(R"({"type": "array", "uniqueItems": true, "maxItems": 5,
                        "items": {"x-anyType": ["string", "integer"]}})"),
             std::nullopt);

    // x-executes on a list only when its items are strings (§5.7).
    QVERIFY(schemaOf(R"({"type": "array", "x-executes": true, "maxItems": 5,
                         "items": {"type": "string"}})")
                .executes);
    QVERIFY(isError(R"({"type": "array", "x-executes": true, "maxItems": 5,
                        "items": {"type": "integer"}})",
                    SchemaErrorCode::NotForThisType, 1));
    QVERIFY(isError(R"({"type": "array", "x-executes": true, "maxItems": 5,
                        "items": {"x-anyType": ["string", "array-of-string"], "maxItems": 5}})",
                    SchemaErrorCode::NotForThisType, 1));
    QVERIFY(isError(R"({"type": "array", "x-executes": true, "maxItems": 5,
                        "items": {"type": "object", "properties": {"a": {"type": "string"}}}})",
                    SchemaErrorCode::NotForThisType, 1));
    QVERIFY(isError(R"({"type": "array", "x-executes": "yes", "maxItems": 5,
                        "items": {"type": "string"}})",
                    SchemaErrorCode::WrongKeywordType, 1));
}

void TestValueSchema::itemKeys()
{
    static constexpr std::string_view head = R"({"type": "array", "maxItems": 5, "x-itemKey": )";
    const auto node = [](std::string_view key, std::string_view items) {
        return std::string(head) + std::string(key) + R"(, "items": )" + std::string(items) + "}";
    };
    static constexpr std::string_view group =
        R"({"type": "object", "required": ["name", "id", "on", "any"],
        "x-order": ["name", "id", "on", "any", "free"],
        "properties": {"name": {"type": "string"}, "id": {"type": "integer"},
                       "on": {"type": "boolean"}, "any": {"x-anyType": ["string", "integer"]},
                       "free": {"type": "string"}}})";
    QCOMPARE(schemaOf(node(R"("name")", group)).itemKey, std::string("name"));
    QCOMPARE(schemaOf(node(R"("id")", group)).itemKey, std::string("id"));
    // Not a field, not required, or not a string or integer.
    for (const std::string_view key : {R"("nope")"sv, R"("free")"sv, R"("on")"sv, R"("any")"sv}) {
        QVERIFY2(isError(node(key, group), SchemaErrorCode::BadKeywordValue, 2),
                 show(key).constData());
    }
    QVERIFY(isError(node("1", group), SchemaErrorCode::WrongKeywordType, 2));
    // Only on a list of groups.
    QVERIFY(
        isError(node(R"("name")", R"({"type": "string"})"), SchemaErrorCode::NotForThisType, 2));
}

void TestValueSchema::groups()
{
    const ValueSchema group = schemaOf(R"({"type": "object", "required": ["b"],
        "x-order": ["b", "a"],
        "properties": {"a": {"type": "boolean"}, "b": {"type": "string"}}})");
    QCOMPARE(group.fields.size(), std::size_t{2});
    QCOMPARE(group.fields[0].name, std::string("b"));
    QVERIFY(group.fields[0].required);
    QVERIFY(!group.fields[1].required);

    QVERIFY(
        isError(R"({"type": "object", "properties": {}})", SchemaErrorCode::BadKeywordValue, 1));
    // Property names use the path segment syntax (§5.5, §9.2): the error is at the property.
    const std::vector<std::string> badNames = {
        "1a", "a/b", "a:b", "", "a.b", "-a", "\u00e9", std::string(65, 'a'),
    };
    for (const std::string &name : badNames) {
        const std::string node =
            R"({"type": "object", "properties": {"ok": {"type": "boolean"}, ")" + name +
            R"(": {"type": "boolean"}}, "x-order": ["ok"]})";
        QVERIFY2(isError(node, SchemaErrorCode::BadKeywordValue, 1, {1}), show(name).constData());
    }
    QCOMPARE(codeOf(R"({"type": "object", "properties": {"_a-B9": {"type": "boolean"}}})"),
             std::nullopt);

    // required: an array of property names, each listed once.
    static constexpr std::string_view two = R"("properties": {"a": {"type": "boolean"},
        "b": {"type": "boolean"}}, "x-order": ["a", "b"])";
    const auto withRequired = [](std::string_view required) {
        return R"({"type": "object", "required": )" + std::string(required) + ", " +
               std::string(two) + "}";
    };
    QCOMPARE(codeOf(withRequired(R"([])")), std::nullopt);
    QCOMPARE(codeOf(withRequired(R"(["a", "b"])")), std::nullopt);
    QVERIFY(isError(withRequired(R"(["c"])"), SchemaErrorCode::BadKeywordValue, 1));
    QVERIFY(isError(withRequired(R"(["a", "a"])"), SchemaErrorCode::BadKeywordValue, 1));
    QVERIFY(isError(withRequired(R"([1])"), SchemaErrorCode::WrongKeywordType, 1));
    QVERIFY(isError(withRequired(R"("a")"), SchemaErrorCode::WrongKeywordType, 1));
}

void TestValueSchema::fieldOrder()
{
    static constexpr std::string_view props = R"("properties": {"a": {"type": "boolean"},
        "b": {"type": "boolean"}, "c": {"type": "boolean"}})";
    const auto withOrder = [](std::string_view order) {
        return R"({"type": "object", "x-order": )" + std::string(order) + ", " +
               std::string(props) + "}";
    };
    const ValueSchema ordered = schemaOf(withOrder(R"(["c", "a", "b"])"));
    QCOMPARE(ordered.fields[0].name, std::string("c"));
    QCOMPARE(ordered.fields[1].name, std::string("a"));
    QCOMPARE(ordered.fields[2].name, std::string("b"));
    // Required with two or more properties; must list each exactly once.
    QCOMPARE(codeOf(R"({"type": "object", )" + std::string(props) + "}"),
             SchemaErrorCode::MissingKeyword);
    for (const std::string_view order : {
             R"(["a", "b"])"sv,
             R"(["a", "b", "c", "c"])"sv,
             R"(["a", "b", "d"])"sv,
             R"(["a", "a", "b"])"sv,
             R"([])"sv,
         }) {
        QVERIFY2(isError(withOrder(order), SchemaErrorCode::BadKeywordValue, 1),
                 show(order).constData());
    }
    QVERIFY(isError(withOrder(R"(["a", "b", 3])"), SchemaErrorCode::WrongKeywordType, 1));
    QVERIFY(isError(withOrder(R"("abc")"), SchemaErrorCode::WrongKeywordType, 1));
    // With one property x-order is optional, and must still name it when present.
    QCOMPARE(
        codeOf(R"({"type": "object", "x-order": ["a"], "properties": {"a": {"type": "boolean"}}})"),
        std::nullopt);
    QVERIFY(
        isError(R"({"type": "object", "x-order": ["b"], "properties": {"a": {"type": "boolean"}}})",
                SchemaErrorCode::BadKeywordValue, 1));
    QVERIFY(
        isError(R"({"type": "object", "x-order": [], "properties": {"a": {"type": "boolean"}}})",
                SchemaErrorCode::BadKeywordValue, 1));
}

void TestValueSchema::maps()
{
    const ValueSchema map = schemaOf(R"({"type": "object", "minProperties": 1,
        "maxProperties": 1000, "additionalProperties": {"type": "integer"},
        "propertyNames": {"format": "monitor", "minLength": 2, "maxLength": 10}})");
    QCOMPARE(map.minEntries, std::size_t{1});
    QCOMPARE(map.maxEntries, std::size_t{1000});
    QCOMPARE(map.keys.format, std::optional<Format>(Format::Monitor));
    QCOMPARE(map.keys.minLength, std::size_t{2});
    QCOMPARE(map.keys.maxLength, std::size_t{10});
    // Without a format, keys are identifiers (§5.5).
    QCOMPARE(schemaOf(R"({"type": "object", "maxProperties": 3, "propertyNames": {"maxLength": 9},
                          "additionalProperties": {"type": "integer"}})")
                 .keys.format,
             std::optional<Format>(Format::Identifier));
    for (const std::string_view format : {"identifier"sv, "workspace"sv, "hyprland-option"sv}) {
        const std::string node = R"({"type": "object", "maxProperties": 3, "propertyNames":
            {"format": ")" + std::string(format) +
                                 R"("}, "additionalProperties": {"type": "integer"}})";
        QVERIFY2(codeOf(node) == std::nullopt, show(format).constData());
    }

    // Errors inside propertyNames have the path {propertyNames}.
    const auto withNames = [](std::string_view names) {
        return R"({"type": "object", "maxProperties": 3, "propertyNames": )" + std::string(names) +
               R"(, "additionalProperties": {"type": "integer"}})";
    };
    for (const std::string_view format :
         {R"("color")"sv, R"("path")"sv, R"("regex")"sv, R"("x")"sv}) {
        QVERIFY2(isError(withNames(R"({"format": )" + std::string(format) + "}"),
                         SchemaErrorCode::BadKeywordValue, 0, {2}),
                 show(format).constData());
    }
    QVERIFY(isError(withNames(R"({"format": 1})"), SchemaErrorCode::WrongKeywordType, 0, {2}));
    QVERIFY(isError(withNames(R"({"maxLength": 4097})"), SchemaErrorCode::BadKeywordValue, 0, {2}));
    QVERIFY(isError(withNames(R"({"minLength": 3, "maxLength": 2})"), SchemaErrorCode::NoValidValue,
                    kNoMember, {2}));
    // Only format, minLength and maxLength: annotations and type too are refused.
    for (const std::string_view keyword :
         {"type"sv, "title"sv, "enum"sv, "$comment"sv, "default"sv}) {
        QVERIFY2(isError(withNames(R"({"minLength": 1, ")" + std::string(keyword) + R"(": "x"})"),
                         SchemaErrorCode::NotForThisType, 1, {2}),
                 show(keyword).constData());
    }
    QVERIFY(isError(withNames(R"({"pattern": "x"})"), SchemaErrorCode::UnknownKeyword, 0, {2}));
    QVERIFY(isError(withNames(R"(true)"), SchemaErrorCode::WrongKeywordType, 2));

    QVERIFY(isError(R"({"type": "object", "maxProperties": 1001,
                        "additionalProperties": {"type": "integer"}})",
                    SchemaErrorCode::BadKeywordValue, 1));
    QCOMPARE(codeOf(R"({"type": "object", "minProperties": 4, "maxProperties": 3,
                        "additionalProperties": {"type": "integer"}})"),
             SchemaErrorCode::NoValidValue);
}

void TestValueSchema::nesting()
{
    const std::string scalar = R"({"type": "string"})";
    const std::string arrays = R"({"x-anyType": ["string", "array-of-string"], "maxItems": 5})";
    QCOMPARE(codeOf(inLists(scalar, 3)), std::nullopt);
    // Four levels: the innermost list is at member 2 of three lists.
    QVERIFY(isError(inLists(scalar, 4), SchemaErrorCode::TooDeep, 0, {2, 2, 2}));
    // An x-anyType that lists array-of-string counts as a list (§5.5).
    QCOMPARE(codeOf(inLists(arrays, 2)), std::nullopt);
    QVERIFY(isError(inLists(arrays, 3), SchemaErrorCode::TooDeep, 0, {2, 2, 2}));
    QCOMPARE(codeOf(inLists(R"({"x-anyType": ["string", "integer"]})", 3)), std::nullopt);
    // Groups and maps count the same way.
    const std::string group =
        R"({"type": "object", "properties": {"a": )" + inLists(scalar, 2) + "}}";
    QCOMPARE(codeOf(group), std::nullopt);
    const std::string map =
        R"({"type": "object", "maxProperties": 3, "additionalProperties": )" + group + "}";
    QVERIFY(isError(map, SchemaErrorCode::TooDeep, 0, {2, 1, 0, 2}));
    // A fourth level is TooDeep however incomplete it is.
    QVERIFY(isError(inLists(R"({"type": "object"})", 3), SchemaErrorCode::TooDeep, 0, {2, 2, 2}));
}

void TestValueSchema::defaults()
{
    static constexpr std::string_view list =
        R"({"type": "array", "uniqueItems": true, "minItems": 1,
        "maxItems": 3, "items": {"type": "integer", "maximum": 9}, "default": )";
    const auto listWith = [](std::string_view value) {
        return std::string(list) + std::string(value) + "}";
    };
    QCOMPARE(codeOf(listWith("[1, 2]")), std::nullopt);
    QVERIFY(schemaOf(listWith("[1, 2]")).defaultValue.has_value());
    const auto issueOf = [](const std::string &node) {
        const std::optional<SchemaError> failure = errorOf(node);
        return failure && failure->code == SchemaErrorCode::BadDefault ? failure->valueIssue
                                                                       : std::optional<IssueCode>();
    };
    QCOMPARE(issueOf(listWith("{}")), std::optional(IssueCode::WrongType));
    QCOMPARE(issueOf(listWith("[]")), std::optional(IssueCode::TooFewItems));
    QCOMPARE(issueOf(listWith("[1, 2, 3, 4]")), std::optional(IssueCode::TooManyItems));
    QCOMPARE(issueOf(listWith("[1, 1.0]")), std::optional(IssueCode::DuplicateItem));
    QCOMPARE(issueOf(listWith("[1, 10]")), std::optional(IssueCode::AboveMaximum));
    QCOMPARE(issueOf(listWith(R"([1, "2"])")), std::optional(IssueCode::WrongType));

    static constexpr std::string_view group = R"({"type": "object", "required": ["a"],
        "x-order": ["a", "b"], "properties": {"a": {"type": "integer"},
        "b": {"type": "string", "maxLength": 2}}, "default": )";
    const auto groupWith = [](std::string_view value) {
        return std::string(group) + std::string(value) + "}";
    };
    QCOMPARE(codeOf(groupWith(R"({"a": 1})")), std::nullopt);
    QCOMPARE(codeOf(groupWith(R"({"b": "x", "a": 1})")), std::nullopt);
    QCOMPARE(issueOf(groupWith(R"({"b": "x"})")), std::optional(IssueCode::MissingField));
    QCOMPARE(issueOf(groupWith(R"({"a": 1, "b": "xyz"})")), std::optional(IssueCode::TooLong));
    QCOMPARE(issueOf(groupWith("[]")), std::optional(IssueCode::WrongType));
    // A field the group does not list: BadDefault without a value issue.
    const std::optional<SchemaError> extra = errorOf(groupWith(R"({"a": 1, "c": 2})"));
    const SchemaError fault = extra.value_or(SchemaError{});
    QCOMPARE(fault.code, SchemaErrorCode::BadDefault);
    QVERIFY(!fault.valueIssue);
    QCOMPARE(fault.member, std::size_t{4});

    static constexpr std::string_view map = R"({"type": "object", "maxProperties": 2,
        "propertyNames": {"format": "hyprland-option"},
        "additionalProperties": {"x-anyType": ["integer", "boolean"]}, "default": )";
    const auto mapWith = [](std::string_view value) {
        return std::string(map) + std::string(value) + "}";
    };
    QCOMPARE(codeOf(mapWith(R"({"general:gaps_in": 0, "animations:enabled": false})")),
             std::nullopt);
    QCOMPARE(issueOf(mapWith(R"({"general gaps": 0})")), std::optional(IssueCode::BadKey));
    QCOMPARE(issueOf(mapWith(R"({"a:b": "x"})")), std::optional(IssueCode::WrongType));
    QCOMPARE(issueOf(mapWith(R"({"a:b": 1, "a:c": 2, "a:d": 3})")),
             std::optional(IssueCode::TooManyEntries));
    QCOMPARE(issueOf(R"({"type": "object", "minProperties": 1, "maxProperties": 2,
                         "additionalProperties": {"type": "integer"}, "default": {}})"),
             std::optional(IssueCode::TooFewEntries));

    // uniqueItems compares as in §5.2: numbers by mathematical value, exactly.
    const auto uniqueWith = [](std::string_view items, std::string_view value) {
        return R"({"type": "array", "uniqueItems": true, "maxItems": 9, "items": )" +
               std::string(items) + R"(, "default": )" + std::string(value) + "}";
    };
    for (const std::string_view value : {
             "[1, 2, 1]"sv,
             "[0, -0.0]"sv,
             "[9007199254740992, 9007199254740992.0]"sv,
             "[0.5, 2, 0.5]"sv,
             "[-9223372036854775808, -9223372036854775808.0]"sv,
         }) {
        QVERIFY2(issueOf(uniqueWith(R"({"type": "number"})", value)) == IssueCode::DuplicateItem,
                 show(value).constData());
    }
    for (const std::string_view value : {
             "[1, 2, 3]"sv,
             "[9007199254740993, 9007199254740992.0]"sv,
             "[0.5, 1, 1.5]"sv,
             "[-1, -0.5, 0]"sv,
             "[9223372036854775807, 9223372036854775808.0]"sv,
             "[1e300, 1]"sv,
         }) {
        QVERIFY2(codeOf(uniqueWith(R"({"type": "number"})", value)) == std::nullopt,
                 show(value).constData());
    }
    QCOMPARE(issueOf(uniqueWith(R"({"type": "string"})", R"(["b", "a", "b"])")),
             std::optional(IssueCode::DuplicateItem));
    QCOMPARE(codeOf(uniqueWith(R"({"type": "string"})", R"(["b", "a", "B"])")), std::nullopt);
    QCOMPARE(issueOf(uniqueWith(R"({"type": "boolean"})", "[false, true, false]")),
             std::optional(IssueCode::DuplicateItem));
    QCOMPARE(issueOf(uniqueWith(R"({"x-anyType": ["boolean", "integer", "string"]})",
                                R"([true, "1", 1, "true", 1.0])")),
             std::optional(IssueCode::DuplicateItem));
    QCOMPARE(codeOf(uniqueWith(R"({"x-anyType": ["boolean", "integer", "string"]})",
                               R"([true, "1", 1, "true"])")),
             std::nullopt);

    // Defaults deep inside are checked with their own node.
    QVERIFY(isError(R"({"type": "array", "maxItems": 5,
                        "items": {"type": "object", "properties": {"a": {"type": "integer",
                        "default": "x"}}}})",
                    SchemaErrorCode::BadDefault, 1, {2, 1, 0}));
    // Command fields may have defaults: they are shown, never written (§13, rule 4).
    QCOMPARE(codeOf(R"({"type": "array", "x-executes": true, "maxItems": 5,
                        "items": {"type": "string"}, "default": ["lock"]})"),
             std::nullopt);
}

void TestValueSchema::errorPaths()
{
    // In items: {items}.
    QVERIFY(isError(R"({"type": "array", "maxItems": 5, "items": {"type": "string", "x-foo": 1}})",
                    SchemaErrorCode::UnknownKeyword, 1, {2}));
    QVERIFY(isError(R"({"type": "array", "maxItems": 5, "items": 5})",
                    SchemaErrorCode::WrongKeywordType, 2));
    // In a field: {properties, field}.
    QVERIFY(isError(R"({"type": "object", "x-order": ["a", "b"], "properties":
                        {"a": {"type": "boolean"}, "b": {"type": "integer", "minLength": 1}}})",
                    SchemaErrorCode::NotForThisType, 1, {2, 1}));
    QVERIFY(isError(R"({"type": "object", "properties": {"a": []}})", SchemaErrorCode::NotAnObject,
                    kNoMember, {1, 0}));
    // In a map's values: {additionalProperties}.
    QVERIFY(isError(R"({"type": "object", "maxProperties": 3,
                        "additionalProperties": {"type": "integer", "minimum": 5, "maximum": 1}})",
                    SchemaErrorCode::NoValidValue, kNoMember, {2}));
    // Three levels down: list → group → map → scalar.
    QVERIFY(isError(R"({"type": "array", "maxItems": 5, "items": {"type": "object", "properties":
                        {"m": {"type": "object", "maxProperties": 3,
                        "additionalProperties": {"type": "string", "format": "nope"}}}}})",
                    SchemaErrorCode::BadKeywordValue, 1, {2, 1, 0, 2}));
}

void TestValueSchema::manyFields()
{
    // A group with many fields, `x-order` in reverse, every field required and set in the
    // default. Lookups by name keep this fast; linear ones would take quadratic time.
    constexpr int count = 20000;
    std::string properties;
    std::string order;
    std::string fill;
    for (int i = 0; i < count; ++i) {
        const std::string separator = i == 0 ? "" : ",";
        const std::string name = "\"f" + std::to_string(i) + "\"";
        properties += separator + name + R"(: {"type": "integer"})";
        order += separator + "\"f" + std::to_string(count - 1 - i) + "\"";
        fill += separator + name + ": 1";
    }
    const std::string node = R"({"type": "object", "properties": {)" + properties +
                             R"(}, "required": [)" + order + R"(], "x-order": [)" + order +
                             R"(], "default": {)" + fill + "}}";
    const ValueSchema group = schemaOf(node);
    QCOMPARE(group.fields.size(), std::size_t{count});
    QCOMPARE(group.fields.front().name, "f" + std::to_string(count - 1));
    QCOMPARE(group.fields.back().name, std::string("f0"));
    QVERIFY(group.fields[count / 2].required);

    // The same many fields, all optional, in a group inside two lists whose default holds many
    // empty groups: each one costs the same whatever the number of fields.
    const std::string empties = [] {
        std::string list = "[";
        for (int i = 0; i < 1000; ++i) {
            list += i == 0 ? "{}" : ",{}";
        }
        list += ']';
        std::string lists = "[";
        for (int i = 0; i < 300; ++i) {
            lists += (i == 0 ? "" : ",") + list;
        }
        return lists + "]";
    }();
    const std::string nested =
        R"({"type": "array", "maxItems": 1000, "default": )" + empties +
        R"(, "items": {"type": "array", "maxItems": 1000, "items": {"type": "object",
        "properties": {)" +
        properties + R"(}, "x-order": [)" + order + "]}}}";
    QCOMPARE(codeOf(nested), std::nullopt);
}

} // namespace

// Shared by the $ref tests: a group holding a list (2 levels), a scalar and a list of strings.
constexpr std::string_view kDefs = R"({
    "gradient": {
        "type": "object",
        "properties": {
            "colors": {"type": "array", "items": {"type": "string", "format": "color"}, "maxItems": 10},
            "angle": {"type": "integer", "minimum": 0, "maximum": 360}
        },
        "x-order": ["colors", "angle"],
        "required": ["colors"]
    },
    "size": {"type": "integer", "minimum": 0, "maximum": 10, "x-unit": "px"},
    "names": {"type": "array", "items": {"type": "string"}, "maxItems": 4},
    "panel.edge": {"type": "string", "enum": ["top", "bottom"], "x-enumLabels": ["Top", "Bottom"]}
})";

void TestValueSchema::definitions()
{
    const Definitions defs = definitionsOf(kDefs);
    QCOMPARE(defs.entries.size(), std::size_t{4});
    QCOMPARE(defs.entries[0].name, std::string("gradient"));   // file order
    QCOMPARE(defs.entries[3].name, std::string("panel.edge")); // ids may have several segments
    QCOMPARE(defs.find("gradient")->levels, std::size_t{2});
    QCOMPARE(defs.find("size")->levels, std::size_t{0});
    QCOMPARE(defs.find("names")->levels, std::size_t{1});
    QCOMPARE(defs.find("size")->schema->kind, Kind::Scalar);
    QVERIFY(defs.find("Size") == nullptr);
    QVERIFY(defs.find("") == nullptr);
    QCOMPARE(definitionsOf("{}").entries.size(), std::size_t{0});

    QVERIFY(isDefinitionsError("[]", SchemaErrorCode::NotAnObject, kNoMember));
    // Names use the id syntax (§3).
    QVERIFY(
        isDefinitionsError(R"({"Bad": {"type": "string"}})", SchemaErrorCode::BadKeywordValue, 0));
    QVERIFY(
        isDefinitionsError(R"({"a..b": {"type": "string"}})", SchemaErrorCode::BadKeywordValue, 0));
    QVERIFY(isDefinitionsError(R"({"a": {"type": "string"}, "a-b": {"type": "string"}})",
                               SchemaErrorCode::BadKeywordValue, 1));
    // An entry is read as a nested node: defaults checked, root-only keywords unknown.
    QVERIFY(isDefinitionsError(R"({"a": {"type": "string", "default": 3}})",
                               SchemaErrorCode::BadDefault, 1, {0}));
    QVERIFY(isDefinitionsError(R"({"a": {"type": "string", "x-scopes": ["global"]}})",
                               SchemaErrorCode::UnknownKeyword, 1, {0}));
    QVERIFY(isDefinitionsError(R"({"a": "string"})", SchemaErrorCode::NotAnObject, kNoMember, {0}));

    // No $ref inside $defs, at any depth (§5.6).
    QVERIFY(isDefinitionsError(R"({"a": {"type": "string"}, "b": {"$ref": "#/$defs/a"}})",
                               SchemaErrorCode::NestedReference, 0, {1}));
    QVERIFY(isDefinitionsError(
        R"({"a": {"type": "array", "maxItems": 3, "items": {"title": "x", "$ref": "#/$defs/a"}}})",
        SchemaErrorCode::NestedReference, 1, {0, 2}));
    QVERIFY(isDefinitionsError(
        R"({"g": {"type": "object", "properties": {"a": {"$ref": "#/$defs/g"}}}})",
        SchemaErrorCode::NestedReference, 0, {0, 1, 0}));
    QVERIFY(isDefinitionsError(R"({"m": {"type": "object", "maxProperties": 3,
                                         "additionalProperties": {"$ref": "#/$defs/m"}}})",
                               SchemaErrorCode::NestedReference, 0, {0, 2}));
    // Reported as such even with an unknown keyword next to it.
    QVERIFY(isDefinitionsError(R"({"a": {"colour": 1, "$ref": "#/$defs/a"}})",
                               SchemaErrorCode::NestedReference, 1, {0}));
}

void TestValueSchema::references()
{
    const Definitions defs = definitionsOf(kDefs);

    const ValueSchema size = schemaWith(R"({"$ref": "#/$defs/size"})", defs);
    QCOMPARE(size.kind, Kind::Ref);
    QCOMPARE(size.ref, std::string("size"));
    QCOMPARE(resolved(size).kind, Kind::Scalar);
    QCOMPARE(resolved(size).scalar.type, ScalarType::Integer);
    QVERIFY(size.definition == defs.find("size")->schema); // shared, not copied
    QVERIFY(!size.defaultValue.has_value());
    const ValueSchema other = schemaWith(R"({"$ref": "#/$defs/size", "title": "Other"})", defs);
    QVERIFY(other.definition.get() == size.definition.get());
    const ValueSchema plain = schemaOf(R"({"type": "string"})");
    QCOMPARE(&resolved(plain), &plain);

    // The annotations next to $ref belong to the node; the definition keeps its own.
    const ValueSchema gap = schemaWith(R"({"$ref": "#/$defs/size", "title": "Gap",
                                           "description": "Space.", "$comment": "c",
                                           "deprecated": true, "readOnly": true, "default": 4})",
                                       defs);
    QCOMPARE(gap.title, std::string("Gap"));
    QCOMPARE(gap.description, std::string("Space."));
    QCOMPARE(gap.comment, std::string("c"));
    QVERIFY(gap.deprecated && gap.readOnly);
    QVERIFY(gap.defaultValue.has_value() && *gap.defaultValue == parsed("4"));
    QVERIFY(resolved(gap).scalar.title.empty());
    QVERIFY(isErrorWith(R"({"$ref": "#/$defs/size", "title": 3})", defs,
                        SchemaErrorCode::WrongKeywordType, 1));

    // A default next to $ref is checked against the definition.
    QVERIFY(isErrorWith(R"({"$ref": "#/$defs/size", "default": 11})", defs,
                        SchemaErrorCode::BadDefault, 1));
    QVERIFY(isErrorWith(R"({"$ref": "#/$defs/size", "default": "4"})", defs,
                        SchemaErrorCode::BadDefault, 1));
    QCOMPARE(
        errorWith(R"({"$ref": "#/$defs/gradient", "default": {"colors": ["#FFFFFF"], "angle": 3}})",
                  defs),
        std::nullopt);
    QVERIFY(isErrorWith(R"({"$ref": "#/$defs/gradient", "default": {"angle": 3}})", defs,
                        SchemaErrorCode::BadDefault, 1));
    QVERIFY(isErrorWith(R"({"$ref": "#/$defs/gradient", "default": {"colors": [], "x": 1}})", defs,
                        SchemaErrorCode::BadDefault, 1));

    // At an option's root, title and default are required and the keywords of §4 are left to the
    // catalog; below the root those keywords are unknown.
    QVERIFY(isErrorWith(R"({"$ref": "#/$defs/size"})", defs, SchemaErrorCode::MissingKeyword,
                        kNoMember, {}, kRoot));
    QVERIFY(isErrorWith(R"({"$ref": "#/$defs/size", "title": "Gap"})", defs,
                        SchemaErrorCode::MissingKeyword, kNoMember, {}, kRoot));
    QCOMPARE(errorWith(R"({"$ref": "#/$defs/size", "title": "Gap", "default": 2,
                          "x-scopes": ["global", "monitor"], "x-advanced": true})",
                       defs, kRoot),
             std::nullopt);
    QVERIFY(isErrorWith(R"({"$ref": "#/$defs/size", "x-scopes": ["global"]})", defs,
                        SchemaErrorCode::UnknownKeyword, 1));

    // Only `#/$defs/<id>` naming an entry.
    QVERIFY(isErrorWith(R"({"$ref": 3})", defs, SchemaErrorCode::WrongKeywordType, 0));
    QVERIFY(isErrorWith(R"({"$ref": null})", defs, SchemaErrorCode::WrongKeywordType, 0));
    for (const std::string_view bad : {
             R"({"$ref": "#/$defs/nothing"})"sv,
             R"({"$ref": "#/$defs/Size"})"sv,
             R"({"$ref": "#/$defs/"})"sv,
             R"({"$ref": "#/$defs/size/x"})"sv,
             R"({"$ref": "#/defs/size"})"sv,
             R"({"$ref": "#/definitions/size"})"sv,
             R"({"$ref": "size"})"sv,
             R"({"$ref": ""})"sv,
             R"({"$ref": "other.json#/$defs/size"})"sv,
             R"({"$ref": "https://example.com/s.json#/$defs/size"})"sv,
             R"({"$ref": " #/$defs/size"})"sv,
             R"({"$ref": "#/$defs/size "})"sv,
         }) {
        QVERIFY2(isErrorWith(bad, defs, SchemaErrorCode::BadReference, 0), show(bad).constData());
    }
    QCOMPARE(errorWith(R"({"$ref": "#/$defs/panel.edge"})", defs), std::nullopt);
    // A file without $defs.
    QCOMPARE(codeOf(R"({"$ref": "#/$defs/size"})"), SchemaErrorCode::BadReference);
}

// A node read with $ref keeps its definition after the Definitions are gone (run under ASan).
void TestValueSchema::outlivesDefinitions()
{
    std::optional<ValueSchema> kept;
    {
        const Definitions defs = definitionsOf(kDefs);
        kept = schemaWith(
            R"({"type": "array", "maxItems": 3, "items": {"$ref": "#/$defs/gradient"}})", defs);
    }
    QVERIFY(kept.has_value());
    const ValueSchema &items = resolved(*kept->items);
    QCOMPARE(items.kind, Kind::Group);
    QCOMPARE(items.fields.size(), std::size_t{2});
    QCOMPARE(items.fields[0].name, std::string("colors"));
}

void TestValueSchema::referenceKeywords()
{
    const Definitions defs = definitionsOf(kDefs);
    // §5.6: nothing that shapes the value, and none of §5.7, next to $ref.
    for (const std::string_view keyword : {
             "minimum"sv,
             "maximum"sv,
             "exclusiveMinimum"sv,
             "exclusiveMaximum"sv,
             "minLength"sv,
             "maxLength"sv,
             "format"sv,
             "enum"sv,
             "items"sv,
             "minItems"sv,
             "maxItems"sv,
             "uniqueItems"sv,
             "properties"sv,
             "required"sv,
             "additionalProperties"sv,
             "propertyNames"sv,
             "minProperties"sv,
             "maxProperties"sv,
             "x-unit"sv,
             "x-step"sv,
             "x-alpha"sv,
             "x-enumLabels"sv,
             "x-enumDescriptions"sv,
             "x-enumCaseInsensitive"sv,
             "x-ordered"sv,
             "x-itemKey"sv,
             "x-order"sv,
             "x-executes"sv,
         }) {
        std::string node = R"({"$ref": "#/$defs/size", ")";
        node += keyword;
        node += R"(": true})";
        QVERIFY2(isErrorWith(node, defs, SchemaErrorCode::NotForThisType, 1),
                 show(node).constData());
        QVERIFY2(isErrorWith(node, defs, SchemaErrorCode::NotForThisType, 1, {}, kRoot),
                 show(node).constData());
    }
    // The first one in file order.
    QVERIFY(isErrorWith(R"({"title": "t", "x-unit": "px", "$ref": "#/$defs/size", "minimum": 1})",
                        defs, SchemaErrorCode::NotForThisType, 1));
    // A schema has exactly one of type, x-anyType or $ref (§5.8).
    QVERIFY(isErrorWith(R"({"type": "integer", "$ref": "#/$defs/size"})", defs,
                        SchemaErrorCode::ConflictingKeywords, 0));
    QVERIFY(isErrorWith(R"({"$ref": "#/$defs/size", "x-anyType": ["string", "integer"]})", defs,
                        SchemaErrorCode::ConflictingKeywords, 1));
    QVERIFY(isErrorWith(R"({"$ref": "#/$defs/names", "type": "array", "maxItems": 3})", defs,
                        SchemaErrorCode::ConflictingKeywords, 1));
    QVERIFY(isErrorWith(R"({"$ref": "#/$defs/size", "colour": 1})", defs,
                        SchemaErrorCode::UnknownKeyword, 1));
}

void TestValueSchema::referenceNesting()
{
    const std::string scalar = R"({"type": "string"})";
    const std::string defsText =
        R"({"two": )" + inLists(scalar, 2) + R"(, "three": )" + inLists(scalar, 3) +
        R"(, "scalar": )" + scalar +
        R"(, "strings": {"x-anyType": ["string", "array-of-string"], "maxItems": 3}})";
    const Definitions defs = definitionsOf(defsText);
    QCOMPARE(defs.find("two")->levels, std::size_t{2});
    QCOMPARE(defs.find("three")->levels, std::size_t{3});
    QCOMPARE(defs.find("strings")->levels, std::size_t{1});

    // §5.5: levels are counted after $ref is resolved. The error is on the $ref.
    QCOMPARE(errorWith(inLists(R"({"$ref": "#/$defs/two"})", 1), defs), std::nullopt);
    QVERIFY(isErrorWith(inLists(R"({"$ref": "#/$defs/two"})", 2), defs, SchemaErrorCode::TooDeep, 0,
                        {2, 2}));
    QCOMPARE(errorWith(R"({"$ref": "#/$defs/three"})", defs), std::nullopt);
    QVERIFY(isErrorWith(inLists(R"({"title": "x", "$ref": "#/$defs/three"})", 1), defs,
                        SchemaErrorCode::TooDeep, 1, {2}));
    QCOMPARE(errorWith(inLists(R"({"$ref": "#/$defs/strings"})", 2), defs), std::nullopt);
    QVERIFY(isErrorWith(inLists(R"({"$ref": "#/$defs/strings"})", 3), defs,
                        SchemaErrorCode::TooDeep, 0, {2, 2, 2}));
    QCOMPARE(errorWith(inLists(R"({"$ref": "#/$defs/scalar"})", 3), defs), std::nullopt);
    const std::string group = R"({"type": "object", "properties": {"a": {"$ref": "#/$defs/two"}}})";
    QCOMPARE(errorWith(group, defs), std::nullopt);
    QVERIFY(isErrorWith(inLists(group, 1), defs, SchemaErrorCode::TooDeep, 0, {2, 1, 0}));

    // A definition is itself limited to 3 levels.
    QVERIFY(isDefinitionsError(R"({"four": )" + inLists(scalar, 4) + "}", SchemaErrorCode::TooDeep,
                               0, {0, 2, 2, 2}));
}

void TestValueSchema::referencesInLists()
{
    const Definitions defs = definitionsOf(R"({
        "name": {"type": "string", "maxLength": 10},
        "number": {"type": "integer"},
        "entry": {
            "type": "object",
            "properties": {"id": {"type": "string"}, "on": {"type": "boolean"}},
            "x-order": ["id", "on"],
            "required": ["id"]
        }
    })");

    // The list keywords that depend on the items look through $ref.
    const ValueSchema names = schemaWith(R"({"type": "array", "maxItems": 5, "uniqueItems": true,
                                             "items": {"$ref": "#/$defs/name"}, "x-executes": true})",
                                         defs);
    QVERIFY(names.uniqueItems && names.executes);
    QVERIFY(isErrorWith(R"({"type": "array", "maxItems": 5, "uniqueItems": true,
                            "items": {"$ref": "#/$defs/name"}, "default": ["a", "a"]})",
                        defs, SchemaErrorCode::BadDefault, 4));
    QVERIFY(isErrorWith(R"({"type": "array", "maxItems": 5, "items": {"$ref": "#/$defs/entry"},
                            "uniqueItems": true})",
                        defs, SchemaErrorCode::NotForThisType, 3));
    QVERIFY(isErrorWith(R"({"type": "array", "maxItems": 5, "items": {"$ref": "#/$defs/number"},
                            "x-executes": true})",
                        defs, SchemaErrorCode::NotForThisType, 3));
    const ValueSchema entries = schemaWith(R"({"type": "array", "maxItems": 5, "x-itemKey": "id",
                                               "items": {"$ref": "#/$defs/entry"},
                                               "default": [{"id": "a"}, {"id": "b", "on": true}]})",
                                           defs);
    QCOMPARE(entries.itemKey, std::string("id"));
    QCOMPARE(entries.items->kind, Kind::Ref);
    QVERIFY(isErrorWith(R"({"type": "array", "maxItems": 5, "x-itemKey": "on",
                            "items": {"$ref": "#/$defs/entry"}})",
                        defs, SchemaErrorCode::BadKeywordValue, 2));
    // An item key field may itself be a $ref to a string.
    QCOMPARE(errorWith(R"({"type": "array", "maxItems": 5, "x-itemKey": "k", "items": {
                            "type": "object", "properties": {"k": {"$ref": "#/$defs/name"}},
                            "required": ["k"]}})",
                       defs),
             std::nullopt);

    // Defaults of groups and maps check fields and entries that are $refs.
    QVERIFY(isErrorWith(R"({"type": "object", "properties": {"a": {"$ref": "#/$defs/number"}},
                            "default": {"a": "x"}})",
                        defs, SchemaErrorCode::BadDefault, 2));
    QCOMPARE(errorWith(R"({"type": "object", "additionalProperties": {"$ref": "#/$defs/entry"},
                          "maxProperties": 3, "default": {"k": {"id": "x"}}})",
                       defs),
             std::nullopt);
    QVERIFY(isErrorWith(R"({"type": "object", "additionalProperties": {"$ref": "#/$defs/entry"},
                            "maxProperties": 3, "default": {"k": {"on": true}}})",
                        defs, SchemaErrorCode::BadDefault, 3));

    // No $ref in propertyNames: it only takes format and lengths.
    QVERIFY(isErrorWith(R"({"type": "object", "additionalProperties": {"type": "integer"},
                            "maxProperties": 3, "propertyNames": {"$ref": "#/$defs/name"}})",
                        defs, SchemaErrorCode::NotForThisType, 0, {3}));

    // A $ref error deep in a node says where it is.
    QVERIFY(isErrorWith(R"({"type": "object", "properties": {"a": {"$ref": "#/$defs/missing"}}})",
                        defs, SchemaErrorCode::BadReference, 0, {1, 0}));
}

// §10: every text of a node of any kind passes the text rules, wherever the node is.
void TestValueSchema::texts()
{
    using enum SchemaErrorCode;
    QVERIFY(isError(R"({"type": "string", "title": "<b>"})", BadText, 1));
    QVERIFY(isError(R"({"type": "string", "description": "www.x"})", BadText, 1));
    QVERIFY(isError(R"({"type": "string", "$comment": "www.x"})", BadText, 1));
    QVERIFY(
        isError(R"({"type": "string", "enum": ["a"], "x-enumLabels": ["<b>"]})", BadText, 0, {2}));
    QVERIFY(isError(R"({"type": "string", "enum": ["a", "b"], "x-enumLabels": ["A", "B"],
                        "x-enumDescriptions": ["", "a\tb"]})",
                    BadText, 1, {3}));
    QVERIFY(isError(R"({"type": "array", "items": {"type": "integer", "title": "a\nb"},
                        "maxItems": 3})",
                    BadText, 1, {1}));
    QVERIFY(isError(R"({"type": "array", "items": {"type": "integer"}, "maxItems": 3,
                        "$comment": "</i>"})",
                    BadText, 3));
    QVERIFY(isError(R"({"type": "object", "properties": {"a": {"type": "integer",
                        "description": "\u202e"}}})",
                    BadText, 1, {1, 0}));
    QVERIFY(isError(R"({"type": "object", "additionalProperties": {"type": "integer"},
                        "maxProperties": 3, "title": "<!"})",
                    BadText, 3));
    const Definitions defs = definitionsOf(R"({"n": {"type": "integer"}})");
    QVERIFY(isErrorWith(R"({"$ref": "#/$defs/n", "title": "www.x"})", defs, BadText, 1));
    QVERIFY(isDefinitionsError(R"({"n": {"type": "integer", "title": "www.x"}})", BadText, 1, {0}));

    // Labels are as short as titles; their descriptions may be long and hold newlines.
    const std::string longText(81, 'x');
    const std::string longLabel =
        R"({"type": "string", "enum": ["a"], "x-enumLabels": [")" + longText + R"("]})";
    QVERIFY(isError(longLabel, BadText, 0, {2}));
    const std::string longDescription =
        R"({"type": "string", "enum": ["a"], "x-enumLabels": ["A"], "x-enumDescriptions": ["a\n)" +
        longText + R"("]})";
    QCOMPARE(errorOf(longDescription), std::nullopt);

    // Values are not texts (§13, rule 2). (moc takes a // inside a macro's raw string for a
    // comment.)
    const std::string_view values =
        R"({"type": "string", "enum": ["<b>https://x"], "x-enumLabels": ["A"],
            "default": "<b>https://x"})";
    QCOMPARE(errorOf(values), std::nullopt);
}

QTEST_GUILESS_MAIN(TestValueSchema)
#include "tst_valueschema.moc"
