// Tests for putting changes into a file a target owns (core/targetedit.h). No file is written: they
// compare trees.

#include "core/issue.h"
#include "core/json.h"
#include "core/schemabindings.h"
#include "core/schemaloader.h"
#include "core/targetedit.h"
#include "core/targetfile.h"

#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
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

// `main` and `main_monitor` are files of their own; `shared` and `shared_monitor` are one file.
constexpr std::string_view kSchema = R"j({
  "hyprconfigSchema": 1,
  "target": "test_shell",
  "title": "Test",
  "versions": { "min": "1.0.0", "max": null },
  "groups": [ { "id": "all", "title": "All", "sections": [
    { "id": "main", "options": ["size", "tint", "gap", "rules", "steps", "command", "deep"] }
  ] } ],
  "options": {
    "size": {
      "type": "integer", "default": 1, "maximum": 9, "title": "Size",
      "x-scopes": ["global", "monitor"]
    },
    "tint": { "type": "string", "format": "color", "default": "#000000", "title": "Tint" },
    "gap": {
      "type": "integer", "default": 1, "title": "Gap", "x-scopes": ["global", "monitor"]
    },
    "rules": {
      "type": "array", "maxItems": 5, "default": [], "title": "Rules", "x-ordered": true,
      "items": {
        "type": "object", "x-order": ["id", "tint"], "properties": {
          "id": { "type": "string", "title": "Id" },
          "tint": { "type": "string", "format": "color", "title": "Tint" }
        }
      }
    },
    "steps": {
      "type": "array", "maxItems": 5, "default": [], "title": "Steps",
      "items": {
        "type": "object", "x-order": ["on", "run"], "properties": {
          "on": { "type": "boolean", "title": "On" },
          "run": { "type": "string", "title": "Run", "x-executes": true }
        }
      }
    },
    "command": { "type": "string", "default": "", "title": "Command", "x-executes": true },
    "deep": { "type": "integer", "default": 1, "title": "Deep" }
  },
  "storage": {
    "bindings": {
      "size": {
        "global": { "location": "main", "path": ["panel", "size"] },
        "monitor": { "location": "main_monitor", "path": ["panel", "size"] }
      },
      "tint": {
        "global": { "location": "main", "path": ["panel", "tint"] }, "colorEncoding": "hex_argb"
      },
      "gap": {
        "global": { "location": "shared", "path": ["gap"] },
        "monitor": { "location": "shared_monitor", "path": ["monitors", "{monitor}", "gap"] }
      },
      "rules": {
        "global": { "location": "main", "path": ["rules"] }, "colorEncoding": "hex_argb"
      },
      "steps": { "global": { "location": "main", "path": ["steps"] } },
      "command": { "global": { "location": "main", "path": ["run", "command"] } },
      "deep": { "global": { "location": "main", "path": ["a", "b", "c"] } }
    }
  }
})j";

const Locations &testLocations()
{
    static const std::optional<Locations> locations = makeLocations({
        {.id = "main", .pathRoot = "main"},
        {
            .id = "main_monitor",
            .scope = Scope::Monitor,
            .pathRoot = "main_monitor",
            .monitorsIn = MonitorsIn::Files,
        },
        {.id = "shared", .pathRoot = "shared"},
        {
            .id = "shared_monitor",
            .scope = Scope::Monitor,
            .pathRoot = "shared",
            .monitorsIn = MonitorsIn::Keys,
        },
    });
    if (!locations.has_value()) {
        qFatal("the test's locations are not valid");
    }
    return *locations;
}

const SchemaFile &testSchema()
{
    static const auto result = parseSchemaFile(kSchema, "test_shell", testLocations());
    const auto *schema = std::get_if<SchemaFile>(&result);
    if (schema == nullptr) {
        qFatal("the test's schema is not valid");
    }
    return *schema;
}

json::Value parsed(std::string_view text)
{
    auto result = json::parse(text, configFileLimits);
    auto *value = std::get_if<json::Value>(&result);
    if (value == nullptr) {
        qFatal("the test's JSON is not valid: %s", std::string(text).c_str());
    }
    return std::move(*value);
}

// `value` is JSON, empty for a reset.
ValueChange change(std::string_view id, std::string_view value, std::string_view monitor = {})
{
    const Option *option = testSchema().catalog.find(id);
    if (option == nullptr) {
        qFatal("no such option: %s", std::string(id).c_str());
    }
    return {
        .option = static_cast<std::size_t>(option - testSchema().catalog.options.data()),
        .monitor = std::string(monitor),
        .value = value.empty() ? nullptr : std::make_shared<const json::Value>(parsed(value)),
    };
}

