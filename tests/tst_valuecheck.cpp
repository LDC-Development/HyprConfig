// Tests for checking values and finding schema nodes by path (core/valuecheck.h), and for finding
// repeated items (core/duplicates.h).
//
// Which values are valid, and every issue code with its path, is in the cases shared with
// tools/check_schemas.py (tests/data/schemas/conformance/values.json, run by
// tst_schemaconformance). Here: the limits on what is reported and on the work a hostile value can
// cause, and schemaAt() with the examples of the ui-bridge contract.

#include "core/duplicates.h"
#include "core/issue.h"
#include "core/json.h"
#include "core/valuecheck.h"
#include "core/valueschema.h"

#include <cstddef>
#include <filesystem>
#include <QElapsedTimer>
#include <QTest>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

using namespace hyprconfig::core;
using namespace hyprconfig::core::schema;

namespace {

using Path = std::vector<ValuePathStep>;

constexpr json::Limits kLargeValue{.maxBytes = std::size_t{64} * 1024 * 1024, .maxDepth = 32};

json::Value parsed(std::string_view text)
{
    auto result = json::parse(text, kLargeValue);
    if (auto *value = std::get_if<json::Value>(&result)) {
        return std::move(*value);
    }
    qFatal("bad JSON in test");
}

ValueSchema schemaOf(const json::Value &node, const Definitions &definitions = {})
{
    auto result = parseValueSchema(node, {.optionRoot = false}, definitions);
    if (auto *schema = std::get_if<ValueSchema>(&result)) {
        return std::move(*schema);
    }
    qFatal("node rejected in test");
}

ValueSchema schemaOf(std::string_view text)
{
    return schemaOf(parsed(text));
}

// `text`, `count` times, with commas between.
std::string repeated(std::string_view text, std::size_t count)
{
    std::string result;
    result.reserve((text.size() + 1) * count);
    for (std::size_t i = 0; i < count; ++i) {
        result += i == 0 ? "" : ",";
        result += text;
    }
    return result;
}

// An option of the example schema (tests/data/schemas/README.md).
class ExampleOption
{
  public:
    explicit ExampleOption(std::string_view id)
    {
        const auto bytes = json::readFile(std::filesystem::path(HYPRCONFIG_TEST_DATA_DIR) /
                                              "schemas" / "example_shell" / "1.0.json",
                                          json::schemaFileLimits.maxBytes);
        const auto *text = std::get_if<std::string>(&bytes);
        if (text == nullptr) {
            qFatal("the example schema cannot be read");
        }
        const json::Value file = parsed(*text);
        const auto definitions = parseDefinitions(*file.find("$defs"));
        const auto *read = std::get_if<Definitions>(&definitions);
        const json::Value *node = file.find("options")->find(id);
        if (read == nullptr || node == nullptr) {
            qFatal("the example schema does not have what the test needs");
        }
        auto result = parseValueSchema(*node, {.optionRoot = true}, *read);
        if (auto *schema = std::get_if<ValueSchema>(&result)) {
            m_schema = std::move(*schema);
        }
    }

    [[nodiscard]] const ValueSchema &schema() const { return m_schema; }
    [[nodiscard]] SchemaPart at(const Path &path) const { return schemaAt(m_schema, path); }

  private:
    ValueSchema m_schema;
};

class TestValueCheck : public QObject
{
    Q_OBJECT

  private slots:
    void issueLimit();
    void hugeValues();
    void duplicates();
    void pathsOfTheContract();
    void pathsFollowTheSchema();
    void pathsToNothing();
    void locksReachEveryPartBelow();
    void locksThroughReferences();
};

// However many problems a value has, only the first kMaxValueIssues are reported.
void TestValueCheck::issueLimit()
{
    const ValueSchema list =
        schemaOf(R"({"type": "array", "items": {"type": "integer"}, "maxItems": 1000})");
    const auto issues = validateValue(list, parsed("[" + repeated("true", 1000) + "]"));
    QCOMPARE(issues.size(), kMaxValueIssues);
    QCOMPARE(issues.back().path, Path{kMaxValueIssues - 1});

    const ValueSchema unique = schemaOf(
        R"({"type": "array", "items": {"type": "integer"}, "maxItems": 1000, "uniqueItems": true})");
    QCOMPARE(validateValue(unique, parsed("[" + repeated("7", 1000) + "]")).size(),
             kMaxValueIssues);

    const ValueSchema strings =
        schemaOf(R"({"x-anyType": ["string", "array-of-string"], "maxItems": 1000})");
    QCOMPARE(validateValue(strings, parsed("[" + repeated("1", 1000) + "]")).size(),
             kMaxValueIssues);
}

// A schema and a value made to be slow: the work must follow the size of the value, not its size
// times the size of the schema.
void TestValueCheck::hugeValues()
{
    std::string properties;
    std::string order;
    for (int i = 0; i < 20'000; ++i) {
        const std::string name = "f" + std::to_string(i);
        properties += (i == 0 ? "\"" : ",\"") + name + R"(": {"type": "boolean"})";
        order += (i == 0 ? "\"" : ",\"") + name + "\"";
    }
    const std::string group =
        R"({"type": "object", "properties": {)" + properties + R"(}, "x-order": [)" + order + "]";
    const auto inLists = [](const std::string &node) {
        return R"({"type": "array", "maxItems": 1000, "items": {"type": "array", "maxItems": 1000, )"
               R"("items": )" +
               node + "}}";
    };
    const json::Value value =
        parsed("[" + repeated("[" + repeated("{}", 1000) + "]", 1000) + "]"); // a million groups

