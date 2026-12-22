// Tests for the values of a target's options and the changes that are not saved yet
// (core/optionvalues.h).
//
// What one edit does to a value is tested in tst_valueedit. Here: which value it starts from, which
// scope it changes, and what is left to save.

#include "core/issue.h"
#include "core/json.h"
#include "core/optionvalues.h"
#include "core/schemacatalog.h"
#include "core/schemasyntax.h"
#include "core/valueedit.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <QTest>
#include <random>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <variant>
#include <vector>

using namespace hyprconfig::core;
using namespace hyprconfig::core::schema;

namespace {

// The pages show the options in another order than the file has them.
constexpr std::string_view kSchema = R"j({
  "hyprconfigSchema": 1,
  "target": "test_shell",
  "title": "Test",
  "versions": { "min": "1.0.0", "max": null },
  "groups": [
    { "id": "last", "title": "Last", "sections": [
      { "id": "b", "options": ["steps", "command", "fixed", "newer"] },
      { "id": "a", "options": ["rules", "size"] }
    ] },
    { "id": "first", "title": "First", "sections": [
      { "id": "main", "options": ["side", "tint", "screen", "auto", "margins", "when"] }
    ] }
  ],
  "options": {
    "size": {
      "type": "integer", "minimum": 0, "maximum": 10,
      "default": 1, "title": "Size", "x-scopes": ["global", "monitor"]
    },
    "side": {
      "type": "string", "enum": ["Left", "Right"], "x-enumLabels": ["Left", "Right"],
      "x-enumCaseInsensitive": true, "default": "Left", "title": "Side"
    },
    "tint": { "type": "string", "format": "color", "default": "#000000", "title": "Tint" },
    "screen": { "type": "integer", "default": 5, "title": "Screen", "x-scopes": ["monitor"] },
    "auto": {
      "type": "object", "x-order": ["a", "b"],
      "properties": { "a": { "type": "integer" }, "b": { "type": "integer" } },
      "default": { "a": 1, "b": 2 }, "x-defaultFromTarget": true, "title": "Auto",
      "x-scopes": ["global", "monitor"]
    },
    "margins": {
      "type": "object", "x-order": ["a", "b"],
      "properties": { "a": { "type": "integer" }, "b": { "type": "integer" } },
      "default": { "a": 1, "b": 2 }, "title": "Margins", "x-scopes": ["global", "monitor"]
    },
    "rules": {
      "type": "array", "maxItems": 3, "x-ordered": true, "default": [], "title": "Rules",
      "items": { "type": "object", "properties": { "id": { "type": "string" } } }
    },
    "steps": {
      "type": "array", "maxItems": 3, "default": [], "title": "Steps",
      "items": {
        "type": "object", "x-order": ["on", "run"],
        "properties": {
          "on": { "type": "boolean" },
          "run": { "type": "string", "x-executes": true }
        }
      }
    },
    "command": { "type": "string", "x-executes": true, "default": "", "title": "Command" },
    "fixed": { "type": "integer", "readOnly": true, "default": 1, "title": "Fixed" },
    "newer": { "type": "integer", "default": 1, "title": "Newer", "x-since": "2.0.0" },
    "when": {
      "type": "boolean", "default": true, "title": "When", "x-scopes": ["global", "monitor"],
      "x-when": { "option": "size", "equals": 2 }
    }
  },
  "storage": { "bindings": {}, "migrations": [] }
})j";

json::Value parsed(std::string_view text)
{
    auto result = json::parse(text, json::schemaFileLimits);
    if (auto *value = std::get_if<json::Value>(&result)) {
        return std::move(*value);
    }
    qFatal("bad JSON in test: %s", std::string(text).c_str());
}

const Catalog &catalog()
{
    static const Catalog all = [] {
        auto read = parseCatalog(parsed(kSchema));
        auto *catalog = std::get_if<Catalog>(&read);
        if (catalog == nullptr) {
            qFatal("the test schema is not valid");
        }
        return std::move(*catalog);
    }();
    return all;
}

std::size_t indexOf(std::string_view id)
{
    const Option *option = catalog().find(id);
    if (option == nullptr) {
        qFatal("no such option in test");
    }
    return static_cast<std::size_t>(option - catalog().options.data());
}

// The id of the option, the monitor and the value.
using Saved = std::tuple<std::string_view, std::string, std::string_view>;