// NOLINTNEXTLINE(misc-no-recursion): test data
std::string dump(const json::Value &value)
{
    std::string text;
    switch (value.kind()) {
    case json::Kind::Null:
        return "null";
    case json::Kind::Boolean:
        return value.boolean() ? "true" : "false";
    case json::Kind::String:
        return "'" + std::string(value.string()) + "'";
    case json::Kind::Array:
        for (const json::Value &item : value.items()) {
            text += (text.empty() ? "" : ",") + dump(item);
        }
        return "[" + text + "]";
    case json::Kind::Object:
        for (const json::Member &member : value.members()) {
            text += (text.empty() ? "" : ",") + member.key + ":" + dump(member.value);
        }
        return "{" + text + "}";
    default:
        return std::to_string(value.integer().value_or(-1));
    }
}

// The new tree, keys in their order, or the issues: "Command steps | BadPath size".
std::string changed(std::string_view tree, const std::vector<ValueChange> &changes,
                    std::string_view root = "main", std::string_view monitor = {})
{
    const auto result =
        changeValues(testSchema(), testLocations(), root, parsed(tree), monitor, changes);
    if (const auto *value = std::get_if<json::Value>(&result)) {
        return dump(*value);
    }
    std::string text;
    for (const Issue &issue : std::get<std::vector<Issue>>(result)) {
        text += text.empty() ? "" : " | ";
        text += issueCodeName(issue.code);
        text += ' ' + issue.optionId;
    }
    return text;
}

class TargetEditTest : public QObject
{
    Q_OBJECT

  private slots:
    void writesOnlyTheChange();
    void makesWhatIsMissing();
    void resetRemovesTheKey();
    void aResetOfNothingChangesNothing();
    void colorsKeepTheirText();
    void unknownFieldsStay();
    void eachFileGetsItsOwnChanges();
    void monitorsInKeys();
    void commandsAreNeverTouched();
    void refusesTogether();
    void neverReplacesWhatIsInTheWay();
    void whatWasWrongStays();
    void unknownFieldsAreWritten();
    void randomChanges();
};

void TargetEditTest::writesOnlyTheChange()
{
    // Unknown keys and an invalid value next to it stay, in their order.
    QCOMPARE(changed(R"({"z":[1,{"q":null}],"panel":{"x":true,"size":3,"tint":5},"a":"b"})",
                     {change("size", "4")}),
             "{z:[1,{q:null}],panel:{x:true,size:4,tint:5},a:'b'}");
    QCOMPARE(changed(R"({"panel":{"size":3}})", {}), "{panel:{size:3}}");
}

void TargetEditTest::makesWhatIsMissing()
{
    QCOMPARE(changed("{}", {change("size", "4")}), "{panel:{size:4}}");
    QCOMPARE(changed(R"({"x":1,"a":{}})", {change("size", "4"), change("deep", "5")}),
             "{x:1,a:{b:{c:5}},panel:{size:4}}");
}