    const ValueSchema optional = schemaOf(inLists(group + "}"));
    const ValueSchema required = schemaOf(inLists(group + R"(, "required": [)" + order + "]}"));
    QElapsedTimer timer;
    timer.start();
    QVERIFY(validateValue(optional, value).empty());
    QCOMPARE(validateValue(required, value).size(), kMaxValueIssues);
    // Far above what it takes (well under a second), far below what the slow way would.
    QVERIFY2(timer.elapsed() < 20'000, "the check takes time for every field of every group");
}

void TestValueCheck::duplicates()
{
    const auto of = [](std::string_view text) {
        const json::Value list = parsed(text);
        return duplicateItems(list.items());
    };
    using Indexes = std::vector<std::size_t>;
    QCOMPARE(of("[]"), Indexes{});
    QCOMPARE(of(R"(["b", "a", "b", "a", "b"])"), (Indexes{2, 3, 4}));
    QCOMPARE(of("[1, 1.0, 0.0, -0.0, true, false, true]"), (Indexes{1, 3, 6}));
    // Numbers a double cannot tell apart, and one it holds exactly.
    QCOMPARE(of("[9007199254740993, 9007199254740992, 9007199254740992.0]"), Indexes{2});
    // Not scalars: never duplicates, and never in the way of the others.
    QCOMPARE(of(R"([null, "a", null, [], [], {}, {}, "a"])"), Indexes{7});
}

// The examples of ui-bridge §6.7 and §7.
void TestValueCheck::pathsOfTheContract()
{
    const ExampleOption entries("panel.entries");
    const SchemaPart id = entries.at({std::size_t{2}, "id"});
    QVERIFY(id);
    QCOMPARE(id.schema, resolved(*entries.schema().items).findField("id")->schema.get());

    const ExampleOption margins("panel.margins");
    const SchemaPart top = margins.at({"top"});
    QVERIFY(top);
    QCOMPARE(top.schema, resolved(margins.schema()).findField("top")->schema.get());

    const ExampleOption steps("idle.steps");
    const SchemaPart action = steps.at({std::size_t{1}, "action"});
    QVERIFY(action);
    QVERIFY(!action.stringItem);
    const SchemaPart item = steps.at({std::size_t{1}, "action", std::size_t{1}});
    QVERIFY(item.stringItem);
    QCOMPARE(item.schema, action.schema);
    // The first step's action is a string in the default value: the path follows the schema.
    QCOMPARE(steps.at({std::size_t{0}, "action", std::size_t{1}}).schema, item.schema);
}

void TestValueCheck::pathsFollowTheSchema()
{
    const json::Value defs = parsed(R"({"names": {"type": "array", "maxItems": 2, "title": "Shared",
                                                  "items": {"type": "string"}}})");
    auto read = parseDefinitions(defs);
    const auto *definitions = std::get_if<Definitions>(&read);
    QVERIFY(definitions != nullptr);
    const ValueSchema map = schemaOf(parsed(R"({"type": "object", "maxProperties": 3,
        "additionalProperties": {"$ref": "#/$defs/names", "title": "Names"}})"),
                                     *definitions);

    QCOMPARE(schemaAt(map, Path{}).schema, &map);
    // Any key, also one that could not be added, and any index.
    const SchemaPart names = schemaAt(map, Path{"not a valid key"});
    QVERIFY(names);
    QCOMPARE(names.schema->title, std::string("Names")); // the $ref node, with its own title
    const SchemaPart name = schemaAt(map, Path{"a", std::size_t{999}});
    QVERIFY(name);
    QCOMPARE(name.schema, definitions->find("names")->schema->items.get());
}

