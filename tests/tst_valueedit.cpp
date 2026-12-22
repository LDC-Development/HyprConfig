// Tests for changing an option's value (core/valueedit.h).
//
// Which values are valid is tested with the value check (tst_valuecheck, tst_schemaconformance).
// Here: what an edit changes, what it leaves as it was, and what it refuses.

#include "core/issue.h"
#include "core/json.h"
#include "core/valuecheck.h"
#include "core/valueedit.h"
#include "core/valueschema.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <map>
#include <optional>
#include <QByteArray>
#include <QTest>
#include <random>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

using namespace hyprconfig::core;
using namespace hyprconfig::core::schema;

namespace {

// One node for each rule. `x` and `y` are never listed: fields that a newer target may have added.
constexpr std::string_view kSchemas = R"j({
  "$defs": {
    "pair": {
      "type": "object",
      "properties": { "a": { "type": "integer" }, "b": { "type": "integer" } },
      "x-order": ["a", "b"]
    }
  },
  "nodes": {
    "size": { "type": "integer", "minimum": 0, "maximum": 10 },
    "fill": {
      "type": "string",
      "enum": ["Fit", "Fill"],
      "x-enumLabels": ["Fit", "Fill"],
      "x-enumCaseInsensitive": true
    },
    "tint": { "type": "string", "format": "color" },
    "command": { "type": "string", "x-executes": true },
    "fixed": { "type": "integer", "readOnly": true },
    "names": {
      "type": "array",
      "items": { "type": "string", "minLength": 1 },
      "minItems": 1,
      "maxItems": 3,
      "uniqueItems": true,
      "x-ordered": true
    },
    "tints": {
      "type": "array",
      "items": { "type": "string", "format": "color" },
      "maxItems": 3,
      "uniqueItems": true
    },
    "margins": {
      "type": "object",
      "properties": {
        "top": { "type": "integer", "maximum": 50 },
        "left": { "type": "integer", "maximum": 50 },
        "tint": { "type": "string", "format": "color" }
      },
      "x-order": ["top", "left", "tint"],
      "required": ["top"]
    },
    "rules": {
      "type": "array",
      "maxItems": 3,
      "x-ordered": true,
      "items": {
        "type": "object",
        "properties": {
          "id": { "type": "string", "format": "identifier" },
          "on": { "type": "boolean" }
        },
        "x-order": ["id", "on"],
        "required": ["id"]
      }
    },
    "steps": {
      "type": "array",
      "maxItems": 3,
      "x-ordered": true,
      "items": {
        "type": "object",
        "properties": {
          "secs": { "type": "integer" },
          "run": {
            "x-anyType": ["string", "array-of-string"],
            "maxItems": 3,
            "x-ordered": true,
            "x-executes": true
          }
        },
        "x-order": ["secs", "run"]
      }
    },
    "hook": {
      "type": "object",
      "properties": {
        "on": { "type": "boolean" },
        "run": { "type": "string", "x-executes": true }
      },
      "x-order": ["on", "run"]
    },
    "service": {
      "type": "object",
      "properties": {
        "on": { "type": "boolean" },
        "args": {
          "type": "array",
          "items": { "type": "string" },
          "maxItems": 3,
          "x-executes": true
        }
      },
      "x-order": ["on", "args"]
    },
    "table": {
      "type": "object",
      "additionalProperties": { "$ref": "#/$defs/pair" },
      "minProperties": 1,
      "maxProperties": 2
    },
    "either": {
      "x-anyType": ["boolean", "array-of-string"],
      "minItems": 1,
      "maxItems": 2,
      "maxLength": 3,
      "x-ordered": true
    },
    "locked": {
      "type": "object",
      "properties": {
        "a": { "type": "integer" },
        "b": { "type": "integer", "readOnly": true, "default": 1 },
        "c": { "$ref": "#/$defs/pair", "readOnly": true },
        "d": {
          "type": "array",
          "items": { "type": "integer" },
          "maxItems": 3,
          "readOnly": true
        }
      },
      "x-order": ["a", "b", "c", "d"]
    },
    "lockedItems": {
      "type": "array",
      "maxItems": 3,
      "items": {
        "type": "object",
        "properties": {
          "a": { "type": "integer" },
          "b": { "type": "integer", "readOnly": true, "default": 1 }
        },
        "x-order": ["a", "b"]
      }
    }
  }
})j";

json::Value parsed(std::string_view text)
{
    auto result = json::parse(text, json::schemaFileLimits);
    if (auto *value = std::get_if<json::Value>(&result)) {
        return std::move(*value);
    }
    qFatal("bad JSON in test: %s", std::string(text).c_str());
}