OptionValues valuesOf(const std::vector<Saved> &files, Version version = {.major = 1})
{
    std::vector<SavedValue> saved;
    saved.reserve(files.size());
    for (const auto &[id, monitor, value] : files) {
        saved.push_back({
            .option = indexOf(id),
            .monitor = monitor,
            .value = parsed(value),
        });
    }
    return {catalog(), version, std::move(saved)};
}

// Why an edit was refused, or "ok".
std::string outcome(const std::vector<Issue> &issues)
{
    std::string text;
    for (const Issue &issue : issues) {
        text += std::string(issueCodeName(issue.code)) + " " + issue.optionId;
        for (const ValuePathStep &step : issue.path) {
            const auto *key = std::get_if<std::string>(&step);
            text += '/' + (key != nullptr ? *key : std::to_string(std::get<std::size_t>(step)));
        }
    }
    return text.empty() ? "ok" : text;
}

std::string set(OptionValues &values, std::string_view id, std::string_view monitor,
                std::string_view value, ValuePath path = {})
{
    return outcome(values.edit(indexOf(id), monitor,
                               SetPart{.path = std::move(path), .value = parsed(value)}));
}

bool holds(const SharedValue &value, std::string_view expected)
{
    return expected.empty() ? value == nullptr : value != nullptr && *value == parsed(expected);
}

std::string joined(const std::vector<std::string> &names)
{
    std::string text;
    for (const std::string &name : names) {
        text += "[" + name + "]";
    }
    return text;
}

class TestOptionValues : public QObject
{
    Q_OBJECT

  private slots:
    void inheritance();
    void editsStartFromWhatApplies();
    void modified();
    void sameSpellingAsSaved();
    void unknownFields();
    void modifiedScopesAndOptions();
    void reset();
    void discard();
    void locks_data();
    void locks();
    void refusedEditsChangeNothing();
    void lockedValuesCannotBeReset();
    void commandsCannotBeReset();
    void conditions();
    void randomChanges();
};

void TestOptionValues::inheritance()
{
    OptionValues values = valuesOf({{"size", "", "3"}, {"size", "DP-1", "4"}, {"auto", "", "{}"}});
    const std::size_t size = indexOf("size");
    const auto applies = [&values](std::string_view id, std::string_view monitor,
                                   std::string_view value, ValueSource source) {
        const EffectiveValue effective = values.effective(indexOf(id), monitor);
        return holds(effective.value, value) && effective.source == source;
    };
    QVERIFY(applies("size", "", "3", ValueSource::Scope));
    QVERIFY(applies("size", "DP-1", "4", ValueSource::Scope));
    QVERIFY(applies("size", "DP-2", "3", ValueSource::Global));
    QVERIFY(applies("side", "", R"("Left")", ValueSource::Default));
    QVERIFY(applies("side", "DP-1", R"("Left")", ValueSource::Default));
    QVERIFY(applies("screen", "DP-1", "5", ValueSource::Default));
    QVERIFY(applies("auto", "DP-1", "{}", ValueSource::Global));
    values.revert(indexOf("auto"), "");
    QCOMPARE(outcome(values.reset(indexOf("auto"), "")), "ok");
    QVERIFY(applies("auto", "", "", ValueSource::Target));
    QVERIFY(applies("auto", "DP-1", "", ValueSource::Target));

    // A change counts before it is saved, for the monitors that inherit it too.
    QCOMPARE(set(values, "size", "", "7"), "ok");
    QVERIFY(applies("size", "DP-2", "7", ValueSource::Global));
    QVERIFY(applies("size", "DP-1", "4", ValueSource::Scope));
    QCOMPARE(joined(values.monitorsWithValue(size)), "[DP-1]");

    // An override that equals the inherited value is still one (§7).
    QCOMPARE(set(values, "size", "DP-2", "7"), "ok");
    QVERIFY(applies("size", "DP-2", "7", ValueSource::Scope));
    QCOMPARE(joined(values.monitorsWithValue(size)), "[DP-1][DP-2]");
    QCOMPARE(outcome(values.reset(size, "DP-1")), "ok");
    QVERIFY(applies("size", "DP-1", "7", ValueSource::Global));
    QCOMPARE(joined(values.monitorsWithValue(size)), "[DP-2]");
}

