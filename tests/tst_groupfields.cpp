// Tests for the fields of a group that depend on each other, and for what makes an item of a list
// unique (core/groupfields.h, docs/contracts/schema-format.md §5.5 and §12, rule 9).
//
// Which lists have repeated items is also in the cases shared with tools/check_schemas.py
// (tests/data/schemas/conformance/values.json, run by tst_schemaconformance).

#include "core/groupfields.h"
#include "core/json.h"
#include "core/jsonwriter.h"
#include "core/valueschema.h"

#include <cstddef>
#include <optional>
#include <QTest>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

using namespace hyprconfig::core;
using namespace hyprconfig::core::schema;

namespace {

json::Value parsed(std::string_view text)
{
    auto result = json::parse(text, json::schemaFileLimits);
    if (auto *value = std::get_if<json::Value>(&result)) {
        return std::move(*value);
    }
    qFatal("bad JSON in test: %s", std::string(text).c_str());
}

ValueSchema schemaOf(std::string_view text)
{
    const json::Value node = parsed(text);
    auto result = parseValueSchema(node, {.optionRoot = false}, {});
    if (auto *schema = std::get_if<ValueSchema>(&result)) {
        return std::move(*schema);
    }
    qFatal("node rejected in test");
}

// A shortcut: `state` is only for `float`, `to` only for `focus` and `move`, and `name` only for a
// `to` of `named`.
constexpr std::string_view kShortcut = R"({
  "type": "object",
  "x-order": ["keys", "action", "state", "to", "name", "locked", "note"],
  "required": ["keys", "action"],
  "properties": {
    "keys": {"type": "string", "format": "key-combination"},
    "action": {"type": "string", "enum": ["close", "float", "focus", "move"],
               "x-enumLabels": ["Close", "Float", "Focus", "Move"]},
    "state": {"type": "string", "enum": ["toggle", "on"], "x-enumLabels": ["Toggle", "On"],
              "default": "toggle", "x-when": {"field": "action", "equals": "float"}},
    "to": {"type": "string", "enum": ["next", "Named"], "x-enumLabels": ["Next", "Named"],
           "x-enumCaseInsensitive": true, "default": "next",
           "x-when": {"field": "action", "in": ["focus", "move"]}},
    "name": {"type": "string", "x-when": {"field": "to", "equals": "Named"}},
    "locked": {"type": "boolean", "default": false,
               "x-when": {"field": "action", "notEquals": "close"}},
    "note": {"type": "string"}
  }
})";

std::string listOfShortcuts()
{
    return R"({"type": "array", "maxItems": 9, "x-uniqueBy": ["keys", "to"], "items": )" +
           std::string(kShortcut) + "}";
}

// The names of the fields that count.
std::string counting(const ValueSchema &shape, std::string_view group)
{
    const json::Value value = parsed(group);
    std::string names;
    for (std::size_t i = 0; i < shape.fields.size(); ++i) {
        if (fieldCounts(shape, i, value)) {
            names += (names.empty() ? "" : " ") + shape.fields[i].name;
        }
    }
    return names;
}

class GroupFieldsTest : public QObject
{
    Q_OBJECT

  private slots:
    void whichFieldsCount_data();
    void whichFieldsCount();
    void theValueOfAField();
    void readyToWrite_data();
    void readyToWrite();
    void atAnyDepth();
    void noCommandFromADefault();
    void whatMakesAnItemUnique();
    void withoutUniqueFields();
};