const std::map<std::string, ValueSchema, std::less<>> &schemas()
{
    static const auto all = [] {
        const json::Value file = parsed(kSchemas);
        const auto definitions = parseDefinitions(*file.find("$defs"));
        std::map<std::string, ValueSchema, std::less<>> nodes;
        for (const json::Member &node : file.find("nodes")->members()) {
            auto read = parseValueSchema(node.value, {}, std::get<Definitions>(definitions));
            auto *schema = std::get_if<ValueSchema>(&read);
            if (schema == nullptr) {
                qFatal("node rejected in test: %s", node.key.c_str());
            }
            nodes.emplace(node.key, std::move(*schema));
        }
        return nodes;
    }();
    return all;
}

// JSON as it is held: the same order, the same spelling. The tests use no text that needs an
// escape.
// NOLINTNEXTLINE(misc-no-recursion): the values of a test are small.
std::string textOf(const json::Value &value)
{
    std::string text;
    switch (value.kind()) {
    case json::Kind::Null:
        return "null";
    case json::Kind::Boolean:
        return value.boolean() ? "true" : "false";
    case json::Kind::Integer:
        return std::to_string(value.integer().value_or(0));
    case json::Kind::Number:
        return QByteArray::number(value.number()).toStdString();
    case json::Kind::String:
        return '"' + std::string(value.string()) + '"';
    case json::Kind::Array:
        for (const json::Value &item : value.items()) {
            text += (text.empty() ? "" : ",") + textOf(item);
        }
        return '[' + text + ']';
    case json::Kind::Object:
        for (const json::Member &member : value.members()) {
            text += (text.empty() ? "\"" : ",\"") + member.key + "\":" + textOf(member.value);
        }
        return '{' + text + '}';
    }
    return text;
}

ValuePath pathOf(const json::Value &steps)
{
    ValuePath path;
    for (const json::Value &step : steps.items()) {
        if (step.kind() == json::Kind::String) {
            path.emplace_back(std::string(step.string()));
        } else {
            path.emplace_back(static_cast<std::size_t>(step.integer().value_or(0)));
        }
    }
    return path;
}

// An edit written as JSON: ["set", path, value], ["insert", path, index, value],
// ["remove", path], ["move", path, from, to], ["add", path, key, value] or
// ["rename", path, old, new].
ValueEdit editOf(std::string_view text)
{
    const json::Value edit = parsed(text);
    const auto part = edit.items();
    const auto index = [&part](std::size_t at) {
        return static_cast<std::size_t>(part[at].integer().value_or(0));
    };
    const std::string_view name = part[0].string();
    if (name == "set") {
        return SetPart{.path = pathOf(part[1]), .value = part[2].clone()};
    }
    if (name == "insert") {
        return InsertItem{.list = pathOf(part[1]), .index = index(2), .value = part[3].clone()};
    }
    if (name == "remove") {
        return RemovePart{.path = pathOf(part[1])};
    }
    if (name == "move") {
        return MoveItem{.list = pathOf(part[1]), .from = index(2), .to = index(3)};
    }
    if (name == "add") {
        return AddEntry{
            .map = pathOf(part[1]),
            .key = std::string(part[2].string()),
            .value = part[3].clone(),
        };
    }
    if (name == "rename") {
        return RenameKey{
            .map = pathOf(part[1]),
            .oldKey = std::string(part[2].string()),
            .newKey = std::string(part[3].string()),
        };
    }
    qFatal("unknown edit in test");
}

// An edit for editOf().
std::string written(std::string_view name, std::string_view path,
                    const std::vector<std::string> &rest)
{
    std::string text = "[\"";
    text.append(name).append("\",[").append(path).append("]");
    for (const std::string &part : rest) {
        text.append(",").append(part);
    }
    return text.append("]");
}

// The new value, or the problems: "BadPath /1/id, WrongType".
std::string outcome(const std::variant<json::Value, std::vector<Issue>> &result)
{
    if (const auto *value = std::get_if<json::Value>(&result)) {
        return textOf(*value);
    }
    std::string text;
    for (const Issue &issue : std::get<std::vector<Issue>>(result)) {
        text += (text.empty() ? "" : ", ") + std::string(issueCodeName(issue.code));
        std::string path;
        for (const ValuePathStep &step : issue.path) {
            const auto *key = std::get_if<std::string>(&step);
            path += '/' + (key != nullptr ? *key : std::to_string(std::get<std::size_t>(step)));
        }
        text += path.empty() ? "" : " " + path;
    }
    return text;
}

