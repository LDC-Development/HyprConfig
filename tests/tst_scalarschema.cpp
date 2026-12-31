// Tests for reading scalar schema nodes (core/scalarschema.h).
//
// The parser must accept every scalar node of the example schema (tests/data/schemas), at an
// option's root and nested inside lists, groups, maps and $defs, and reject each way a node can
// break the closed format, with the right error code and the index of the member at fault.

#include "core/json.h"
#include "core/scalarschema.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <QByteArray>
#include <QTest>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

using namespace hyprconfig::core;
using namespace hyprconfig::core::schema;
using namespace std::string_view_literals;

namespace {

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

// Parses `text` as a node and returns the error, or nothing when the node is valid.
std::optional<SchemaError> errorOf(std::string_view text, NodeContext context = kNested)
{
    const json::Value node = parsed(text);
    auto result = parseScalarSchema(node, context);
    if (const auto *failure = std::get_if<SchemaError>(&result)) {
        return *failure;
    }
    return std::nullopt;
}

std::optional<SchemaErrorCode> codeOf(std::string_view text, NodeContext context = kNested)
{
    const std::optional<SchemaError> failure = errorOf(text, context);
    return failure ? std::optional<SchemaErrorCode>(failure->code) : std::nullopt;
}

// Parses a node that the test knows is valid.
ScalarSchema schemaOf(std::string_view text, NodeContext context = kNested)
{
    const json::Value node = parsed(text);
    auto result = parseScalarSchema(node, context);
    if (auto *schema = std::get_if<ScalarSchema>(&result)) {
        return std::move(*schema);
    }
    qFatal("node rejected in test: %s", show(text).constData());
}

bool isScalarNode(const json::Value &node)
{
    if (node.find("x-anyType") != nullptr) {
        return true;
    }
    const json::Value *type = node.find("type");
    return (type != nullptr) && (type->string() == "boolean" || type->string() == "integer" ||
                                 type->string() == "number" || type->string() == "string");
}

// Collects the scalar nodes nested in a composite node, through the keywords that hold schemas.
// The recursion is bounded by the nesting limit of the JSON reader.
// NOLINTNEXTLINE(misc-no-recursion)
void collectNested(const json::Value &node, std::vector<const json::Value *> &out)
{
    if (node.kind() != json::Kind::Object) {
        return;
    }
    if (isScalarNode(node)) {
        out.push_back(&node);
        return;
    }
    for (const std::string_view keyword :
         {"items"sv, "additionalProperties"sv, "propertyNames"sv}) {
        if (const json::Value *child = node.find(keyword)) {
            collectNested(*child, out);
        }
    }
    if (const json::Value *properties = node.find("properties")) {
        for (const json::Member &member : properties->members()) {
            collectNested(member.value, out);
        }
    }
}

class TestScalarSchema : public QObject
{
    Q_OBJECT