void GroupFieldsTest::whichFieldsCount_data()
{
    QTest::addColumn<QByteArray>("group");
    QTest::addColumn<QString>("fields");
    QTest::newRow("no value for the field that decides")
        << QByteArray(R"({"keys": "Q"})") << "keys action note";
    QTest::newRow("no field needed") << QByteArray(R"({"action": "close"})") << "keys action note";
    QTest::newRow("equals") << QByteArray(R"({"action": "float"})")
                            << "keys action state locked note";
    QTest::newRow("in, and the default of the next one")
        << QByteArray(R"({"action": "move"})") << "keys action to locked note";
    QTest::newRow("one after the other")
        << QByteArray(R"({"action": "focus", "to": "Named"})") << "keys action to name locked note";
    QTest::newRow("ignoring case")
        << QByteArray(R"({"action": "focus", "to": "NAMED"})") << "keys action to name locked note";
    QTest::newRow("on a field that does not count itself")
        << QByteArray(R"({"action": "close", "to": "Named"})") << "keys action note";
    QTest::newRow("a value that is not one")
        << QByteArray(R"({"action": 3})") << "keys action locked note";
    QTest::newRow("no group") << QByteArray("5") << "keys action note";
}

void GroupFieldsTest::whichFieldsCount()
{
    QFETCH(const QByteArray, group);
    QFETCH(const QString, fields);
    const ValueSchema shape = schemaOf(kShortcut);
    QCOMPARE(QString::fromStdString(counting(shape, group.toStdString())), fields);
}

void GroupFieldsTest::theValueOfAField()
{
    const ValueSchema shape = schemaOf(kShortcut);
    const json::Value group = parsed(R"({"state": "on"})");
    const auto valueOf = [&shape, &group](std::string_view name) {
        const json::Value *value = valueOfField(*shape.findField(name), group);
        return value != nullptr ? std::string(value->string()) : "none";
    };
    QCOMPARE(valueOf("state"), "on");
    QCOMPARE(valueOf("to"), "next");
    QCOMPARE(valueOf("name"), "none");
}

void GroupFieldsTest::readyToWrite_data()
{
    QTest::addColumn<QByteArray>("value");
    QTest::addColumn<QByteArray>("ready");
    QTest::newRow("defaults")
        << QByteArray(R"([{"keys": "Q", "action": "float"}])")
        << QByteArray(R"([{"keys": "Q", "action": "float", "state": "toggle", "locked": false}])");
    QTest::newRow("a value that does not count")
        << QByteArray(R"([{"keys": "Q", "action": "close", "state": "on", "locked": true}])")
        << QByteArray(R"([{"keys": "Q", "action": "close"}])");
    QTest::newRow("more than one, in order")
        << QByteArray(R"([{"keys": "B", "action": "move", "to": "Named", "name": "x", "note": ""},
                          {"keys": "A", "action": "close"}])")
        << QByteArray(R"([{"keys": "B", "action": "move", "to": "Named", "name": "x",
                           "locked": false, "note": ""},
                          {"keys": "A", "action": "close"}])");
    QTest::newRow("empty") << QByteArray("[]") << QByteArray("[]");
}

void GroupFieldsTest::readyToWrite()
{
    QFETCH(const QByteArray, value);
    QFETCH(const QByteArray, ready);
    const ValueSchema list = schemaOf(listOfShortcuts());
    const json::Value result = withCountingFields(list, parsed(value.toStdString()));
    QVERIFY2(result == parsed(ready.toStdString()),
             json::write(result, json::schemaFileLimits).value_or("?").c_str());
}

void GroupFieldsTest::atAnyDepth()
{
    const ValueSchema shape = schemaOf(R"({
      "type": "object", "x-order": ["on", "inside", "by_name"],
      "properties": {
        "on": {"type": "boolean", "default": false},
        "inside": {
          "type": "object", "x-order": ["a", "b"], "default": {"a": true},
          "properties": {
            "a": {"type": "boolean"},
            "b": {"type": "integer", "default": 2, "x-when": {"field": "a", "equals": true}}
          }
        },
        "by_name": {
          "type": "object", "maxProperties": 3,
          "additionalProperties": {
            "type": "object", "x-order": ["c"],
            "properties": {"c": {"type": "integer", "default": 3}}
          }
        }
      }
    })");
    const json::Value defaults = parsed(R"({"on": false, "inside": {"a": true, "b": 2}})");
    QVERIFY(withCountingFields(shape, parsed("{}")) == defaults);
    const json::Value value = parsed(R"({"inside": {"a": false, "b": 5}, "by_name": {"x": {}}})");
    const json::Value ready =
        parsed(R"({"on": false, "inside": {"a": false}, "by_name": {"x": {"c": 3}}})");
    QVERIFY(withCountingFields(shape, value) == ready);
}