// The command fields that `value` sets, in order.
// NOLINTNEXTLINE(misc-no-recursion): bounded by the nesting of the schemas above.
void addCommands(const ValueSchema &node, const json::Value &value, std::string &out)
{
    const ValueSchema &shape = resolved(node);
    if (shape.executes || shape.scalar.executes) {
        out += textOf(value) + ';';
    } else if (shape.kind == ValueSchema::Kind::List) {
        for (const json::Value &item : value.items()) {
            addCommands(*shape.items, item, out);
        }
    } else if (shape.kind == ValueSchema::Kind::Group) {
        for (const json::Member &member : value.members()) {
            if (const Field *field = shape.findField(member.key)) {
                addCommands(*field->schema, member.value, out);
            }
        }
    }
}

std::string commandsIn(const ValueSchema &node, const json::Value &value)
{
    std::string commands;
    addCommands(node, value, commands);
    return commands;
}

class TestValueEdit : public QObject
{
    Q_OBJECT

  private slots:
    void edits_data();
    void edits();
    void unsetValues_data();
    void unsetValues();
    void manyProblems();
    void newValues();
    void randomEdits();
};

void TestValueEdit::edits_data()
{
    QTest::addColumn<QByteArray>("schema");
    QTest::addColumn<QByteArray>("value");
    QTest::addColumn<QByteArray>("edit");
    QTest::addColumn<QByteArray>("expected");
    const auto row = [](const char *name, const char *schema, const char *value, const char *edit,
                        const char *expected) {
        QTest::newRow(name) << QByteArray(schema) << QByteArray(value) << QByteArray(edit)
                            << QByteArray(expected);
    };

    // The whole value.
    row("set", "size", "1", R"(["set",[],5])", "5");
    row("set, not valid", "size", "1", R"(["set",[],11])", "AboveMaximum");
    row("set, another type", "size", "1", R"(["set",[],"5"])", "WrongType");
    row("set over a wrong value", "size", R"("x")", R"(["set",[],5])", "5");
    row("past a scalar", "size", "1", R"(["set",["a"],5])", "BadPath /a");

    // Spelling (schema contract §5.4, ui-bridge §16).
    row("the same enum value", "fill", R"("fit")", R"(["set",[],"Fit"])", R"("fit")");
    row("another enum value", "fill", R"("fit")", R"(["set",[],"fILL"])", R"("Fill")");
    row("no enum value", "fill", R"("fit")", R"(["set",[],"Tile"])", "NotAllowed");
    row("the same color", "tint", R"("#ff0000")", R"(["set",[],"#FF0000FF"])", R"("#ff0000")");
    row("another color", "tint", R"("#ff0000")", R"(["set",[],"#FF000080"])", R"("#FF000080")");
    row("a color without alpha", "tint", R"("#ff0000")", R"(["set",[],"#00ff00"])",
        R"("#00ff00FF")");
    row("not a color", "tint", R"("#ff0000")", R"(["set",[],"red"])", "BadFormat");
    row("the other colors of a list", "tints", R"(["#ff0000","#00ff00"])",
        R"(["set",[],["#FF0000FF","#0000FFFF"]])", R"(["#ff0000","#0000FFFF"])");

    // Groups.
    row("a field", "margins", R"({"left":1,"x":[1],"top":2})", R"(["set",["top"],9])",
        R"({"left":1,"x":[1],"top":9})");
    row("a new field", "margins", R"({"x":0,"top":2})", R"(["set",["left"],9])",
        R"({"x":0,"top":2,"left":9})");
    row("a field, not valid", "margins", R"({"top":2})", R"(["set",["left"],99])",
        "AboveMaximum /left");
    row("next to a wrong field", "margins", R"({"left":"?","top":2})", R"(["set",["top"],3])",
        R"({"left":"?","top":3})");
    row("a field the group does not list", "margins", R"({"top":2,"x":1})", R"(["set",["x"],2])",
        "BadPath /x");
    row("a field of something else", "margins", "7", R"(["set",["top"],2])", "BadPath /top");
    row("a whole group", "margins", R"({"left":1,"x":[1],"tint":"#aabbcc","top":2})",
        R"(["set",[],{"top":3,"tint":"#AABBCCFF"}])", R"({"x":[1],"tint":"#aabbcc","top":3})");
    row("a whole group with an unknown field", "margins", R"({"top":2,"x":1})",
        R"(["set",[],{"top":2,"x":1}])", "BadKey /x");
    row("a whole group without a required field", "margins", R"({"top":2})",
        R"(["set",[],{"left":1}])", "MissingField /top");
    row("removing a field", "margins", R"({"left":1,"x":1,"top":2})", R"(["remove",["left"]])",
        R"({"x":1,"top":2})");
    row("removing a required field", "margins", R"({"left":1,"top":2})", R"(["remove",["top"]])",
        "MissingField /top");
    row("removing a field that is not set", "margins", R"({"top":2})", R"(["remove",["left"]])",
        "BadPath /left");
    row("removing an unknown field", "margins", R"({"top":2,"x":1})", R"(["remove",["x"]])",
        "BadPath /x");
    row("removing everything", "margins", R"({"top":2})", R"(["remove",[]])", "BadPath");

    // Lists.
    row("an item", "names", R"(["a","b"])", R"(["set",[1],"c"])", R"(["a","c"])");
    row("an item, the same", "names", R"(["a","b"])", R"(["set",[1],"b"])", R"(["a","b"])");
    row("an item, repeated", "names", R"(["a","b"])", R"(["set",[1],"a"])", "DuplicateItem /1");
    row("an item, not valid", "names", R"(["a","b"])", R"(["set",[1],""])", "TooShort /1");
    row("an item past the end", "names", R"(["a"])", R"(["set",[1],"b"])", "BadPath /1");
    row("an item by name", "names", R"(["a"])", R"(["set",["a"],"b"])", "BadPath /a");
    row("inserting", "names", R"(["a","b"])", R"(["insert",[],1,"c"])", R"(["a","c","b"])");
    row("inserting at the end", "names", R"(["a"])", R"(["insert",[],1,"c"])", R"(["a","c"])");
    row("inserting past the end", "names", R"(["a"])", R"(["insert",[],2,"c"])", "BadPath /2");
    row("inserting too many", "names", R"(["a","b","c"])", R"(["insert",[],0,"d"])",
        "TooManyItems");
    row("inserting a repeated item", "names", R"(["a"])", R"(["insert",[],0,"a"])",
        "DuplicateItem /0");
    // Items are compared as JSON values (schema contract §5.2), so not by what a color means.
    row("inserting a color spelled another way", "tints", R"(["#ff0000"])",
        R"(["insert",[],1,"#FF0000FF"])", R"(["#ff0000","#FF0000FF"])");
    row("inserting a wrong item", "names", R"(["a"])", R"(["insert",[],0,1])", "WrongType /0");
    row("inserting next to a wrong item", "names", R"([1])", R"(["insert",[],1,"b"])",
        R"([1,"b"])");
    row("inserting into something else", "names", R"("a")", R"(["insert",[],0,"b"])", "BadPath");
    row("inserting into a group", "margins", R"({"top":1})", R"(["insert",[],0,1])", "BadPath");
    row("removing", "names", R"(["a","b"])", R"(["remove",[0]])", R"(["b"])");
    row("removing too many", "names", R"(["a"])", R"(["remove",[0]])", "TooFewItems");
    row("removing one of too many", "names", R"(["a","b","c","d","e"])", R"(["remove",[0]])",
        R"(["b","c","d","e"])");
    row("removing past the end", "names", R"(["a","b"])", R"(["remove",[2]])", "BadPath /2");
    row("moving down", "names", R"(["a","b","c"])", R"(["move",[],0,2])", R"(["b","c","a"])");
    row("moving up", "names", R"(["a","b","c"])", R"(["move",[],2,0])", R"(["c","a","b"])");
    row("moving nowhere", "names", R"(["a","b"])", R"(["move",[],1,1])", R"(["a","b"])");
    row("moving from past the end", "names", R"(["a","b"])", R"(["move",[],2,0])", "BadPath /2");
    row("moving past the end", "names", R"(["a","b"])", R"(["move",[],0,2])", "BadPath /2");
    row("moving without an order", "tints", R"(["#ff0000","#00ff00"])", R"(["move",[],0,1])",
        "NotOrdered");

    // Items keep the fields that the schema does not know (schema contract §12, rule 3).
    const char *rules = R"([{"id":"a","x":1},{"y":2,"id":"b","on":true}])";
    row("a field of an item", "rules", rules, R"(["set",[1,"id"],"c"])",
        R"([{"id":"a","x":1},{"y":2,"id":"c","on":true}])");
    row("a whole item", "rules", rules, R"(["set",[1],{"on":false,"id":"c"}])",
        R"([{"id":"a","x":1},{"y":2,"id":"c","on":false}])");
    row("a moved item", "rules", rules, R"(["move",[],1,0])",
        R"([{"y":2,"id":"b","on":true},{"id":"a","x":1}])");
    row("a removed item", "rules", rules, R"(["remove",[0]])", R"([{"y":2,"id":"b","on":true}])");
    row("a new item", "rules", rules, R"(["insert",[],0,{"id":"b"}])",
        R"([{"id":"b"},{"id":"a","x":1},{"y":2,"id":"b","on":true}])");
    row("a new item with an unknown field", "rules", rules, R"(["insert",[],0,{"id":"b","x":1}])",
        "BadKey /0/x");
    row("a new item that is not complete", "rules", rules, R"(["insert",[],2,{"on":true}])",
        "MissingField /2/id");
    row("a whole list", "rules", rules,
        R"(["set",[],[{"id":"a"},{"id":"b","on":false},{"id":"b","on":true}]])",
        R"([{"id":"a","x":1},{"id":"b","on":false},{"id":"b","on":true}])");
    row("a shorter list", "rules", rules, R"(["set",[],[{"id":"b","on":true}]])",
        R"([{"id":"b","on":true}])");

    row("a whole list, an item without a field", "rules", rules,
        R"(["set",[],[{"id":"a"},{"id":"b"}]])", R"([{"id":"a","x":1},{"id":"b"}])");

    // Maps.
    row("an entry", "table", R"({"p":{"x":1,"a":1}})", R"(["set",["p","a"],2])",
        R"({"p":{"x":1,"a":2}})");
    row("an entry that is not there", "table", R"({"p":{}})", R"(["set",["q"],{}])", "BadPath /q");
    row("adding", "table", R"({"p":{}})", R"(["add",[],"q",{"b":1}])", R"({"p":{},"q":{"b":1}})");
    row("adding a key that is there", "table", R"({"p":{}})", R"(["add",[],"p",{}])",
        "DuplicateKey /p");
    row("adding a wrong key", "table", R"({"p":{}})", R"(["add",[],"1 2",{}])", "BadKey /1 2");
    row("adding a wrong entry", "table", R"({"p":{}})", R"(["add",[],"q",{"b":"1"}])",
        "WrongType /q/b");
    row("adding too many", "table", R"({"p":{},"q":{}})", R"(["add",[],"r",{}])", "TooManyEntries");
    row("adding to a group", "margins", R"({"top":1})", R"(["add",[],"left",1])", "BadPath");
    row("removing an entry", "table", R"({"p":{},"q":{"x":1}})", R"(["remove",["p"]])",
        R"({"q":{"x":1}})");
    row("removing the last entry", "table", R"({"p":{}})", R"(["remove",["p"]])", "TooFewEntries");
    row("renaming", "table", R"({"p":{"x":1},"q":{}})", R"(["rename",[],"p","r"])",
        R"({"r":{"x":1},"q":{}})");
    row("renaming to the same", "table", R"({"p":{"x":1}})", R"(["rename",[],"p","p"])",
        R"({"p":{"x":1}})");
    row("renaming to a key that is there", "table", R"({"p":{},"q":{}})",
        R"(["rename",[],"p","q"])", "DuplicateKey /q");
    row("renaming to a wrong key", "table", R"({"p":{}})", R"(["rename",[],"p",""])", "BadKey /");
    row("renaming what is not there", "table", R"({"p":{}})", R"(["rename",[],"q","r"])",
        "BadPath /q");
    row("renaming in a group", "margins", R"({"top":1})", R"(["rename",[],"top","left"])",
        "BadPath");
    row("a whole map", "table", R"({"p":{"x":1,"a":1},"q":{"x":2}})",
        R"(["set",[],{"p":{"a":2},"r":{}}])", R"({"p":{"x":1,"a":2},"r":{}})");

    // A list of strings has no node for its items (schema contract §5.8).
    row("a string", "either", R"(["a","b"])", R"(["set",[0],"c"])", R"(["c","b"])");
    row("a string, too long", "either", R"(["a"])", R"(["set",[0],"abcd"])", "TooLong /0");
    row("not a string", "either", R"(["a"])", R"(["set",[0],true])", "WrongType /0");
    row("a list in place of a string", "either", R"(["a"])", R"(["set",[0],["b"]])",
        "WrongType /0");
    row("inserting a string", "either", R"(["a"])", R"(["insert",[],0,"b"])", R"(["b","a"])");
    row("too many strings", "either", R"(["a","b"])", R"(["insert",[],0,"b"])", "TooManyItems");
    row("removing a string", "either", R"(["a","b"])", R"(["remove",[1]])", R"(["a"])");
    row("removing the last string", "either", R"(["a"])", R"(["remove",[0]])", "TooFewItems");
    row("moving a string", "either", R"(["a","b"])", R"(["move",[],0,1])", R"(["b","a"])");
    row("another listed type", "either", R"(["a"])", R"(["set",[],false])", "false");
    row("no list now", "either", "true", R"(["insert",[],0,"b"])", "BadPath");

    // Commands never change (schema contract §13, rule 4; ui-bridge §6.6).
    row("a command", "command", R"("a")", R"(["set",[],"b"])", "Command");
    const char *steps = R"([{"run":["a","b"],"secs":1},{"run":"c","x":1}])";
    row("next to a command", "steps", steps, R"(["set",[0,"secs"],2])",
        R"([{"run":["a","b"],"secs":2},{"run":"c","x":1}])");
    row("next to a command, a new field", "steps", steps, R"(["set",[1,"secs"],2])",
        R"([{"run":["a","b"],"secs":1},{"run":"c","x":1,"secs":2}])");
    row("a nested command", "steps", steps, R"(["set",[1,"run"],"c"])", "Command /1/run");
    row("in a command", "steps", steps, R"(["set",[0,"run",0],"c"])", "Command /0/run/0");
    row("inserting in a command", "steps", steps, R"(["insert",[0,"run"],0,"c"])",
        "Command /0/run");
    row("removing from a command", "steps", steps, R"(["remove",[0,"run",0]])", "Command /0/run/0");
    row("moving in a command", "steps", steps, R"(["move",[0,"run"],0,1])", "Command /0/run");
    row("removing a command", "steps", steps, R"(["remove",[0,"run"]])", "Command /0/run");
    row("the item of a command", "steps", steps, R"(["set",[0],{"secs":1}])", "CommandInside /0");
    row("the list of a command", "steps", steps, R"(["set",[],[]])", "CommandInside");
    row("inserting next to a command", "steps", steps, R"(["insert",[],0,{"secs":1}])",
        "CommandInside");
    row("removing the item of a command", "steps", steps, R"(["remove",[1]])", "CommandInside /1");
    row("moving the item of a command", "steps", steps, R"(["move",[],0,1])", "CommandInside");
    row("a command that is not set", "hook", R"({"on":true})", R"(["set",["run"],"a"])",
        "Command /run");
    row("a group that can hold a command", "hook", R"({"on":true})", R"(["set",[],{"on":false}])",
        "CommandInside");

    // Read-only parts.
    row("a read-only value", "fixed", "1", R"(["set",[],2])", "ReadOnly");
    row("a read-only field", "locked", R"({"a":1,"b":2})", R"(["set",["b"],3])", "ReadOnly /b");
    row("in a read-only field", "locked", R"({"c":{"a":1}})", R"(["set",["c","a"],3])",
        "ReadOnly /c/a");
    row("removing a read-only field", "locked", R"({"b":2})", R"(["remove",["b"]])", "ReadOnly /b");
    row("around a read-only field", "locked", R"({"a":1,"b":2})", R"(["set",[],{"a":3,"b":2}])",
        R"({"a":3,"b":2})");
    row("around a read-only field, changed", "locked", R"({"a":1,"b":2})",
        R"(["set",[],{"a":3,"b":1}])", "ReadOnly /b");
    row("around a read-only field, dropped", "locked", R"({"a":1,"b":2})", R"(["set",[],{"a":3}])",
        "ReadOnly /b");
    row("around a read-only field, new", "locked", R"({"a":1})",
        R"(["set",[],{"a":1,"c":{"a":1}}])", "ReadOnly /c");
    row("around a read-only list", "locked", R"({"d":[1,2]})", R"(["set",[],{"a":1,"d":[1,2]}])",
        R"({"d":[1,2],"a":1})");
    row("around a read-only list, shorter", "locked", R"({"d":[1,2]})",
        R"(["set",[],{"a":1,"d":[1]}])", "ReadOnly /d");
    row("around a read-only list, longer", "locked", R"({"d":[1]})",
        R"(["set",[],{"a":1,"d":[1,2]}])", "ReadOnly /d");
    row("a new item with a read-only field", "lockedItems", "[]",
        R"(["insert",[],0,{"a":1,"b":1}])", R"([{"a":1,"b":1}])");
    row("a new item with a changed read-only field", "lockedItems", "[]",
        R"(["insert",[],0,{"b":2}])", "ReadOnly /0/b");
    row("removing an item with a read-only field", "lockedItems", R"([{"b":2}])",
        R"(["remove",[0]])", "[]");
}

void TestValueEdit::edits()
{
    QFETCH(const QByteArray, schema);
    QFETCH(const QByteArray, value);
    QFETCH(const QByteArray, edit);
    QFETCH(const QByteArray, expected);
    const json::Value current = parsed(value.toStdString());
    const json::Value inherited; // never looked at when the scope sets the value
    const auto result =
        applyEdit(schemas().at(schema.toStdString()), {.set = &current, .inherited = &inherited},
                  editOf(edit.toStdString()));
    QCOMPARE(outcome(result), expected.toStdString());
    QCOMPARE(textOf(current), value.toStdString());
}

// An option that the scope does not set: a part of what it inherits is edited.
void TestValueEdit::unsetValues_data()
{
    QTest::addColumn<QByteArray>("schema");
    QTest::addColumn<QByteArray>("inherited");
    QTest::addColumn<QByteArray>("edit");
    QTest::addColumn<QByteArray>("expected");
    const auto row = [](const char *name, const char *schema, const char *inherited,
                        const char *edit, const char *expected) {
        QTest::newRow(name) << QByteArray(schema) << QByteArray(inherited) << QByteArray(edit)
                            << QByteArray(expected);
    };
    row("the whole value", "size", "1", R"(["set",[],5])", "5");
    row("the same value", "size", "1", R"(["set",[],1])", "1");
    row("a field", "margins", R"({"left":1,"x":[1],"top":2})", R"(["set",["top"],9])",
        R"({"left":1,"top":9})");
    row("an unknown field further in", "rules", R"([{"id":"a","x":1},{"x":1,"id":"b"}])",
        R"(["move",[],0,1])", R"([{"id":"b"},{"id":"a"}])");
    row("inserting", "names", R"(["a"])", R"(["insert",[],0,"b"])", R"(["b","a"])");
    row("removing", "table", R"({"p":{"x":1},"q":{"x":1}})", R"(["remove",["p"]])", R"({"q":{}})");
    row("next to a wrong field", "margins", R"({"left":"?","top":2})", R"(["set",["top"],3])",
        "WrongType /left");
    row("the wrong field", "margins", R"({"left":"?","top":2})", R"(["set",["left"],3])",
        R"({"left":3,"top":2})");
    row("next to a command", "steps", R"([{"run":"a","secs":1}])", R"(["set",[0,"secs"],2])",
        "CommandInside /0/secs");
    row("next to a command that is not set", "hook", R"({"on":true})", R"(["set",["on"],false])",
        R"({"on":false})");
    row("next to a command that is a list", "service", R"({"on":true,"args":["a"]})",
        R"(["set",["on"],false])", "CommandInside /on");
    row("a read-only field that is the same", "locked", R"({"a":1,"b":7})",
        R"(["set",[],{"a":2,"b":7}])", R"({"a":2,"b":7})");

    // Nothing is inherited: the target works the value out.
    row("nothing to start from", "margins", "", R"(["set",["top"],9])", "BadPath /top");
    row("nothing to insert into", "names", "", R"(["insert",[],0,"a"])", "BadPath");
    row("nothing to move", "names", "", R"(["move",[],0,0])", "BadPath");
    row("nothing to rename", "table", "", R"(["rename",[],"p","q"])", "BadPath");
    row("nothing to remove", "names", "", R"(["remove",[0]])", "BadPath /0");
    row("nothing to add to", "table", "", R"(["add",[],"p",{}])", "BadPath");
    row("the whole value, from nothing", "margins", "", R"(["set",[],{"top":9}])", R"({"top":9})");
}

void TestValueEdit::unsetValues()
{
    QFETCH(const QByteArray, schema);
    QFETCH(const QByteArray, inherited);
    QFETCH(const QByteArray, edit);
    QFETCH(const QByteArray, expected);
    std::optional<json::Value> value;
    if (!inherited.isEmpty()) {
        value = parsed(inherited.toStdString());
    }
    const auto result = applyEdit(schemas().at(schema.toStdString()),
                                  {.set = nullptr, .inherited = value ? &*value : nullptr},
                                  editOf(edit.toStdString()));
    QCOMPARE(outcome(result), expected.toStdString());
}

// However much is wrong, the answer stays short.
void TestValueEdit::manyProblems()
{
    constexpr int count = 5000;
    std::vector<json::Member> members;
    members.reserve(count);
    for (int i = 0; i < count; ++i) {
        members.push_back({.key = "k" + std::to_string(i), .value = json::Value::fromInteger(i)});
    }
    SetPart edit;
    edit.value = json::Value::fromMembers(std::move(members)).value_or(json::Value());
    const auto result = applyEdit(schemas().at("margins"), {}, std::move(edit));
    const auto *issues = std::get_if<std::vector<Issue>>(&result);
    QVERIFY(issues != nullptr);
    QVERIFY(issues->size() <= 2 * kMaxValueIssues);

    // A path that no schema has is refused before it is followed.
    edit = SetPart{.path = ValuePath(100000, std::size_t{0}), .value = {}};
    QCOMPARE(
        std::get<std::vector<Issue>>(applyEdit(schemas().at("names"), {}, std::move(edit))).size(),
        std::size_t{1});
}

// Values that no JSON file can hold, but that could be made in the app, are refused.
void TestValueEdit::newValues()
{
    const auto set = [](std::string_view schema, json::Value value) {
        SetPart edit;
        edit.value = std::move(value);
        return outcome(applyEdit(schemas().at(std::string(schema)), {}, std::move(edit)));
    };
    QCOMPARE(set("size", json::Value::fromNumber(3.0)), "3");
    QCOMPARE(set("size", json::Value::fromNumber(3.5)), "WrongType");
    QCOMPARE(set("size", json::Value::fromNumber(std::numeric_limits<double>::infinity())),
             "NotFinite");
    QCOMPARE(set("size", json::Value::fromNumber(std::numeric_limits<double>::quiet_NaN())),
             "NotFinite");
    QCOMPARE(set("size", json::Value::fromBoolean(true)), "WrongType");
    QCOMPARE(set("size", json::Value()), "WrongType");
    QCOMPARE(set("names", json::Value::fromString("a")), "WrongType");
    std::vector<json::Value> items;
    items.push_back(json::Value::fromString("\xED\xA0\x80")); // half of a surrogate pair
    items.push_back(json::Value::fromString(std::string("a\0b", 3)));
    QCOMPARE(set("names", json::Value::fromItems(std::move(items))),
             "BadCharacter /0, BadCharacter /1");
}

// Random edits, one after another. Whatever happens, a valid value stays valid, commands stay as
// they were, and a refused edit says why.
void TestValueEdit::randomEdits()
{
    const std::vector<std::pair<std::string, std::string>> starts{
        {"names", R"(["a","b"])"},
        {"tints", R"(["#ff0000"])"},
        {"margins", R"({"top":1,"x":1})"},
        {"rules", R"([{"id":"a","x":1}])"},
        {"steps", R"([{"run":["a","b"],"secs":1},{"run":"c","x":1},{"secs":2}])"},
        {"hook", R"({"run":"a","x":1})"},
        {"service", R"({"args":["a","b"],"on":true})"},
        {"table", R"({"p":{"x":1,"a":1}})"},
        {"either", R"(["a"])"},
        {"locked", R"({"a":1,"b":2,"c":{"a":1}})"},
        {"lockedItems", R"([{"a":1,"b":2}])"},
    };
    const std::vector<std::string> values{
        R"({"args":["z"]})",
        "0",
        "1",
        "99",
        "true",
        R"("a")",
        R"("b")",
        R"("")",
        R"("#00ff00")",
        "[]",
        "{}",
        "null",
        R"(["a"])",
        R"(["c","d"])",
        R"({"top":3})",
        R"({"id":"b"})",
        R"({"id":"c","on":true})",
        R"({"a":1})",
        R"({"a":2,"b":2})",
        R"({"secs":1,"run":"z"})",
        R"({"run":"z"})",
        R"([{"run":"z"}])",
        R"({"p":{"a":3},"q":{}})",
        R"([{"id":"a"}])",
        R"([{"a":1,"b":1}])",
    };
    const std::vector<std::string> steps{
        R"("args")", "0",      "1",       "2",       "3",        R"("top")",
        R"("left")", R"("x")", R"("id")", R"("on")", R"("run")", R"("secs")",
        R"("a")",    R"("b")", R"("c")",  R"("p")",  R"("q")",
    };
    const std::vector<std::string> keys{
        R"("s")", R"("p")", R"("q")", R"("r")", R"("1")",
    };

    constexpr std::uint32_t seed = 11; // the same edits every time
    // NOLINTNEXTLINE(bugprone-random-generator-seed,cert-msc32-c,cert-msc51-cpp)
    std::mt19937 random(seed);
    const auto pick = [&random](const std::vector<std::string> &from) -> const std::string & {
        return from[random() % from.size()];
    };
    std::map<std::string, int> accepted;
    for (int round = 0; round < 3000; ++round) {
        const auto &[name, start] = starts[random() % starts.size()];
        const ValueSchema &schema = schemas().at(name);
        json::Value value = parsed(start);
        const std::string commands = commandsIn(schema, value);
        for (int i = 0; i < 8; ++i) {
            std::string path;
            for (auto length = random() % 4; length > 0; --length) {
                path += (path.empty() ? "" : ",") + pick(steps);
            }
            const std::string index = std::to_string(random() % 4);
            const std::string other = std::to_string(random() % 4);
            const std::vector<std::string> edits{
                written("set", path, {pick(values)}),
                written("insert", path, {index, pick(values)}),
                written("remove", path, {}),
                written("move", path, {index, other}),
                written("add", path, {pick(keys), pick(values)}),
                written("rename", path, {pick(keys), pick(keys)}),
            };
            const std::string &edit = pick(edits);
            std::string context = name;
            context.append(" ").append(textOf(value)).append(" ").append(edit);
            auto result = applyEdit(schema, {.set = &value, .inherited = nullptr}, editOf(edit));
            if (const auto *issues = std::get_if<std::vector<Issue>>(&result)) {
                QVERIFY2(!issues->empty(), context.c_str());
                continue;
            }
            value = std::move(std::get<json::Value>(result));
            ++accepted[edit.substr(2, 3)];
            QVERIFY2(validateValue(schema, value).empty(), context.c_str());
            QVERIFY2(commandsIn(schema, value) == commands, context.c_str());
        }
    }
    QCOMPARE(accepted.size(), std::size_t{6}); // every kind of edit was accepted at times
}

} // namespace

QTEST_GUILESS_MAIN(TestValueEdit)
#include "tst_valueedit.moc"