// Editing a part makes a value in the scope from what applies there.
void TestOptionValues::editsStartFromWhatApplies()
{
    OptionValues values = valuesOf({});
    const std::size_t margins = indexOf("margins");
    QCOMPARE(set(values, "margins", "DP-1", "9", {"a"}), "ok");
    QVERIFY(holds(values.value(margins, "DP-1"), R"({"a":9,"b":2})")); // the default
    QCOMPARE(set(values, "margins", "", "5", {"b"}), "ok");
    QVERIFY(holds(values.value(margins, ""), R"({"a":1,"b":5})"));
    QCOMPARE(set(values, "margins", "DP-2", "0", {"a"}), "ok");
    QVERIFY(holds(values.value(margins, "DP-2"), R"({"a":0,"b":5})")); // the global value
    QCOMPARE(set(values, "margins", "DP-1", "3", {"b"}), "ok");
    QVERIFY(holds(values.value(margins, "DP-1"), R"({"a":9,"b":3})")); // its own
    // What another scope has and the schema does not know is not copied.
    OptionValues unknown = valuesOf({{"margins", "", R"({"a":1,"b":2,"x":3})"}});
    QCOMPARE(set(unknown, "margins", "DP-1", "9", {"a"}), "ok");
    QVERIFY(holds(unknown.value(margins, "DP-1"), R"({"a":9,"b":2})"));
    QCOMPARE(set(unknown, "margins", "", "9", {"a"}), "ok");
    QVERIFY(holds(unknown.value(margins, ""), R"({"a":9,"b":2,"x":3})"));
    // The default is only an example here, so there is nothing to start from.
    QCOMPARE(set(values, "auto", "", "9", {"a"}), "BadPath auto/a");
    QVERIFY(holds(values.value(indexOf("auto"), ""), ""));
}

void TestOptionValues::modified()
{
    OptionValues values = valuesOf({{"size", "", "3"}});
    const std::size_t size = indexOf("size");
    QVERIFY(!values.isModified(size, ""));
    QCOMPARE(set(values, "size", "", "4"), "ok");
    QVERIFY(values.isModified(size, ""));
    QVERIFY(!values.isModified(size, "DP-1"));
    QVERIFY(holds(values.value(size, ""), "4"));
    QVERIFY(holds(values.saved(size, ""), "3"));

    // Back to what the file has: nothing to save.
    QCOMPARE(set(values, "size", "", "3"), "ok");
    QVERIFY(!values.isModified(size, ""));
    QCOMPARE(set(values, "size", "", "5"), "ok");
    values.revert(size, "");
    QVERIFY(!values.isModified(size, ""));
    QVERIFY(holds(values.value(size, ""), "3"));

    // The same for a value that the files do not set.
    QCOMPARE(set(values, "size", "DP-1", "3"), "ok");
    QVERIFY(values.isModified(size, "DP-1"));
    QVERIFY(holds(values.saved(size, "DP-1"), ""));
    values.revert(size, "DP-1");
    QVERIFY(!values.isModified(size, "DP-1"));
    QVERIFY(holds(values.value(size, "DP-1"), ""));
    QVERIFY(values.monitorsWithValue(size).empty());
}