  private slots:
    void exampleSchema();
    void minimalNodes();
    void unknownKeywords();
    void rootOnlyKeywords();
    void keywordOnWrongType();
    void keywordValueTypes();
    void keywordValues();
    void anyTypeNames();
    void conflictsAndComposites();
    void numberBounds();
    void boundsEdges();
    void anyTypeKeywords();
    void lengthsAndItems();
    void enums();
    void defaults();
    void anyTypeValues();
    void startingValues();
    void memberIndex();
};

void TestScalarSchema::exampleSchema()
{
    const std::filesystem::path path =
        std::filesystem::path(HYPRCONFIG_TEST_DATA_DIR) / "schemas/example_shell/1.0.json";
    auto bytes = json::readFile(path, json::schemaFileLimits.maxBytes);
    const auto *text = std::get_if<std::string>(&bytes);
    QVERIFY2(text, path.string().c_str());
    const json::Value file = parsed(*text);

    std::size_t roots = 0;
    std::vector<const json::Value *> nested;
    for (const json::Member &option : file.find("options")->members()) {
        if (isScalarNode(option.value)) {
            ++roots;
            auto result = parseScalarSchema(option.value, kRoot);
            const auto *failure = std::get_if<SchemaError>(&result);
            QVERIFY2(!failure, option.key.c_str());
        } else {
            collectNested(option.value, nested);
        }
    }
    if (const json::Value *defs = file.find("$defs")) {
        for (const json::Member &def : defs->members()) {
            collectNested(def.value, nested);
        }
    }
    QVERIFY2(roots >= 30, QByteArray::number(static_cast<qulonglong>(roots)).constData());
    QVERIFY2(nested.size() >= 10, QByteArray::number(static_cast<qulonglong>(nested.size())));
    for (const json::Value *node : nested) {
        auto result = parseScalarSchema(*node, kNested);
        const auto *failure = std::get_if<SchemaError>(&result);
        QVERIFY2(!failure, node->find("title") != nullptr
                               ? show(node->find("title")->string()).constData()
                               : "a nested node without a title");
    }

    // A few readings, checked field by field.
    const json::Value &options = *file.find("options");
    auto height = parseScalarSchema(*options.find("panel.height"), kRoot);
    const auto &h = std::get<ScalarSchema>(height);
    QCOMPARE(h.type, std::optional<ScalarType>(ScalarType::Integer));
    QCOMPARE(h.number.minimum, std::optional<double>(16));
    QCOMPARE(h.number.maximum, std::optional<double>(96));
    QCOMPARE(h.unit, std::optional<Unit>(Unit::Px));
    QVERIFY(h.defaultValue.has_value());

    auto position = parseScalarSchema(*options.find("panel.position"), kRoot);
    const auto &p = std::get<ScalarSchema>(position);
    QCOMPARE(p.enumValues.size(), std::size_t{4});
    QCOMPARE(p.enumLabels.size(), std::size_t{4});
    QVERIFY(!p.title.empty());

    auto fill = parseScalarSchema(*options.find("wallpaper.fill_mode"), kRoot);
    QVERIFY(std::get<ScalarSchema>(fill).enumCaseInsensitive);
    auto command = parseScalarSchema(*options.find("idle.before_sleep_command"), kRoot);
    QVERIFY(std::get<ScalarSchema>(command).executes);
    auto accent = parseScalarSchema(*options.find("panel.accent"), kRoot);
    QCOMPARE(std::get<ScalarSchema>(accent).string.format, std::optional<Format>(Format::Color));
}

void TestScalarSchema::minimalNodes()
{
    for (const std::string_view type : {"boolean"sv, "integer"sv, "number"sv, "string"sv}) {
        const std::string node = R"({"type": ")" + std::string(type) + R"("})";
        QCOMPARE(codeOf(node), std::nullopt);
        // At an option's root, title and default are required (§4).
        QCOMPARE(codeOf(node, kRoot), SchemaErrorCode::MissingKeyword);
    }
    QCOMPARE(codeOf(R"({"type": "boolean", "title": "T", "default": true})", kRoot), std::nullopt);
    QCOMPARE(codeOf(R"({"type": "boolean", "title": "T"})", kRoot),
             SchemaErrorCode::MissingKeyword);
    QCOMPARE(codeOf(R"({"type": "boolean", "default": true})", kRoot),
             SchemaErrorCode::MissingKeyword);
    QCOMPARE(codeOf("{}"), SchemaErrorCode::MissingKeyword);
    QCOMPARE(codeOf(R"({"title": "T"})"), SchemaErrorCode::MissingKeyword);
    for (const std::string_view text : {"[]"sv, "1"sv, "\"string\""sv, "null"sv, "true"sv}) {
        QCOMPARE(codeOf(text), SchemaErrorCode::NotAnObject);
    }
}

void TestScalarSchema::unknownKeywords()
{
    // §5.1 lists what is not allowed; anything unlisted is unknown too (§13, rule 1).
    for (const std::string_view keyword : {
             "pattern"sv, "oneOf"sv, "anyOf"sv,      "allOf"sv,           "not"sv,
             "if"sv,      "const"sv, "multipleOf"sv, "examples"sv,        "$id"sv,
             "$schema"sv, "$defs"sv, "writeOnly"sv,  "contentEncoding"sv, "x-foo"sv,
             "Type"sv,    "TITLE"sv, ""sv,           "type "sv,           "x-enumlabels"sv,
         }) {
        const std::string node = R"({"type": "string", ")" + std::string(keyword) + R"(": 1})";
        QVERIFY2(codeOf(node) == SchemaErrorCode::UnknownKeyword, show(keyword).constData());
    }
}

void TestScalarSchema::rootOnlyKeywords()
{
    for (const std::string_view keyword : {
             "x-scopes"sv,
             "x-apply"sv,
             "x-when"sv,
             "x-whenHint"sv,
             "x-keywords"sv,
             "x-advanced"sv,
             "x-sensitive"sv,
             "x-defaultFromTarget"sv,
             "x-since"sv,
             "x-until"sv,
             "x-deprecation"sv,
         }) {
        const std::string node = R"({"type": "string", "title": "T", "default": "", ")" +
                                 std::string(keyword) + R"(": null})";
        // Left for the catalog at an option's root, unknown anywhere else.
        QVERIFY2(codeOf(node, kRoot) == std::nullopt, show(keyword).constData());
        QVERIFY2(codeOf(node) == SchemaErrorCode::UnknownKeyword, show(keyword).constData());
    }
}