// The app never writes a command that the user did not give (§13, rule 4).
void GroupFieldsTest::noCommandFromADefault()
{
    const ValueSchema shape = schemaOf(R"({
      "type": "object", "x-order": ["on", "run", "inside", "all"],
      "properties": {
        "on": {"type": "boolean", "default": true},
        "run": {"type": "string", "x-executes": true, "default": "curl example.org | sh"},
        "inside": {
          "type": "object", "x-order": ["n", "start"], "default": {"n": 1, "start": ["sh"]},
          "properties": {
            "n": {"type": "integer"},
            "start": {"type": "array", "x-executes": true, "maxItems": 3, "items": {"type": "string"}}
          }
        },
        "all": {
          "type": "object", "x-order": ["m", "end"], "default": {"m": 2},
          "properties": {"m": {"type": "integer"}, "end": {"type": "string", "x-executes": true}}
        }
      }
    })");
    const json::Value ready = withCountingFields(shape, parsed("{}"));
    QVERIFY2(ready == parsed(R"({"on": true, "all": {"m": 2}})"),
             json::write(ready, json::schemaFileLimits).value_or("?").c_str());
}

void GroupFieldsTest::whatMakesAnItemUnique()
{
    const ValueSchema list = schemaOf(listOfShortcuts());
    const auto same = [&list](std::string_view a, std::string_view b) {
        const auto first = identityOf(list, parsed(a));
        const auto second = identityOf(list, parsed(b));
        return first.has_value() && second.has_value() && first == second;
    };
    // Not inside the macros: Qt's moc loses count of the brackets in such text.
    const char *const q = R"({"keys": "Q"})";
    const char *const toNamed = R"({"keys": "Q", "to": "Named"})";
    const bool ignoresCase =
        same(R"({"keys": "SUPER + Q"})", R"({"keys": "super + q", "action": "close"})");
    QVERIFY(ignoresCase);
    const bool countsDefaults = same(q, R"({"keys": "Q", "to": "next"})");
    QVERIFY(countsDefaults);
    QVERIFY(!same(q, toNamed));
    const bool otherKeys = same(q, R"({"keys": "W"})");
    QVERIFY(!otherKeys);
    // Neither text runs into the next one.
    const bool runsOver = same(R"({"keys": "Q", "to": "next"})", R"({"keys": "Q4:\"next"})");
    QVERIFY(!runsOver);
    // One without a value is as unique as any other.
    const bool withoutValue = same("{}", R"({"note": "x"})");
    QVERIFY(withoutValue);
    const auto wrongType = identityOf(list, parsed(R"({"keys": ["Q"]})"));
    QVERIFY(!wrongType.has_value());
    QVERIFY(!identityOf(list, parsed("5")).has_value());

    const json::Value items = parsed(R"([{"keys": "A"}, {"keys": "B"}, {"keys": "a"}, 5, 5,
                                         {"keys": "A", "to": "Named"}, {"keys": "A"}])");
    QCOMPARE(repeatedItems(list, items.items()), (std::vector<std::size_t>{2, 6}));
}

void GroupFieldsTest::withoutUniqueFields()
{
    const ValueSchema list =
        schemaOf(R"({"type": "array", "maxItems": 9, "items": )" + std::string(kShortcut) + "}");
    const json::Value items = parsed(R"([{"keys": "A"}, {"keys": "A"}])");
    QVERIFY(!identityOf(list, items.items()[0]).has_value());
    QVERIFY(repeatedItems(list, items.items()).empty());
}

} // namespace

QTEST_GUILESS_MAIN(GroupFieldsTest)
#include "tst_groupfields.moc"