// Another spelling of the saved value is no change, and the one in the file stays (§5.4). An
// invalid one can be corrected.
void TestOptionValues::sameSpellingAsSaved()
{
    OptionValues values = valuesOf({{"side", "", R"("LEFT")"}, {"tint", "", R"("#abcdef")"}});
    const std::size_t side = indexOf("side");
    QCOMPARE(set(values, "side", "", R"("Right")"), "ok");
    QCOMPARE(set(values, "side", "", R"("Left")"), "ok");
    QVERIFY(!values.isModified(side, ""));
    QVERIFY(holds(values.value(side, ""), R"("LEFT")"));

    const std::size_t tint = indexOf("tint");
    QCOMPARE(set(values, "tint", "", R"("#000000FF")"), "ok");
    QVERIFY(values.isModified(tint, ""));
    QCOMPARE(set(values, "tint", "", R"("#ABCDEFFF")"), "ok");
    QVERIFY(!values.isModified(tint, ""));
    QVERIFY(holds(values.value(tint, ""), R"("#abcdef")"));
}

// An item that is removed takes its unknown fields with it (§12, rule 3), also when the user adds
// one that looks the same.
void TestOptionValues::unknownFields()
{
    OptionValues values = valuesOf({{"rules", "", R"([{"id":"a","x":1}])"}});
    const std::size_t rules = indexOf("rules");
    QCOMPARE(set(values, "rules", "", R"("b")", {std::size_t{0}, "id"}), "ok");
    QVERIFY(holds(values.value(rules, ""), R"([{"id":"b","x":1}])"));
    QCOMPARE(set(values, "rules", "", R"("a")", {std::size_t{0}, "id"}), "ok");
    QVERIFY(!values.isModified(rules, ""));

    QCOMPARE(outcome(values.edit(rules, "", RemovePart{.path = {std::size_t{0}}})), "ok");
    QCOMPARE(outcome(values.edit(
                 rules, "", InsertItem{.list = {}, .index = 0, .value = parsed(R"({"id":"a"})")})),
             "ok");
    QVERIFY(values.isModified(rules, ""));
    QVERIFY(holds(values.value(rules, ""), R"([{"id":"a"}])"));
}

void TestOptionValues::modifiedScopesAndOptions()
{
    OptionValues values = valuesOf({{"size", "HDMI-A-1", "3"}, {"side", "", R"("Right")"}});
    const std::size_t size = indexOf("size");
    QVERIFY(values.modifiedScopes(size).empty());
    QVERIFY(values.modifiedOptions().empty());
    QCOMPARE(set(values, "size", "HDMI-A-1", "4"), "ok");
    QCOMPARE(set(values, "size", "DP-1", "4"), "ok");
    QCOMPARE(joined(values.modifiedScopes(size)), "[DP-1][HDMI-A-1]");
    QCOMPARE(set(values, "size", "", "4"), "ok");
    QCOMPARE(joined(values.modifiedScopes(size)), "[][DP-1][HDMI-A-1]");

    QCOMPARE(set(values, "tint", "", R"("#111111")"), "ok");
    QCOMPARE(set(values, "rules", "", "[{}]"), "ok");
    // In the order of the pages: `rules` and `size` are on the first one.
    QCOMPARE(values.modifiedOptions(),
             (std::vector<std::size_t>{indexOf("rules"), size, indexOf("tint")}));
}

void TestOptionValues::reset()
{
    OptionValues values = valuesOf({{"size", "", "3"}});
    const std::size_t size = indexOf("size");
    QVERIFY(values.canReset(size, ""));
    QVERIFY(!values.canReset(size, "DP-1"));
    QCOMPARE(outcome(values.reset(size, "")), "ok");
    QVERIFY(holds(values.value(size, ""), ""));
    QVERIFY(holds(values.saved(size, ""), "3"));
    QVERIFY(values.isModified(size, ""));
    QVERIFY(!values.canReset(size, ""));
    QVERIFY(values.isSaved(size));                   // until it is saved, the files have it
    QCOMPARE(outcome(values.reset(size, "")), "ok"); // nothing left to do
    QVERIFY(values.isModified(size, ""));
    values.revert(size, "");
    QVERIFY(holds(values.value(size, ""), "3"));

    // Setting it again is a change of the saved value, not of nothing.
    QCOMPARE(outcome(values.reset(size, "")), "ok");
    QCOMPARE(set(values, "size", "", "3"), "ok");
    QVERIFY(!values.isModified(size, ""));

    // A value that was never saved leaves nothing behind.
    QCOMPARE(set(values, "size", "DP-1", "4"), "ok");
    QVERIFY(values.canReset(size, "DP-1"));
    QCOMPARE(outcome(values.reset(size, "DP-1")), "ok");
    QVERIFY(!values.isModified(size, "DP-1"));
    QVERIFY(!values.isSaved(indexOf("side")));
    QCOMPARE(set(values, "side", "", R"("Right")"), "ok");
    QVERIFY(!values.isSaved(indexOf("side")));
}

void TestOptionValues::discard()
{
    OptionValues values = valuesOf({{"size", "", "3"}, {"size", "DP-1", "4"}});
    const std::size_t size = indexOf("size");
    QCOMPARE(set(values, "size", "", "5"), "ok");
    QCOMPARE(outcome(values.reset(size, "DP-1")), "ok");
    QCOMPARE(set(values, "size", "DP-2", "6"), "ok");
    QCOMPARE(set(values, "tint", "", R"("#111111")"), "ok");
    values.discard();
    QVERIFY(values.modifiedOptions().empty());
    QVERIFY(holds(values.value(size, ""), "3"));
    QVERIFY(holds(values.value(size, "DP-1"), "4"));
    QVERIFY(holds(values.value(size, "DP-2"), ""));
    QVERIFY(holds(values.value(indexOf("tint"), ""), ""));
    QCOMPARE(joined(values.monitorsWithValue(size)), "[DP-1]");
}

void TestOptionValues::locks_data()
{
    QTest::addColumn<std::string>("id");
    QTest::addColumn<std::string>("monitor");
    QTest::addColumn<std::string>("lock"); // empty for none
    const auto row = [](const char *name, const std::string &id, const std::string &monitor,
                        const std::string &lock) { QTest::newRow(name) << id << monitor << lock; };
    row("none", "size", "", "");
    row("none, a monitor", "size", "DP-1", "");
    row("global only", "side", "DP-1", "NotInScope");
    row("monitors only", "screen", "", "NotInScope");
    row("monitors only, a monitor", "screen", "DP-1", "");
    row("a command", "command", "", "Command");
    row("a command, also where it cannot be set", "command", "DP-1", "Command");
    row("read only", "fixed", "", "ReadOnly");
    row("read only, also where it cannot be set", "fixed", "DP-1", "ReadOnly");
    row("another version", "newer", "", "NotAvailable");
    row("a name that leaves the folder", "size", "..", "UnsupportedMonitor");
    row("a name with a path", "size", "a/b", "UnsupportedMonitor");
    row("a command inside", "steps", "", "");
}

void TestOptionValues::locks()
{
    QFETCH(const std::string, id);
    QFETCH(const std::string, monitor);
    QFETCH(const std::string, lock);
    OptionValues values = valuesOf({});
    const std::size_t option = indexOf(id);
    const std::optional<IssueCode> found = values.lockOf(option, monitor);
    QCOMPARE(found ? std::string(issueCodeName(*found)) : "", lock);
    if (lock.empty()) {
        return;
    }
    // Every change is refused for it, with a value that is fine otherwise.
    const std::string expected = lock + " " + id;
    const json::Value &fine = *annotations(catalog().options[option].value).defaultValue;
    QCOMPARE(outcome(values.edit(option, monitor, SetPart{.path = {}, .value = fine.clone()})),
             expected);
    QCOMPARE(outcome(values.reset(option, monitor)), expected);
    QVERIFY(!values.canReset(option, monitor));
    QVERIFY(values.modifiedOptions().empty());
}

void TestOptionValues::refusedEditsChangeNothing()
{
    OptionValues values = valuesOf({{"size", "", "3"}, {"rules", "", "[{}]"}});
    QCOMPARE(set(values, "size", "", "11"), "AboveMaximum size");
    QCOMPARE(set(values, "rules", "", "1", {std::size_t{0}, "id"}), "WrongType rules/0/id");
    QCOMPARE(set(values, "size", "DP-1", "-1"), "BelowMinimum size");
    QVERIFY(values.modifiedOptions().empty());
    QVERIFY(holds(values.value(indexOf("size"), ""), "3"));
    QVERIFY(holds(values.value(indexOf("size"), "DP-1"), ""));
}

// §13, rule 4: an option that holds a command cannot be reset, whatever its value sets.
void TestOptionValues::lockedValuesCannotBeReset()
{
    OptionValues values = valuesOf({{"fixed", "", "2"}, {"newer", "", "2"}, {"size", "", "2"}});
    QVERIFY(!values.canReset(indexOf("fixed"), ""));
    QCOMPARE(outcome(values.reset(indexOf("fixed"), "")), "ReadOnly fixed");
    QVERIFY(holds(values.value(indexOf("fixed"), ""), "2"));
    QVERIFY(!values.canReset(indexOf("newer"), ""));
    QVERIFY(values.canReset(indexOf("size"), ""));
}

void TestOptionValues::commandsCannotBeReset()
{
    for (const std::string_view saved : {R"([{"run":"x"}])", R"([{"on":true}])", "[]"}) {
        OptionValues values = valuesOf({{"steps", "", saved}});
        const std::size_t steps = indexOf("steps");
        QVERIFY(!values.canReset(steps, ""));
        QCOMPARE(outcome(values.reset(steps, "")), "CommandInside steps");
        QVERIFY(holds(values.value(steps, ""), saved));
        QVERIFY(values.modifiedOptions().empty());
    }
    // The field next to the command is free, and what the user did to it can be undone.
    OptionValues values = valuesOf({{"steps", "", R"([{"on":true,"run":"x"}])"}});
    const std::size_t steps = indexOf("steps");
    QCOMPARE(set(values, "steps", "", "false", {std::size_t{0}, "on"}), "ok");
    QVERIFY(holds(values.value(steps, ""), R"([{"on":false,"run":"x"}])"));
    QCOMPARE(set(values, "steps", "", R"("y")", {std::size_t{0}, "run"}), "Command steps/0/run");
    values.revert(steps, "");
    QVERIFY(holds(values.value(steps, ""), R"([{"on":true,"run":"x"}])"));
}

void TestOptionValues::conditions()
{
    OptionValues values = valuesOf({{"size", "DP-1", "2"}});
    const std::size_t when = indexOf("when");
    QVERIFY(values.hasEffect(indexOf("size"), "")); // it has no condition
    QVERIFY(!values.hasEffect(when, ""));
    QVERIFY(values.hasEffect(when, "DP-1"));
    QCOMPARE(set(values, "size", "", "2"), "ok");
    QVERIFY(values.hasEffect(when, ""));
    QVERIFY(values.hasEffect(when, "DP-2"));
}

// Random changes next to a plain model of them: one value for each option and scope.
void TestOptionValues::randomChanges()
{
    using Place = std::pair<std::size_t, std::string>;
    const std::vector<std::string> scopes{"", "DP-1", "DP-2"};
    const std::vector<std::size_t> options{indexOf("size"), indexOf("margins")};
    const std::map<std::size_t, std::vector<std::string>> choices{
        {options[0], {"1", "2", "3"}},
        {options[1], {R"({"a":1,"b":2})", R"({"b":2,"a":1})", R"({"a":3})"}},
    };
    constexpr std::uint32_t seed = 20261222; // the same run every time
    // NOLINTNEXTLINE(bugprone-random-generator-seed,cert-msc32-c,cert-msc51-cpp)
    std::mt19937 random(seed);
    const auto pick = [&random](const auto &from) -> const auto & {
        return from[std::uniform_int_distribution<std::size_t>(0, from.size() - 1)(random)];
    };
    const std::map<Place, std::string> saved{
        {{options[0], ""}, "1"},
        {{options[0], "DP-1"}, "2"},
        {{options[1], "DP-2"}, R"({"a":1,"b":2})"},
    };
    OptionValues values = valuesOf({
        {"size", "", "1"},
        {"size", "DP-1", "2"},
        {"margins", "DP-2", R"({"a":1,"b":2})"},
    });
    std::map<Place, std::string> model = saved;
    const auto textAt = [](const std::map<Place, std::string> &from, const Place &place) {
        const auto found = from.find(place);
        return found != from.end() ? found->second : std::string();
    };
    const auto same = [](const std::string &a, const std::string &b) {
        return a.empty() || b.empty() ? a == b : parsed(a) == parsed(b);
    };
    int modifiedSeen = 0;
    for (int step = 0; step < 5000; ++step) {
        const Place at{pick(options), pick(scopes)};
        const int action = std::uniform_int_distribution(0, 20)(random);
        if (action == 0) {
            values.discard();
            model = saved;
        } else if (action <= 4) {
            values.revert(at.first, at.second);
            model[at] = textAt(saved, at);
        } else if (action <= 8) {
            QCOMPARE(outcome(values.reset(at.first, at.second)), "ok");
            model[at] = "";
        } else {
            const std::string &value = pick(choices.at(at.first));
            QCOMPARE(outcome(values.edit(at.first, at.second,
                                         SetPart{.path = {}, .value = parsed(value)})),
                     "ok");
            model[at] = value;
        }
        for (const std::size_t option : options) {
            std::vector<std::string> modified;
            for (const std::string &scope : scopes) {
                const std::string now = textAt(model, {option, scope});
                const std::string before = textAt(saved, {option, scope});
                QVERIFY(holds(values.value(option, scope), now));
                QVERIFY(holds(values.saved(option, scope), before));
                QCOMPARE(values.isModified(option, scope), !same(now, before));
                if (!same(now, before)) {
                    modified.push_back(scope);
                }
            }
            QCOMPARE(values.modifiedScopes(option), modified);
            modifiedSeen += static_cast<int>(modified.size());
        }
    }
    QVERIFY(modifiedSeen > 5000);
}

} // namespace

QTEST_GUILESS_MAIN(TestOptionValues)
#include "tst_optionvalues.moc"