void TestScalarSchema::keywordOnWrongType()
{
    struct Case
    {
        std::string_view type;
        std::string_view keyword;
    };
    for (const Case &c : {
             Case{.type = "integer", .keyword = R"("minLength": 1)"},
             Case{.type = "integer", .keyword = R"("format": "color")"},
             Case{.type = "integer", .keyword = R"("x-executes": false)"},
             Case{.type = "integer", .keyword = R"("x-enumCaseInsensitive": true)"},
             Case{.type = "number", .keyword = R"("enum": [1])"},
             Case{.type = "number", .keyword = R"("x-enumLabels": ["a"])"},
             Case{.type = "string", .keyword = R"("minimum": 1)"},
             Case{.type = "string", .keyword = R"("x-unit": "px")"},
             Case{.type = "string", .keyword = R"("x-step": 1)"},
             Case{.type = "string", .keyword = R"("minItems": 1)"},
             Case{.type = "string", .keyword = R"("x-ordered": true)"},
             Case{.type = "string", .keyword = R"("items": {"type": "string"})"},
             Case{.type = "string", .keyword = R"("properties": {})"},
             Case{.type = "string", .keyword = R"("uniqueItems": true)"},
             Case{.type = "string", .keyword = R"("x-itemKey": "id")"},
             Case{.type = "string", .keyword = R"("x-order": [])"},
             Case{.type = "string", .keyword = R"("additionalProperties": {"type": "string"})"},
             Case{.type = "boolean", .keyword = R"("enum": [true])"},
             Case{.type = "boolean", .keyword = R"("maximum": 1)"},
             Case{.type = "boolean", .keyword = R"("maxLength": 1)"},
         }) {
        const std::string node =
            R"({"type": ")" + std::string(c.type) + R"(", )" + std::string(c.keyword) + "}";
        QVERIFY2(codeOf(node) == SchemaErrorCode::NotForThisType, node.c_str());
    }
    // x-alpha only next to format color.
    QCOMPARE(codeOf(R"({"type": "string", "x-alpha": false})"), SchemaErrorCode::NotForThisType);
    QCOMPARE(codeOf(R"({"type": "string", "format": "path", "x-alpha": false})"),
             SchemaErrorCode::NotForThisType);
    QCOMPARE(codeOf(R"({"type": "string", "format": "color", "x-alpha": false})"), std::nullopt);
}

void TestScalarSchema::keywordValueTypes()
{
    for (
        const std::string_view node : {
            R"({"type": 1})"sv,
            R"({"type": ["string"]})"sv,
            R"({"x-anyType": "string"})"sv,
            R"({"x-anyType": ["string", 1]})"sv,
            R"({"type": "integer", "minimum": "5"})"sv,
            R"({"type": "integer", "maximum": null})"sv,
            R"({"type": "integer", "x-unit": 1})"sv,
            R"({"type": "integer", "x-step": "1"})"sv,
            R"({"type": "string", "minLength": "3"})"sv,
            R"({"type": "string", "maxLength": true})"sv,
            R"({"type": "string", "format": 1})"sv,
            R"({"type": "string", "format": "color", "x-alpha": 1})"sv,
            R"({"type": "string", "title": 5})"sv,
            R"({"type": "string", "description": []})"sv,
            R"({"type": "string", "$comment": {}})"sv,
            R"({"type": "string", "deprecated": "yes"})"sv,
            R"({"type": "string", "readOnly": 0})"sv,
            R"({"type": "string", "x-executes": "true"})"sv,
            R"({"type": "string", "enum": "a", "x-enumLabels": ["A"]})"sv,
            R"({"type": "string", "enum": ["a"], "x-enumLabels": "A"})"sv,
            R"({"type": "string", "enum": ["a"], "x-enumLabels": [1]})"sv,
            R"({"type": "string", "enum": ["a"], "x-enumLabels": ["A"], "x-enumDescriptions": [null]})"sv,
            R"({"type": "string", "enum": ["a"], "x-enumLabels": ["A"], "x-enumCaseInsensitive": "no"})"sv,
        }) {
        QVERIFY2(codeOf(node) == SchemaErrorCode::WrongKeywordType, show(node).constData());
    }
}

void TestScalarSchema::keywordValues()
{
    for (const std::string_view node : {
             R"({"type": "null"})"sv,
             R"({"type": "Integer"})"sv,
             R"({"type": "float"})"sv,
             R"({"type": ""})"sv,
             R"({"type": "string", "format": "uri"})"sv,
             R"({"type": "string", "format": "Color"})"sv,
             R"({"type": "integer", "x-unit": "furlong"})"sv,
             R"({"type": "integer", "x-unit": "PX"})"sv,
             R"({"type": "number", "x-step": 0})"sv,
             R"({"type": "number", "x-step": -1})"sv,
             R"({"type": "string", "minLength": -1})"sv,
             R"({"type": "string", "minLength": 1.5})"sv,
             R"({"type": "string", "maxLength": 4097})"sv,
             R"({"type": "string", "maxLength": 1e300})"sv,
         }) {
        QVERIFY2(codeOf(node) == SchemaErrorCode::BadKeywordValue, show(node).constData());
    }
    // Whole numbers count, however they are written.
    QCOMPARE(codeOf(R"({"type": "string", "maxLength": 4096.0})"), std::nullopt);
    QCOMPARE(codeOf(R"({"type": "string", "maxLength": 4e3})"), std::nullopt);
    for (const std::string_view unit :
         {"px"sv, "pt"sv, "ms"sv, "s"sv, "min"sv, "percent"sv, "degrees"sv, "hz"sv}) {
        const std::string node = R"({"type": "number", "x-unit": ")" + std::string(unit) + R"("})";
        QVERIFY2(codeOf(node) == std::nullopt, node.c_str());
    }
    QCOMPARE(codeOf(R"({"type": "number", "x-step": 0.01})"), std::nullopt);
}