void TestValueCheck::pathsToNothing()
{
    const ExampleOption steps("idle.steps");
    QVERIFY(!steps.at({"action"}));                       // a key on a list
    QVERIFY(!steps.at({std::size_t{0}, std::size_t{0}})); // an index on a group
    QVERIFY(!steps.at({std::size_t{0}, "nope"}));         // no such field
    QVERIFY(!steps.at({std::size_t{0}, "action", "x"}));  // a key on a list
    QVERIFY(!steps.at({std::size_t{0}, "action", std::size_t{0}, std::size_t{0}})); // in a string

    const ValueSchema map = schemaOf(
        R"({"type": "object", "additionalProperties": {"type": "boolean"}, "maxProperties": 3})");
    QVERIFY(!schemaAt(map, Path{std::size_t{0}}));      // an index on a map
    QVERIFY(!schemaAt(map, Path{"a", "b"}));            // inside a scalar
    QVERIFY(!schemaAt(map, Path{"a", std::size_t{0}})); // inside a scalar
    const ValueSchema any = schemaOf(R"({"x-anyType": ["string", "integer"]})");
    QVERIFY(!schemaAt(any, Path{std::size_t{0}})); // lists no array-of-string
}

// A command field or a read-only node locks every part below it, and nothing beside or above it.
void TestValueCheck::locksReachEveryPartBelow()
{
    const ExampleOption command("idle.lock_command");
    QVERIFY(command.at({}).executes);
    QVERIFY(command.at({std::size_t{0}}).executes);
    QVERIFY(!command.at({std::size_t{0}}).readOnly);

    const ValueSchema strings = schemaOf(
        R"({"type": "array", "items": {"type": "string"}, "maxItems": 32, "x-executes": true})");
    const SchemaPart item = schemaAt(strings, Path{std::size_t{0}});
    QVERIFY(item.executes);
    QVERIFY(!item.schema->scalar.executes); // the node itself does not know

    const ValueSchema group = schemaOf(R"({"type": "object", "x-order": ["run", "limits", "name"],
        "properties": {
            "run": {"x-anyType": ["string", "array-of-string"], "maxItems": 4, "x-executes": true},
            "limits": {"type": "object", "readOnly": true, "additionalProperties":
                {"type": "array", "items": {"type": "integer"}, "maxItems": 3}, "maxProperties": 3},
            "name": {"type": "string"}}})");
    QVERIFY(!schemaAt(group, Path{}).executes);
    QVERIFY(!schemaAt(group, Path{}).readOnly);
    QVERIFY(schemaAt(group, Path{"run"}).executes);
    const SchemaPart word = schemaAt(group, Path{"run", std::size_t{1}});
    QVERIFY(word.stringItem);
    QVERIFY(word.executes);
    QVERIFY(schemaAt(group, Path{"limits"}).readOnly);
    QVERIFY(schemaAt(group, Path{"limits", "a"}).readOnly);
    const SchemaPart number = schemaAt(group, Path{"limits", "a", std::size_t{0}});
    QVERIFY(number.readOnly);
    QVERIFY(!number.executes);
    QVERIFY(!schemaAt(group, Path{"name"}).executes);
    QVERIFY(!schemaAt(group, Path{"name"}).readOnly);
}

// The definition and what is written next to `$ref` both lock; neither unlocks the other.
void TestValueCheck::locksThroughReferences()
{
    const auto read = parseDefinitions(parsed(R"({
        "command": {"type": "array", "items": {"type": "string"}, "maxItems": 4, "x-executes": true},
        "fixed": {"type": "array", "items": {"type": "string"}, "maxItems": 4, "readOnly": true},
        "word": {"type": "string", "readOnly": true},
        "free": {"type": "array", "items": {"type": "string"}, "maxItems": 4}})"));
    const auto *definitions = std::get_if<Definitions>(&read);
    QVERIFY(definitions != nullptr);
    const ValueSchema group = schemaOf(parsed(R"({"type": "object",
        "x-order": ["command", "fixed", "word", "locked", "free"],
        "properties": {
            "command": {"$ref": "#/$defs/command"},
            "fixed": {"$ref": "#/$defs/fixed", "readOnly": false},
            "word": {"$ref": "#/$defs/word"},
            "locked": {"$ref": "#/$defs/free", "readOnly": true},
            "free": {"$ref": "#/$defs/free"}}})"),
                                       *definitions);
    const auto at = [&group](const Path &path) { return schemaAt(group, path); };
    QVERIFY(at({"command"}).executes);
    QVERIFY(at({"command", std::size_t{0}}).executes);
    QVERIFY(at({"fixed"}).readOnly);
    QVERIFY(at({"fixed", std::size_t{0}}).readOnly);
    QVERIFY(at({"word"}).readOnly);
    QVERIFY(at({"locked"}).readOnly);
    QVERIFY(at({"locked", std::size_t{0}}).readOnly);
    QVERIFY(!at({"free", std::size_t{0}}).readOnly);
    QVERIFY(!at({"free", std::size_t{0}}).executes);
}

} // namespace

QTEST_GUILESS_MAIN(TestValueCheck)
#include "tst_valuecheck.moc"