void TargetEditTest::resetRemovesTheKey()
{
    QCOMPARE(changed(R"({"panel":{"size":3,"x":1}})", {change("size", "")}), "{panel:{x:1}}");
    // The objects that this leaves empty go too, but never the file's own.
    QCOMPARE(changed(R"({"panel":{"size":3},"x":1})", {change("size", "")}), "{x:1}");
    QCOMPARE(changed(R"({"a":{"b":{"c":1}}})", {change("deep", "")}), "{}");
    QCOMPARE(changed(R"({"a":{"b":{"c":1},"x":{}}})", {change("deep", "")}), "{a:{x:{}}}");
    // One key goes and another one comes.
    QCOMPARE(
        changed(R"({"panel":{"size":3}})", {change("size", ""), change("tint", R"("#112233FF")")}),
        "{panel:{tint:'#FF112233'}}");
    // An invalid value can be reset.
    QCOMPARE(changed(R"({"panel":{"size":"big","x":1}})", {change("size", "")}), "{panel:{x:1}}");
}

void TargetEditTest::aResetOfNothingChangesNothing()
{
    for (const char *tree : {
             "{}",
             R"({"panel":{}})",
             R"({"panel":5})",
             R"({"panel":null})",
             R"({"panel":{"x":1}})",
             R"({"panel":[{"size":1}]})",
         }) {
        QCOMPARE(changed(tree, {change("size", "")}), dump(parsed(tree)));
    }
}

void TargetEditTest::colorsKeepTheirText()
{
    const char *tree = R"({"panel":{"tint":"#ff112233"},"rules":[{"id":"a","tint":"#abcdef"}]})";
    QCOMPARE(changed(tree, {change("tint", R"("#44556677")")}),
             "{panel:{tint:'#77445566'},rules:[{id:'a',tint:'#abcdef'}]}");
    // Another field of the item changed, not the color.
    QCOMPARE(changed(tree, {change("rules", R"([{"id":"b","tint":"#abcdef"}])")}),
             "{panel:{tint:'#ff112233'},rules:[{id:'b',tint:'#abcdef'}]}");
}

void TargetEditTest::unknownFieldsStay()
{
    // The edits carry them along (core/valueedit.h), and here they are written like the rest.
    QCOMPARE(changed(R"({"rules":[{"id":"a","new":[1]},{"id":"b"}]})",
                     {change("rules", R"([{"id":"b"},{"id":"c","new":[1]}])")}),
             "{rules:[{id:'b'},{id:'c',new:[1]}]}");
}

void TargetEditTest::eachFileGetsItsOwnChanges()
{
    const std::vector<ValueChange> changes{
        change("size", "2"),
        change("size", "3", "DP-1"),
        change("size", "4", "DP-2"),
        change("gap", "5"),
    };
    QCOMPARE(changed("{}", changes), "{panel:{size:2}}");
    QCOMPARE(changed("{}", changes, "main_monitor", "DP-1"), "{panel:{size:3}}");
    QCOMPARE(changed("{}", changes, "main_monitor", "DP-2"), "{panel:{size:4}}");
    QCOMPARE(changed("{}", changes, "main_monitor", "DP-3"), "{}");
    QCOMPARE(changed("{}", changes, "shared"), "{gap:5}");
}

void TargetEditTest::monitorsInKeys()
{
    const char *tree = R"({"monitors":{"../x":{"gap":1},"DP-1":{"gap":2},"DP-2":{"gap":3,"y":1}}})";
    QCOMPARE(changed(tree,
                     {
                         change("gap", "", "DP-1"),
                         change("gap", "7", "DP-2"),
                         change("gap", "8", "DP-3"),
                     },
                     "shared"),
             "{monitors:{../x:{gap:1},DP-2:{gap:7,y:1},DP-3:{gap:8}}}");
    QCOMPARE(changed(tree, {change("gap", "9", "../x")}, "shared"), "UnsupportedMonitor gap");
}

void TargetEditTest::commandsAreNeverTouched()
{
    const char *tree = R"({"run":{"command":"ls"},"steps":[{"on":true,"run":"a"},{"run":"b"}]})";
    // Next to a command, the rest can change.
    QCOMPARE(changed(tree, {change("steps", R"([{"on":false,"run":"a"},{"run":"b","on":true}])")}),
             "{run:{command:'ls'},steps:[{on:false,run:'a'},{run:'b',on:true}]}");
    QCOMPARE(changed(tree, {change("command", R"("rm")")}), "Command command");
    QCOMPARE(changed(tree, {change("command", "")}), "Command command");
    QCOMPARE(changed("{}", {change("command", R"("rm")")}), "Command command");
    for (const char *steps : {
             "",                                                  // reset
             "[]",                                                // removed
             R"([{"on":true,"run":"a"}])",                        // one removed
             R"([{"on":true,"run":"a "},{"run":"b"}])",           // changed
             R"([{"run":"b"},{"on":true,"run":"a"}])",            // moved
             R"([{"on":true,"run":"a"},{"run":"b"},{"run":""}])", // added
             R"([{"on":true,"run":"a"},{}])",                     // gone
         }) {
        QCOMPARE(changed(tree, {change("steps", steps)}), "Command steps");
    }
}

void TargetEditTest::refusesTogether()
{
    QCOMPARE(changed("{}",
                     {
                         change("size", "10"),
                         change("deep", "1"),
                         change("tint", "5"),
                         change("deep", "1", "DP-1"),
                     }),
             "AboveMaximum size | WrongType tint | NotInScope deep");
}

void TargetEditTest::neverReplacesWhatIsInTheWay()
{
    for (const char *tree : {
             R"({"panel":5})",
             R"({"panel":null})",
             R"({"panel":["x"]})",
         }) {
        QCOMPARE(changed(tree, {change("size", "4")}), "BadPath size");
    }
    QCOMPARE(changed(R"({"a":{"b":"x"}})", {change("deep", "4")}), "BadPath deep");
}

// A list is written whole, with the parts of it that nobody changed. One that was already wrong in
// the file does not stand in the way of the others (ui-bridge §16, item 1).
void TargetEditTest::whatWasWrongStays()
{
    const char *rules = R"({"rules":[{"id":5},{"id":"b","tint":"red"},"x"]})";
    QCOMPARE(changed(rules, {change("rules", R"([{"id":5},{"id":"c","tint":"red"},"x"])")}),
             "{rules:[{id:5},{id:'c',tint:'red'},'x']}");
    // The first one was removed.
    QCOMPARE(changed(rules, {change("rules", R"([{"id":"b","tint":"red"},"x"])")}),
             "{rules:[{id:'b',tint:'red'},'x']}");
    // Next to it, a new problem is still one.
    QCOMPARE(changed(rules, {change("rules", R"([{"id":5},{"id":6,"tint":"red"},"x"])")}),
             "WrongType rules");
    QCOMPARE(changed(rules, {change("rules", R"([{"id":5},{"id":5},"x"])")}), "WrongType rules");
    QCOMPARE(changed(R"({"rules":[{"id":"a"}]})", {change("rules", R"([{"id":5}])")}),
             "WrongType rules");

    // A command that is not a text, and the field next to it.
    const char *steps = R"({"steps":[{"on":true,"run":5}]})";
    QCOMPARE(changed(steps, {change("steps", R"([{"on":false,"run":5}])")}),
             "{steps:[{on:false,run:5}]}");
    QCOMPARE(changed(steps, {change("steps", R"([{"on":false,"run":"5"}])")}), "Command steps");
}

// As when another program removed the field and the user kept their own value.
void TargetEditTest::unknownFieldsAreWritten()
{
    QCOMPARE(changed(R"({"rules":[{"id":"a"}]})", {change("rules", R"([{"id":"b","new":[1]}])")}),
             "{rules:[{id:'b',new:[1]}]}");
}

// Random changes, one after another, next to a plain model: what is read back is what was set, and
// the keys that the schema does not know are always there.
void TargetEditTest::randomChanges()
{
    constexpr std::uint32_t seed = 20261223; // the same run every time
    // NOLINTNEXTLINE(bugprone-random-generator-seed,cert-msc32-c,cert-msc51-cpp)
    std::mt19937 random(seed);
    const auto below = [&random](int limit) {
        return std::uniform_int_distribution(0, limit - 1)(random);
    };
    const std::vector<std::string> monitors{"", "DP-1", "DP-2"};
    std::map<std::string, std::string> model;
    json::Value tree = parsed(R"({"x":{"gap":1},"monitors":{"a b":{"gap":1}}})");
    for (int step = 0; step < 2000; ++step) {
        std::vector<ValueChange> changes;
        for (const std::string &monitor : monitors) {
            const int action = below(3);
            if (action == 0) {
                continue;
            }
            const std::string value = action == 1 ? "" : std::to_string(below(9));
            changes.push_back(change("gap", value, monitor));
            model[monitor] = value;
        }
        auto result = changeValues(testSchema(), testLocations(), "shared", tree, {}, changes);
        auto *next = std::get_if<json::Value>(&result);
        QVERIFY(next != nullptr);
        tree = std::move(*next);

        const FileValues read = readValues(testSchema(), testLocations(), "shared", tree, {});
        std::map<std::string, std::string> found;
        for (const SavedValue &saved : read.values) {
            found[saved.monitor] = std::to_string(saved.value.integer().value_or(-1));
        }
        std::map<std::string, std::string> expected = model;
        std::erase_if(expected, [](const auto &entry) { return entry.second.empty(); });
        QCOMPARE(found, expected);
        QVERIFY(read.unsupportedMonitors == std::vector<std::string>{"a b"});
        QVERIFY(tree.find("x") != nullptr && *tree.find("x") == parsed(R"({"gap":1})"));
    }
}

} // namespace

QTEST_GUILESS_MAIN(TargetEditTest)
#include "tst_targetedit.moc"