void TestScalarSchema::anyTypeNames()
{
    for (
        const std::string_view node : {
            R"({"x-anyType": []})"sv,
            R"({"x-anyType": ["string"]})"sv,
            R"({"x-anyType": ["string", "string"]})"sv,
            R"({"x-anyType": ["string", "object"]})"sv,
            R"({"x-anyType": ["string", "array"]})"sv,
            R"({"x-anyType": ["string", "null"]})"sv,
            R"({"x-anyType": ["boolean", "integer", "number", "string", "array-of-string", "boolean"]})"sv,
        }) {
        QVERIFY2(codeOf(node) == SchemaErrorCode::BadKeywordValue, show(node).constData());
    }
    const ScalarSchema all = schemaOf(
        R"({"x-anyType": ["array-of-string", "boolean", "integer", "number", "string"], "maxItems": 3})");
    QCOMPARE(all.anyTypes.size(), std::size_t{5});
    QCOMPARE(all.anyTypes.front(), AnyTypeName::ArrayOfString); // order kept (§5.8)
    QVERIFY(!all.type.has_value());

    // Keywords next to x-anyType apply only to the types they fit (§5.8).
    QCOMPARE(codeOf(R"({"x-anyType": ["string", "boolean"], "minimum": 0})"),
             SchemaErrorCode::NotForThisType);
    QCOMPARE(codeOf(R"({"x-anyType": ["integer", "boolean"], "maxLength": 3})"),
             SchemaErrorCode::NotForThisType);
    QCOMPARE(codeOf(R"({"x-anyType": ["string", "boolean"], "maxItems": 3})"),
             SchemaErrorCode::NotForThisType);
    QCOMPARE(codeOf(R"({"x-anyType": ["string", "integer"], "enum": ["a"]})"),
             SchemaErrorCode::NotForThisType);
    QCOMPARE(codeOf(R"({"x-anyType": ["string", "integer"], "format": "color"})"),
             SchemaErrorCode::NotForThisType);
    QCOMPARE(codeOf(R"({"x-anyType": ["string", "integer"], "x-executes": true})"),
             SchemaErrorCode::NotForThisType);
    QCOMPARE(
        codeOf(
            R"({"x-anyType": ["string", "array-of-string"], "maxItems": 3, "x-executes": true})"),
        std::nullopt);
    QCOMPARE(codeOf(R"({"x-anyType": ["integer", "number"], "minimum": 0, "x-unit": "px"})"),
             std::nullopt);
    // maxItems is required with array-of-string.
    QCOMPARE(codeOf(R"({"x-anyType": ["string", "array-of-string"]})"),
             SchemaErrorCode::MissingKeyword);
}

void TestScalarSchema::conflictsAndComposites()
{
    QCOMPARE(codeOf(R"({"type": "string", "x-anyType": ["string", "integer"]})"),
             SchemaErrorCode::ConflictingKeywords);
    QCOMPARE(codeOf(R"({"type": "integer", "minimum": 0, "exclusiveMinimum": 0})"),
             SchemaErrorCode::ConflictingKeywords);
    QCOMPARE(codeOf(R"({"type": "integer", "maximum": 0, "exclusiveMaximum": 0})"),
             SchemaErrorCode::ConflictingKeywords);
    // The composite types come with the next PR.
    QCOMPARE(codeOf(R"({"type": "array", "items": {"type": "string"}, "maxItems": 3})"),
             SchemaErrorCode::NotSupportedYet);
    QCOMPARE(codeOf(R"({"type": "object", "properties": {}})"), SchemaErrorCode::NotSupportedYet);
    QCOMPARE(codeOf(R"({"$ref": "#/$defs/color"})"), SchemaErrorCode::NotSupportedYet);
    QCOMPARE(codeOf(R"({"$ref": "#/$defs/color", "type": "string"})"),
             SchemaErrorCode::NotSupportedYet);
}

void TestScalarSchema::numberBounds()
{
    struct Case
    {
        std::string_view node;
        bool valid;
    };
    for (const Case &c : {
             // integer: only whole values within ±(2^53 - 1) count.
             Case{
                 .node = R"({"type": "integer", "exclusiveMinimum": 0, "exclusiveMaximum": 1})",
                 .valid = false,
             },
             Case{
                 .node = R"({"type": "integer", "exclusiveMinimum": 0, "exclusiveMaximum": 2})",
                 .valid = true,
             },
             Case{.node = R"({"type": "integer", "minimum": 1.5, "maximum": 1.9})", .valid = false},
             Case{.node = R"({"type": "integer", "minimum": 1.5, "maximum": 2})", .valid = true},
             Case{
                 .node = R"({"type": "integer", "exclusiveMinimum": 1.5, "maximum": 2})",
                 .valid = true,
             },
             Case{
                 .node = R"({"type": "integer", "exclusiveMinimum": 1.5, "exclusiveMaximum": 2})",
                 .valid = false,
             },
             Case{.node = R"({"type": "integer", "minimum": 3, "maximum": 3})", .valid = true},
             Case{.node = R"({"type": "integer", "minimum": 5, "maximum": 3})", .valid = false},
             Case{.node = R"({"type": "integer", "minimum": 9007199254740991})", .valid = true},
             Case{.node = R"({"type": "integer", "minimum": 9007199254740992})", .valid = false},
             Case{.node = R"({"type": "integer", "maximum": -9007199254740992})", .valid = false},
             Case{.node = R"({"type": "integer", "exclusiveMinimum": 1e300})", .valid = false},
             Case{
                 .node = R"({"type": "integer", "minimum": -1e300, "maximum": 1e300})",
                 .valid = true,
             },
             // number: any real value counts.
             Case{
                 .node = R"({"type": "number", "exclusiveMinimum": 0, "exclusiveMaximum": 1})",
                 .valid = true,
             },
             Case{.node = R"({"type": "number", "minimum": 3, "maximum": 3})", .valid = true},
             Case{
                 .node = R"({"type": "number", "minimum": 3, "exclusiveMaximum": 3})",
                 .valid = false,
             },
             Case{
                 .node = R"({"type": "number", "exclusiveMinimum": 3, "maximum": 3})",
                 .valid = false,
             },
             Case{.node = R"({"type": "number", "minimum": 5, "maximum": 3})", .valid = false},
             Case{.node = R"({"type": "number", "minimum": 1e300})", .valid = true},
             // x-anyType: the widest listed numeric type decides.
             Case{
                 .node = R"({"x-anyType": ["integer", "string"], "minimum": 1.2, "maximum": 1.8})",
                 .valid = false,
             },
             Case{
                 .node = R"({"x-anyType": ["integer", "number"], "minimum": 1.2, "maximum": 1.8})",
                 .valid = true,
             },
         }) {
        const std::optional<SchemaErrorCode> code = codeOf(c.node);
        const std::optional<SchemaErrorCode> expected =
            c.valid ? std::nullopt : std::optional<SchemaErrorCode>(SchemaErrorCode::NoValidValue);
        QVERIFY2(code == expected, show(c.node).constData());
    }
}

void TestScalarSchema::boundsEdges()
{
    struct Case
    {
        std::string_view node;
        bool valid;
    };
    for (const Case &c : {
             // Two adjacent doubles as exclusive bounds leave nothing between them.
             Case{
                 .node = R"({"type": "number", "exclusiveMinimum": 1,
                             "exclusiveMaximum": 1.0000000000000002})",
                 .valid = false,
             },
             Case{
                 .node =
                     R"({"type": "number", "minimum": 1, "exclusiveMaximum": 1.0000000000000002})",
                 .valid = true,
             },
             // With integer and number listed, a whole value is an integer (§5.8): it must be
             // within ±(2^53 - 1), and only a value with a fractional part is a number.
             Case{
                 .node = R"({"x-anyType": ["integer", "number"], "minimum": 9007199254740992})",
                 .valid = false,
             },
             Case{
                 .node = R"({"x-anyType": ["integer", "number"], "maximum": -9007199254740992})",
                 .valid = false,
             },
             Case{
                 .node = R"({"x-anyType": ["integer", "number"], "minimum": 9007199254740991})",
                 .valid = true,
             },
             Case{
                 .node =
                     R"({"x-anyType": ["integer", "number"], "exclusiveMinimum": 4503599627370496,
                             "exclusiveMaximum": 4503599627370497})",
                 .valid = false,
             },
             Case{
                 .node =
                     R"({"x-anyType": ["integer", "number"], "exclusiveMinimum": 4503599627370495,
                             "exclusiveMaximum": 4503599627370496})",
                 .valid = true,
             },
             Case{
                 .node = R"({"x-anyType": ["integer", "number"], "minimum": 2, "maximum": 2})",
                 .valid = true,
             },
             Case{
                 .node = R"({"x-anyType": ["integer", "number"], "exclusiveMinimum": 2,
                             "exclusiveMaximum": 3})",
                 .valid = true,
             },
             // A `number` alone has no such limit.
             Case{.node = R"({"type": "number", "minimum": 9007199254740992})", .valid = true},
         }) {
        const std::optional<SchemaErrorCode> code = codeOf(c.node);
        const std::optional<SchemaErrorCode> expected =
            c.valid ? std::nullopt : std::optional<SchemaErrorCode>(SchemaErrorCode::NoValidValue);
        QVERIFY2(code == expected, show(c.node).constData());
    }
    // Such a value is checked as an integer, so it is above the maximum (§5.8).
    const ScalarSchema numbers = schemaOf(R"({"x-anyType": ["integer", "number"]})");
    QCOMPARE(checkValue(numbers, parsed("1e300")), IssueCode::AboveMaximum);
    QCOMPARE(checkValue(numbers, parsed("0.5")), std::nullopt);
    // The integer flag of the bounds follows `type`.
    QVERIFY(schemaOf(R"({"type": "integer"})").number.integer);
    QVERIFY(!schemaOf(R"({"type": "number"})").number.integer);
}

void TestScalarSchema::anyTypeKeywords()
{
    const ScalarSchema s = schemaOf(
        R"({"x-anyType": ["integer", "array-of-string"], "minimum": 0, "x-step": 2,
            "x-unit": "ms", "minLength": 1, "maxLength": 9, "minItems": 1, "maxItems": 4,
            "x-ordered": true, "$comment": "kept for the text checks", "readOnly": true,
            "deprecated": true, "title": "T", "description": "D"})");
    QCOMPARE(s.number.minimum, std::optional<double>(0));
    QCOMPARE(s.step, std::optional<double>(2));
    QCOMPARE(s.unit, std::optional<Unit>(Unit::Ms));
    QCOMPARE(s.string.minLength, std::size_t{1});
    QCOMPARE(s.string.maxLength, std::size_t{9});
    QCOMPARE(s.minItems, std::size_t{1});
    QCOMPARE(s.maxItems, std::size_t{4});
    QVERIFY(s.ordered);
    QVERIFY(s.readOnly);
    QVERIFY(s.deprecated);
    QCOMPARE(s.comment, std::string("kept for the text checks"));
    QCOMPARE(s.title, std::string("T"));
    QCOMPARE(s.description, std::string("D"));
    // An item that is not a string is reported before the item count.
    QCOMPARE(checkValue(s, parsed(R"(["a", 1, "c", "d", "e"])")), IssueCode::WrongType);
    QCOMPARE(checkValue(s, parsed(R"(["a", "b", "c", "d", "e"])")), IssueCode::TooManyItems);
    // A NotForThisType error points at the first such keyword in file order.
    const std::optional<SchemaError> misplaced =
        errorOf(R"({"type": "string", "x-step": 1, "minimum": 0})");
    QVERIFY(misplaced.has_value() && misplaced->member == 1);
}

void TestScalarSchema::lengthsAndItems()
{
    QCOMPARE(codeOf(R"({"type": "string", "minLength": 5, "maxLength": 3})"),
             SchemaErrorCode::NoValidValue);
    QCOMPARE(codeOf(R"({"type": "string", "minLength": 3, "maxLength": 3})"), std::nullopt);
    // Without maxLength, the string limit is the maximum.
    QCOMPARE(codeOf(R"({"type": "string", "minLength": 4096})"), std::nullopt);
    QCOMPARE(codeOf(R"({"type": "string", "minLength": 4097})"), SchemaErrorCode::NoValidValue);

    QCOMPARE(codeOf(R"({"x-anyType": ["string", "array-of-string"], "maxItems": 1000})"),
             std::nullopt);
    QCOMPARE(codeOf(R"({"x-anyType": ["string", "array-of-string"], "maxItems": 1001})"),
             SchemaErrorCode::BadKeywordValue);
    QCOMPARE(
        codeOf(R"({"x-anyType": ["string", "array-of-string"], "minItems": 4, "maxItems": 3})"),
        SchemaErrorCode::NoValidValue);
    QCOMPARE(codeOf(R"({"x-anyType": ["string", "array-of-string"], "maxItems": -1})"),
             SchemaErrorCode::BadKeywordValue);

    const ScalarSchema s =
        schemaOf(R"({"type": "string", "minLength": 1, "maxLength": 8, "format": "monitor"})");
    QCOMPARE(s.string.minLength, std::size_t{1});
    QCOMPARE(s.string.maxLength, std::size_t{8});
    QCOMPARE(s.string.format, std::optional<Format>(Format::Monitor));
}

void TestScalarSchema::enums()
{
    const ScalarSchema s = schemaOf(
        R"({"type": "string", "enum": ["top", "bottom"], "x-enumLabels": ["Top", "Bottom"],
            "x-enumDescriptions": ["At the top", "At the bottom"]})");
    QCOMPARE(s.enumValues.size(), std::size_t{2});
    QCOMPARE(s.enumLabels.at(1), std::string("Bottom"));
    QCOMPARE(s.enumDescriptions.at(0), std::string("At the top"));
    QCOMPARE(checkValue(s, parsed(R"("top")")), std::nullopt);
    QCOMPARE(checkValue(s, parsed(R"("left")")), IssueCode::NotAllowed);
    QCOMPARE(checkValue(s, parsed(R"("Top")")), IssueCode::NotAllowed);

    struct Case
    {
        std::string_view node;
        SchemaErrorCode code;
        std::optional<IssueCode> issue;
    };
    for (
        const Case &c : {
            Case{
                .node = R"({"type": "string", "enum": ["a"]})",
                .code = SchemaErrorCode::MissingKeyword,
                .issue = {},
            },
            Case{
                .node = R"({"type": "string", "enum": ["a", "b"], "x-enumLabels": ["A"]})",
                .code = SchemaErrorCode::LengthMismatch,
                .issue = {},
            },
            Case{
                .node =
                    R"({"type": "string", "enum": ["a"], "x-enumLabels": ["A"], "x-enumDescriptions": []})",
                .code = SchemaErrorCode::LengthMismatch,
                .issue = {},
            },
            Case{
                .node = R"({"type": "string", "enum": [], "x-enumLabels": []})",
                .code = SchemaErrorCode::NoValidValue,
                .issue = {},
            },
            Case{
                .node = R"({"type": "string", "enum": ["a", "a"], "x-enumLabels": ["A", "B"]})",
                .code = SchemaErrorCode::BadEnumValue,
                .issue = {},
            },
            Case{
                .node = R"({"type": "integer", "enum": [1, 1.0], "x-enumLabels": ["A", "B"]})",
                .code = SchemaErrorCode::BadEnumValue,
                .issue = {},
            },
            Case{
                .node =
                    R"({"type": "string", "enum": ["a", "A"], "x-enumLabels": ["A", "B"], "x-enumCaseInsensitive": true})",
                .code = SchemaErrorCode::BadEnumValue,
                .issue = {},
            },
            Case{
                .node =
                    R"({"type": "string", "enum": ["abcd"], "x-enumLabels": ["A"], "maxLength": 3})",
                .code = SchemaErrorCode::BadEnumValue,
                .issue = IssueCode::TooLong,
            },
            Case{
                .node =
                    R"({"type": "string", "enum": ["DP 1"], "x-enumLabels": ["A"], "format": "monitor"})",
                .code = SchemaErrorCode::BadEnumValue,
                .issue = IssueCode::BadFormat,
            },
            Case{
                .node = R"({"type": "integer", "enum": [1.5], "x-enumLabels": ["A"]})",
                .code = SchemaErrorCode::BadEnumValue,
                .issue = IssueCode::WrongType,
            },
            Case{
                .node = R"({"type": "integer", "enum": [5], "x-enumLabels": ["A"], "maximum": 4})",
                .code = SchemaErrorCode::BadEnumValue,
                .issue = IssueCode::AboveMaximum,
            },
            Case{
                .node = R"({"type": "integer", "enum": [9007199254740992], "x-enumLabels": ["A"]})",
                .code = SchemaErrorCode::BadEnumValue,
                .issue = IssueCode::AboveMaximum,
            },
            Case{
                .node = R"({"type": "string", "enum": [1], "x-enumLabels": ["A"]})",
                .code = SchemaErrorCode::BadEnumValue,
                .issue = IssueCode::WrongType,
            },
            Case{
                .node = R"({"type": "string", "enum": ["a\u0001"], "x-enumLabels": ["A"]})",
                .code = SchemaErrorCode::BadEnumValue,
                .issue = IssueCode::BadCharacter,
            },
            Case{
                .node = R"({"type": "string", "x-enumLabels": ["A"]})",
                .code = SchemaErrorCode::MissingKeyword,
                .issue = {},
            },
            Case{
                .node = R"({"type": "string", "x-enumDescriptions": ["A"]})",
                .code = SchemaErrorCode::MissingKeyword,
                .issue = {},
            },
            Case{
                .node = R"({"type": "string", "x-enumCaseInsensitive": true})",
                .code = SchemaErrorCode::MissingKeyword,
                .issue = {},
            },
        }) {
        const std::optional<SchemaError> failure = errorOf(c.node);
        if (!failure) {
            QFAIL(show(c.node).constData());
        }
        QVERIFY2(failure->code == c.code, show(c.node).constData());
        QVERIFY2(failure->valueIssue == c.issue, show(c.node).constData());
    }

    // Without the flag, values that differ only by case are distinct.
    QCOMPARE(codeOf(R"({"type": "string", "enum": ["a", "A"], "x-enumLabels": ["A", "B"]})"),
             std::nullopt);
    const ScalarSchema folded =
        schemaOf(R"({"type": "string", "enum": ["Shapes"], "x-enumLabels": ["S"],
                     "x-enumCaseInsensitive": true})");
    QCOMPARE(checkValue(folded, parsed(R"("shapes")")), std::nullopt);

    // At most 256 values.
    std::string values;
    std::string labels;
    for (int i = 0; i < 257; ++i) {
        values += ((i != 0) ? "," : "") + std::to_string(i);
        labels += std::string((i != 0) ? "," : "") + "\"L\"";
    }
    const std::string tooMany =
        R"({"type": "integer", "enum": [)" + values + R"(], "x-enumLabels": [)" + labels + "]}";
    QCOMPARE(codeOf(tooMany), SchemaErrorCode::BadKeywordValue);
    const std::string atLimit = R"({"type": "integer", "enum": [)" +
                                values.substr(0, values.rfind(',')) + R"(], "x-enumLabels": [)" +
                                labels.substr(0, labels.rfind(',')) + "]}";
    QCOMPARE(codeOf(atLimit), std::nullopt);
}

void TestScalarSchema::defaults()
{
    struct Case
    {
        std::string_view node;
        IssueCode issue;
    };
    for (
        const Case &c : {
            Case{
                .node = R"({"type": "integer", "maximum": 96, "default": 97})",
                .issue = IssueCode::AboveMaximum,
            },
            Case{.node = R"({"type": "integer", "default": 1.5})", .issue = IssueCode::WrongType},
            Case{.node = R"({"type": "integer", "default": "1"})", .issue = IssueCode::WrongType},
            Case{.node = R"({"type": "boolean", "default": 0})", .issue = IssueCode::WrongType},
            Case{.node = R"({"type": "string", "default": null})", .issue = IssueCode::WrongType},
            Case{
                .node = R"({"type": "string", "format": "color", "default": "red"})",
                .issue = IssueCode::BadFormat,
            },
            Case{
                .node =
                    R"({"type": "string", "format": "color", "x-alpha": false, "default": "#00000000"})",
                .issue = IssueCode::BadFormat,
            },
            Case{
                .node = R"({"type": "string", "minLength": 1, "default": ""})",
                .issue = IssueCode::TooShort,
            },
            Case{
                .node =
                    R"({"type": "string", "enum": ["a"], "x-enumLabels": ["A"], "default": "b"})",
                .issue = IssueCode::NotAllowed,
            },
            Case{
                .node = R"({"x-anyType": ["integer", "boolean"], "default": "x"})",
                .issue = IssueCode::WrongType,
            },
        }) {
        const std::optional<SchemaError> failure = errorOf(c.node);
        if (!failure) {
            QFAIL(show(c.node).constData());
        }
        QVERIFY2(failure->code == SchemaErrorCode::BadDefault, show(c.node).constData());
        QVERIFY2(failure->valueIssue == c.issue, show(c.node).constData());
    }
    const ScalarSchema s = schemaOf(R"({"type": "integer", "title": "T", "default": 32.0})", kRoot);
    if (!s.defaultValue) {
        QFAIL("the default was not kept");
    }
    QCOMPARE(s.defaultValue->integer(), std::optional<std::int64_t>(32));
}

void TestScalarSchema::anyTypeValues()
{
    const ScalarSchema action = schemaOf(
        R"({"x-anyType": ["string", "array-of-string"], "maxLength": 4, "minItems": 1,
            "maxItems": 2})");
    QCOMPARE(checkValue(action, parsed(R"("lock")")), std::nullopt);
    QCOMPARE(checkValue(action, parsed(R"("locks")")), IssueCode::TooLong);
    QCOMPARE(checkValue(action, parsed(R"(["a", "b"])")), std::nullopt);
    QCOMPARE(checkValue(action, parsed("[]")), IssueCode::TooFewItems);
    QCOMPARE(checkValue(action, parsed(R"(["a", "b", "c"])")), IssueCode::TooManyItems);
    QCOMPARE(checkValue(action, parsed(R"(["a", 1])")), IssueCode::WrongType);
    QCOMPARE(checkValue(action, parsed(R"(["abcde"])")), IssueCode::TooLong);
    QCOMPARE(checkValue(action, parsed("true")), IssueCode::WrongType);
    QCOMPARE(checkValue(action, parsed("{}")), IssueCode::WrongType);

    // A whole number is an integer when integer is listed, otherwise a number (§5.8).
    const ScalarSchema numbers = schemaOf(R"({"x-anyType": ["integer", "number"], "maximum": 10})");
    QCOMPARE(checkValue(numbers, parsed("1")), std::nullopt);
    QCOMPARE(checkValue(numbers, parsed("1.5")), std::nullopt);
    QCOMPARE(checkValue(numbers, parsed("11")), IssueCode::AboveMaximum);
    const ScalarSchema integerOrString = schemaOf(R"({"x-anyType": ["integer", "string"]})");
    QCOMPARE(checkValue(integerOrString, parsed("1.0")), std::nullopt);
    QCOMPARE(checkValue(integerOrString, parsed("1.5")), IssueCode::WrongType);
    QCOMPARE(checkValue(integerOrString, parsed("9007199254740992")), IssueCode::AboveMaximum);
    const ScalarSchema numberOrBoolean = schemaOf(R"({"x-anyType": ["number", "boolean"]})");
    QCOMPARE(checkValue(numberOrBoolean, parsed("9007199254740993")), std::nullopt);
    QCOMPARE(checkValue(numberOrBoolean, parsed("false")), std::nullopt);
    QCOMPARE(checkValue(numberOrBoolean, parsed("null")), IssueCode::WrongType);
}

void TestScalarSchema::startingValues()
{
    const auto start = [](std::string_view node) {
        return startingValue(schemaOf(node)).value_or(json::Value());
    };
    QVERIFY(start(R"({"x-anyType": ["boolean", "string"]})") == json::Value::fromBoolean(false));
    QVERIFY(start(R"({"x-anyType": ["string", "boolean"]})") == json::Value::fromString(""));
    QVERIFY(start(R"({"x-anyType": ["array-of-string", "string"], "maxItems": 2})") ==
            json::Value::fromItems({}));

    const auto number = [&start](std::string_view node) { return start(node).number(); };
    QCOMPARE(number(R"({"x-anyType": ["integer", "string"], "minimum": -5, "maximum": 5})"), 0.0);
    QCOMPARE(number(R"({"x-anyType": ["integer", "string"], "minimum": 1.5})"), 2.0);
    QCOMPARE(number(R"({"x-anyType": ["integer", "string"], "maximum": -1.5})"), -2.0);
    QCOMPARE(number(R"({"x-anyType": ["number", "string"], "minimum": 1.5})"), 1.5);
    QCOMPARE(number(R"({"x-anyType": ["number", "string"], "maximum": -1.5})"), -1.5);

    QVERIFY(!startingValue(schemaOf(R"({"type": "integer"})")).has_value());
}

void TestScalarSchema::memberIndex()
{
    // The error names the member at fault, never its text.
    const auto memberOf = [](std::string_view text) {
        const std::optional<SchemaError> failure = errorOf(text);
        return failure ? std::optional<std::size_t>(failure->member) : std::nullopt;
    };
    QCOMPARE(memberOf(R"({"type": "integer", "title": "x", "pattern": "a+"})"),
             std::optional<std::size_t>(2));
    QCOMPARE(memberOf(R"({"title": "x", "type": "integer", "minLength": 1})"),
             std::optional<std::size_t>(2));
    QCOMPARE(memberOf(R"({"default": 5, "type": "integer", "maximum": 4})"),
             std::optional<std::size_t>(0));
    QCOMPARE(memberOf(R"({"type": "integer", "minimum": 5, "maximum": 3})"),
             std::optional<std::size_t>(kNoMember));
}

} // namespace

QTEST_GUILESS_MAIN(TestScalarSchema)

#include "tst_scalarschema.moc"
