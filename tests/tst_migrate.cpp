// Tests for finding and running the migrations of the user's files (core/migrate.h). No file is
// written: they compare trees.

#include "core/issue.h"
#include "core/json.h"
#include "core/migrate.h"
#include "core/schemabindings.h"
#include "core/schemaloader.h"
#include "core/schemasyntax.h"

#include <algorithm>
#include <cstddef>
#include <map>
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
        {.id = "secrets", .pathRoot = "secrets"},
        {
            .id = "extra_monitor",
            .scope = Scope::Monitor,
            .pathRoot = "extra_monitor",
            .monitorsIn = MonitorsIn::Files,
        },
        {
            .id = "main_keys",
            .scope = Scope::Monitor,
            .pathRoot = "main",
            .monitorsIn = MonitorsIn::Keys,
        },
    });
    if (!locations.has_value()) {
        qFatal("the test's locations are not valid");
    }
    return *locations;
}

SchemaFile parsedSchema(const std::string &text)
{
    auto result = parseSchemaFile(text, "test_shell", testLocations());
    auto *schema = std::get_if<SchemaFile>(&result);
    if (schema == nullptr) {
        const auto &error = std::get<FileError>(result);
        const auto *document = std::get_if<DocumentError>(&error);
        qFatal("the test's schema is not valid: %s",
               document != nullptr ? document->where.c_str() : "JSON");
    }
    return std::move(*schema);
}

// A schema with an option for each kind of value and these migrations. In the file main, `n` holds
// an integer `whole`, one from 0 to 100 `percent`, a number `half`, a boolean `flag`, a `list` of
// any of them or texts, and a list of colors `tints`, stored as #AARRGGBB. Next to it are an enum
// `style` and a command `run.command`.
SchemaFile schemaWith(std::string_view min, std::string_view max, std::string_view migrations)
{
    std::string text = R"j({
      "hyprconfigSchema": 1, "target": "test_shell", "title": "Test",
      "versions": { "min": "MIN", "max": MAX },
      "groups": [ { "id": "all", "title": "All", "sections": [
        { "id": "main", "options": ["whole", "percent", "half", "flag", "list", "tints", "style",
                                    "command"] }
      ] } ],
      "options": {
        "whole": { "type": "integer", "default": 1, "title": "Whole" },
        "percent": { "type": "integer", "minimum": 0, "maximum": 100, "default": 1,
                     "title": "Percent" },
        "half": { "type": "number", "default": 1, "title": "Half" },
        "flag": { "type": "boolean", "default": false, "title": "Flag" },
        "list": { "type": "array", "maxItems": 9, "default": [], "title": "List",
                  "items": { "x-anyType": ["number", "boolean", "string"] } },
        "tints": { "type": "array", "maxItems": 9, "default": [], "title": "Tints",
                   "items": { "type": "string", "format": "color" } },
        "style": { "type": "string", "enum": ["plain", "rounded"], "default": "plain",
                   "x-enumLabels": ["Plain", "Rounded"], "title": "Style" },
        "command": { "type": "string", "default": "", "title": "Run", "x-executes": true }
      },
      "storage": {
        "bindings": {
          "whole": { "global": { "location": "main", "path": ["n", "whole"] } },
          "percent": { "global": { "location": "main", "path": ["n", "percent"] } },
          "half": { "global": { "location": "main", "path": ["n", "half"] } },
          "flag": { "global": { "location": "main", "path": ["n", "flag"] } },
          "list": { "global": { "location": "main", "path": ["n", "list"] } },
          "tints": { "global": { "location": "main", "path": ["n", "tints"] },
                     "colorEncoding": "hex_argb" },
          "style": { "global": { "location": "main", "path": ["style"] } },
          "command": { "global": { "location": "main", "path": ["run", "command"] } }
        },
        "migrations": [MIGRATIONS]
      }
    })j";
    const auto put = [&text](std::string_view name, const std::string &value) {
        text.replace(text.find(name), name.size(), value);
    };
    put("MIN", std::string(min));
    put("MAX", max == "null" ? "null" : '"' + std::string(max) + '"');
    put("MIGRATIONS", std::string(migrations));
    return parsedSchema(text);
}

// A schema with one option called `key`, stored at that key of the file main, and these migrations.
SchemaFile schemaWithKey(const std::string &min, const std::string &max, const std::string &key,
                         const std::string &node, const std::string &migrations)
{
    const std::string name = '"' + key + '"';
    return parsedSchema(R"({ "hyprconfigSchema": 1, "target": "test_shell", "title": "Test",
        "versions": { "min": ")" +
                        min + R"(", "max": )" + (max == "null" ? max : '"' + max + '"') +
                        R"( }, "groups": [ { "id": "all", "title": "All", "sections": [
        { "id": "main", "options": [)" +
                        name + R"(] } ] } ], "options": { )" + name + R"(: { "title": "Key", )" +
                        node + R"( } }, "storage": { "bindings": { )" + name +
                        R"(: { "global": { "location": "main", "path": [)" + name +
                        R"(] } } }, "migrations": [)" + migrations + "] } }");
}

std::vector<SchemaFile> schemasWith(std::string_view migrations)
{
    std::vector<SchemaFile> schemas;
    schemas.push_back(schemaWith("1.0.0", "null", migrations));
    return schemas;
}

json::Value parsed(std::string_view text)
{
    auto result = json::parse(text, json::schemaFileLimits);
    auto *value = std::get_if<json::Value>(&result);
    if (value == nullptr) {
        qFatal("the test's JSON is not valid: %s", std::string(text).c_str());
    }
    return std::move(*value);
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
    case json::Kind::Integer:
        return std::to_string(value.integer().value_or(0));
    case json::Kind::Number:
        return QString::number(value.number()).toStdString();
    }
    return {};
}

// A file of the path root `name`, or of a monitor: "main_monitor/DP-1".
FileTree file(const std::string &name, std::string_view text)
{
    const std::size_t slash = name.find('/');
    return {
        .pathRoot = name.substr(0, slash),
        .monitor = slash != std::string::npos ? name.substr(slash + 1) : "",
        .tree = parsed(text),
    };
}

std::vector<FileTree> oneFile(std::string_view text)
{
    std::vector<FileTree> files;
    files.push_back(file("main", text));
    return files;
}

// Not written where they are used: moc cannot read every raw string with a `#` in it.
constexpr std::string_view kSolidTint = R"({"look":{"tint":"#FF112233"}})";
constexpr std::string_view kClearTint = R"({"look":{"tint":"#80112233"}})";
constexpr std::string_view kSolidTints = R"({"tints":[5,"#FF112233"]})";
constexpr std::string_view kClearTints = R"({"tints":[5,"#80112233"]})";

constexpr Version kNewest{.major = 9, .minor = 0, .patch = 0};

// "size 0,2 | mode! 0": the ids, the files, and `!` for a conflict.
std::string found(const std::vector<SchemaFile> &schemas, const std::vector<FileTree> &files,
                  Version installed = kNewest)
{
    std::string text;
    for (const FoundMigration &one : findMigrations(schemas, testLocations(), installed, files)) {
        text += text.empty() ? "" : " | ";
        text += schemas[one.schema].migrations[one.migration].id;
        text += one.conflicts.empty() ? "" : "!";
        for (const std::size_t index : one.files) {
            text += index == one.files.front() ? " " : ",";
            text += std::to_string(index);
        }
    }
    return text;
}

// The files that changed, or the error: "main {a:1} | secrets {b:2}".
std::string applied(const std::vector<SchemaFile> &schemas, const std::vector<FileTree> &files,
                    const std::vector<ChosenMigration> &chosen)
{
    const auto result = applyMigrations(schemas, testLocations(), kNewest, files, chosen);
    if (const auto *error = std::get_if<IssueCode>(&result)) {
        return std::string(issueCodeName(*error));
    }
    std::string text;
    for (const FileTree &one : std::get<std::vector<FileTree>>(result)) {
        text += text.empty() ? "" : " | ";
        text += one.pathRoot;
        text += one.monitor.empty() ? "" : "/" + one.monitor;
        text += ' ' + dump(one.tree);
    }
    return text;
}

// Every migration that is found, with `choice`.
std::string all(const std::vector<SchemaFile> &schemas, const std::vector<FileTree> &files,
                MigrationChoice choice = MigrationChoice::Apply)
{
    std::vector<ChosenMigration> chosen;
    const auto count = findMigrations(schemas, testLocations(), kNewest, files).size();
    chosen.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        chosen.push_back({.found = i, .choice = choice});
    }
    return applied(schemas, files, chosen);
}

// A migration from `n.old` of the file main to `to`, with `more` at the end of it.
std::string rename(const std::string &to, const std::string &more = {})
{
    return R"({ "id": "moved", "in": "1.1.0", "op": "rename",
                "from": { "location": "main", "path": ["n", "old"] },
                "to": { "location": "main", "path": )" +
           to + " }" + more + " }";
}

// A migration of the file main, with everything after its `op`.
std::string migration(const std::string &id, const std::string &in, const std::string &op,
                      const std::string &rest)
{
    return R"({ "id": ")" + id + R"(", "in": ")" + in + R"(", "op": ")" + op + R"(", )" + rest +
           " }";
}

// A place in the file main, as in `at("from", R"(["a"])")`.
std::string at(const std::string &name, const std::string &path)
{
    return '"' + name + '"' + R"(: { "location": "main", "path": )" + path + " }";
}

std::string removal(const std::string &in, const std::string &path)
{
    return migration("gone", in, "remove", at("at", path));
}

std::string move(const std::string &id, const std::string &in, const std::string &from,
                 const std::string &to)
{
    return migration(id, in, "rename", at("from", from) + ", " + at("to", to));
}

// A migration that moves the key `from` of the file main to `to`.
std::string step(const std::string &id, const std::string &in, const std::string &from,
                 const std::string &to)
{
    return R"({ "id": ")" + id + R"(", "in": ")" + in + R"(", "op": "rename",
                "from": { "location": "main", "path": [")" +
           from + R"("] }, "to": { "location": "main", "path": [")" + to + R"("] } })";
}

class MigrateTest : public QObject
{
    Q_OBJECT

  private slots:
    void aRenameMovesTheValue();
    void aRenameCanLeadToAnotherFile();
    void eachMonitorKeepsItsOwn();
    void aConflictNeedsAChoice();
    void removeOnlyWhenChosen();
    void renamesValues();
    void converters_data();
    void converters();
    void aNumberDoesNotBecomeZero();
    void onlyUpToTheInstalledVersion();
    void runsInTheOrderOfTheVersions();
    void oneThatMakesAConflictLosesNothing();
    void aChoiceIsForTheFilesThatNeedIt();
    void aChoiceIsAboutTheValuesShown();
    void theSameIdInTwoFiles();
    void neverReplacesWhatIsInTheWay();
    void refusesWrongChoices();
    void runningTwiceChangesNothing();
    void migrationsThatUndoEachOther();
    void aKeyInUseStays();
    void aKeyWithOptionsInsideStays();
    void aColorIsReadAsItIsStored();
    void aPartOfAnOptionStays();
    void aKeyWithMonitorsInsideStays();
    void aDeprecatedKeyIsNotInUse();
    void theCommandsThatAreDeleted();
    void theCommandOfAMonitorIsDeleted();
    void aValueWithAGoodPartIsInUse();
    void aKeyThatAnotherOneNeedsWaits();
    void onlyWhatAnotherOneNeedsWaits();
    void waitsForOneThatIsNewlyPossible();
};

void MigrateTest::aRenameMovesTheValue()
{
    const auto schemas = schemasWith(rename(R"(["n", "half"])"));
    const auto files = oneFile(R"({"x":1,"n":{"y":[2],"old":"any"},"z":3})");
    QCOMPARE(found(schemas, files), "moved 0");
    QCOMPARE(all(schemas, files), "main {x:1,n:{y:[2],half:'any'},z:3}");
    // Nothing to move.
    for (const char *text : {
             "{}",
             R"({"n":{}})",
             R"({"n":5})",
             R"({"old":1})",
         }) {
        QCOMPARE(found(schemas, oneFile(text)), "");
    }
    // The object that is left empty stays.
    const auto away = schemasWith(rename(R"(["new"])"));
    QCOMPARE(all(away, oneFile(R"({"n":{"old":1}})")), "main {n:{},new:1}");
}

void MigrateTest::aRenameCanLeadToAnotherFile()
{
    const auto schemas = schemasWith(R"({ "id": "moved", "in": "1.1.0", "op": "rename",
        "from": { "location": "main", "path": ["token"] },
        "to": { "location": "secrets", "path": ["a", "token"] } })");
    QCOMPARE(all(schemas, oneFile(R"({"token":"t"})")), "main {} | secrets {a:{token:'t'}}");
    auto files = oneFile(R"({"token":"t"})");
    files.push_back(file("secrets", R"({"b":1})"));
    QCOMPARE(all(schemas, files), "main {} | secrets {b:1,a:{token:'t'}}");
}

void MigrateTest::eachMonitorKeepsItsOwn()
{
    const auto schemas = schemasWith(R"({ "id": "moved", "in": "1.1.0", "op": "rename",
        "from": { "location": "main_monitor", "path": ["old"] },
        "to": { "location": "extra_monitor", "path": ["new"] } })");
    std::vector<FileTree> files;
    files.push_back(file("main", R"({"old":0})")); // another location
    files.push_back(file("main_monitor/DP-1", R"({"old":1})"));
    files.push_back(file("main_monitor/DP-2", R"({"x":1})"));
    files.push_back(file("main_monitor/DP-3", R"({"old":3})"));
    files.push_back(file("extra_monitor/DP-3", R"({"new":4})"));
    QCOMPARE(found(schemas, files), "moved! 1,3");
    QCOMPARE(all(schemas, files, MigrationChoice::UseOld),
             "main_monitor/DP-1 {} | main_monitor/DP-3 {} | extra_monitor/DP-3 {new:3} | "
             "extra_monitor/DP-1 {new:1}");
    QCOMPARE(all(schemas, files, MigrationChoice::KeepNew),
             "main_monitor/DP-1 {} | main_monitor/DP-3 {} | extra_monitor/DP-1 {new:1}");
}

void MigrateTest::aConflictNeedsAChoice()
{
    const auto schemas = schemasWith(
        rename(R"(["n", "whole"])", R"(, "convert": { "name": "scale", "factor": 10 })"));
    const auto files = oneFile(R"({"n":{"old":2,"whole":null}})");
    QCOMPARE(found(schemas, files), "moved! 0");
    QCOMPARE(all(schemas, files, MigrationChoice::KeepNew), "main {n:{whole:null}}");
    QCOMPARE(all(schemas, files, MigrationChoice::UseOld), "main {n:{whole:20}}");
    QCOMPARE(applied(schemas, files, {}), "");
}

void MigrateTest::removeOnlyWhenChosen()
{
    const auto schemas = schemasWith(R"(
        { "id": "gone", "in": "1.1.0", "op": "remove",
          "at": { "location": "main", "path": ["n", "gone"] } },
        { "id": "old_gone", "in": "1.1.0", "op": "remove",
          "at": { "location": "main", "path": ["run", "old"] } })");
    const auto files = oneFile(R"({"n":{"gone":{"a":1},"b":2},"run":{"old":"ls"}})");
    QCOMPARE(found(schemas, files), "gone 0 | old_gone 0");
    QCOMPARE(applied(schemas, files, {{.found = 0}}), "main {n:{b:2},run:{old:'ls'}}");
    QCOMPARE(applied(schemas, files, {{.found = 1}}), "main {n:{gone:{a:1},b:2},run:{}}");
}

void MigrateTest::renamesValues()
{
    const auto schemas = schemasWith(R"({ "id": "names", "in": "1.1.0", "op": "rename_value",
        "at": { "location": "main", "path": ["style"] },
        "values": { "flat": "plain", "round": "rounded" } })");
    QCOMPARE(all(schemas, oneFile(R"({"style":"round"})")), "main {style:'rounded'}");
    for (const char *text : {
             R"({"style":"rounded"})",
             R"({"style":"Round"})",
             R"({"style":1})",
             R"({"style":["round"]})",
             "{}",
         }) {
        QCOMPARE(found(schemas, oneFile(text)), "");
    }
}

void MigrateTest::converters_data()
{
    QTest::addColumn<QString>("converter");
    QTest::addColumn<QString>("to");
    QTest::addColumn<QString>("before");
    QTest::addColumn<QString>("after"); // empty when it does not apply
    const auto row = [](const char *converter, const char *to, const char *before,
                        const char *after) {
        QTest::addRow("%s %s, %s", converter, to, before) << converter << to << before << after;
    };
    row("bool_to_int", "whole", "true", "1");
    row("bool_to_int", "whole", "false", "0");
    row("bool_to_int", "whole", "1", "");
    row("bool_to_int", "whole", "\"true\"", "");
    row("int_to_bool", "flag", "0", "false");
    row("int_to_bool", "flag", "-3", "true");
    row("int_to_bool", "flag", "2.0", "true");
    row("int_to_bool", "flag", "0.5", "");
    row("int_to_bool", "flag", "true", "");
    row("int_to_bool", "flag", "null", "");
    row("wrap_in_list", "list", "\"x\"", "['x']");
    row("wrap_in_list", "list", "false", "[false]");
    row("wrap_in_list", "list", "2.5", "[2.5]");
    row("wrap_in_list", "list", "[1]", "");
    row("wrap_in_list", "list", "{}", "");
    row("wrap_in_list", "list", "null", "");
    row("scale", "whole", "2", "3");
    row("scale", "whole", "3", "5"); // 4.5, rounded
    row("scale", "whole", "-3", "-5");
    row("scale", "half", "3", "4.5");
    row("scale", "half", "2", "3");
    row("scale", "half", "\"2\"", "");
    row("scale", "half", "true", "");
    row("scale", "half", "1.7e308", ""); // past a double
    row("scale", "whole", "9007199254740991", "");
    // The result has to be valid for the option.
    row("bool_to_int", "flag", "true", "");
    row("int_to_bool", "whole", "1", "");
    row("wrap_in_list", "half", "2.5", "");
    row("scale", "flag", "2", "");
    row("scale", "percent", "60", "90");
    row("scale", "percent", "70", "");
    row("scale", "percent", "-1", "");
    row("wrap_in_list", "tints", "\"#80FF0000\"", "['#80FF0000']");
    row("wrap_in_list", "tints", "\"red\"", "");
}

void MigrateTest::converters()
{
    QFETCH(const QString, converter);
    QFETCH(const QString, to);
    QFETCH(const QString, before);
    QFETCH(const QString, after);
    const std::string name = converter.toStdString();
    const std::string convert = R"(, "convert": { "name": ")" + name + '"' +
                                (name == "scale" ? R"(, "factor": 1.5)" : "") + " }";
    const auto files = oneFile(R"({"n":{"old":)" + before.toStdString() + "}}");

    const auto schemas = schemasWith(rename(R"(["n", ")" + to.toStdString() + R"("])", convert));
    QCOMPARE(QString::fromStdString(all(schemas, files)),
             after.isEmpty() ? QString() : "main {n:{" + to + ":" + after + "}}");
    if (name == "scale") {
        return; // only in a rename
    }
    const auto inPlace = schemasWith(R"({ "id": "type", "in": "1.1.0", "op": "retype",
        "at": { "location": "main", "path": ["n", ")" +
                                     to.toStdString() + R"("] })" + convert + " }");
    const QString same = R"({"n":{")" + to + R"(":)" + before + "}}";
    QCOMPARE(QString::fromStdString(all(inPlace, oneFile(same.toStdString()))),
             after.isEmpty() ? QString() : "main {n:{" + to + ":" + after + "}}");
}

void MigrateTest::aNumberDoesNotBecomeZero()
{
    const auto to = [](const std::string &key) {
        return schemasWith(rename(R"(["n", ")" + key + R"("])",
                                  R"(, "convert": { "name": "scale", "factor": 1e-200 })"));
    };
    const auto files = oneFile(R"({"n":{"old":1e-200}})");
    QCOMPARE(all(to("half"), files), "");
    QCOMPARE(all(to("half"), oneFile(R"({"n":{"old":1e-110}})")), ""); // too few digits left
    QCOMPARE(all(to("whole"), files), "main {n:{whole:0}}");           // rounded, as any other
    QCOMPARE(all(to("half"), oneFile(R"({"n":{"old":0}})")), "main {n:{half:0}}");
}

void MigrateTest::onlyUpToTheInstalledVersion()
{
    const auto schemas = schemasWith(rename(R"(["n", "half"])"));
    const auto files = oneFile(R"({"n":{"old":1}})");
    QCOMPARE(found(schemas, files, {.major = 1, .minor = 0, .patch = 9}), "");
    QCOMPARE(found(schemas, files, {.major = 1, .minor = 1, .patch = 0}), "moved 0");
}

// a to b in one version and b to c in the next, in two schema files.
void MigrateTest::runsInTheOrderOfTheVersions()
{
    std::vector<SchemaFile> schemas;
    // The later one comes first, in the files and in each file.
    schemas.push_back(schemaWith("2.0.0", "null", step("second", "2.0.0", "b", "c")));
    schemas.push_back(
        schemaWith("1.0.0", "2.0.0",
                   step("other", "1.2.0", "x", "y") + "," + step("first", "1.1.0", "a", "b")));
    QCOMPARE(found(schemas, oneFile(R"({"a":1,"x":2})")), "first 0 | other 0");
    // Only the first applies now. The second comes up once it has run.
    QCOMPARE(all(schemas, oneFile(R"({"a":1})")), "main {b:1}");
    QCOMPARE(all(schemas, oneFile(R"({"b":1})")), "main {c:1}");
    // Both, whatever the order of the choices: the old b goes, then the a that is now b moves on.
    QCOMPARE(applied(schemas, oneFile(R"({"a":1,"b":2})"),
                     {{.found = 1}, {.found = 0, .choice = MigrationChoice::UseOld}}),
             "main {c:1}");
    QCOMPARE(applied(schemas, oneFile(R"({"a":1,"b":2})"),
                     {{.found = 0, .choice = MigrationChoice::KeepNew}, {.found = 1}}),
             "main {c:2}");
}

// Two old keys that lead to the same new one: the second would replace the first.
void MigrateTest::oneThatMakesAConflictLosesNothing()
{
    const auto schemas =
        schemasWith(step("one", "1.1.0", "a", "c") + "," + step("two", "1.1.0", "b", "c"));
    const auto files = oneFile(R"({"a":1,"b":2})");
    QCOMPARE(found(schemas, files), "one 0 | two 0");
    QCOMPARE(all(schemas, files), "main {b:2,c:1}");
    QCOMPARE(found(schemas, oneFile(R"({"b":2,"c":1})")), "two! 0");
}

// Both migrations lead to the same key. DP-2 needs a choice for the second one. DP-1 did not when
// the user was asked: the first one makes its conflict.
void MigrateTest::aChoiceIsForTheFilesThatNeedIt()
{
    const auto to = [](const std::string &id, const std::string &from) {
        return R"({ "id": ")" + id + R"(", "in": "1.1.0", "op": "rename",
            "from": { "location": "main_monitor", "path": [")" +
               from + R"("] }, "to": { "location": "main_monitor", "path": ["c"] } })";
    };
    const auto schemas = schemasWith(to("one", "a") + "," + to("two", "b"));
    std::vector<FileTree> files;
    files.push_back(file("main_monitor/DP-1", R"({"a":1,"b":2})"));
    files.push_back(file("main_monitor/DP-2", R"({"b":3,"c":4})"));
    QCOMPARE(found(schemas, files), "one 0 | two! 0,1");
    const auto with = [&schemas, &files](MigrationChoice choice) {
        return applied(schemas, files, {{.found = 0}, {.found = 1, .choice = choice}});
    };
    QCOMPARE(with(MigrationChoice::UseOld),
             "main_monitor/DP-1 {b:2,c:1} | main_monitor/DP-2 {c:3}");
    QCOMPARE(with(MigrationChoice::KeepNew),
             "main_monitor/DP-1 {b:2,c:1} | main_monitor/DP-2 {c:4}");
    // Without the first one, there is nothing in the way in DP-1.
    QCOMPARE(applied(schemas, files, {{.found = 1, .choice = MigrationChoice::KeepNew}}),
             "main_monitor/DP-1 {a:1,c:2} | main_monitor/DP-2 {c:4}");
}

// Each choice is right on its own, and the first one changes what the second was about.
void MigrateTest::aChoiceIsAboutTheValuesShown()
{
    using enum MigrationChoice;
    const auto both = [](const std::vector<SchemaFile> &schemas, std::string_view text,
                         MigrationChoice first, MigrationChoice second) {
        return applied(schemas, oneFile(text),
                       {{.found = 0, .choice = first}, {.found = 1, .choice = second}});
    };
    // Two old keys for a new one that has a value.
    const auto same =
        schemasWith(step("one", "1.1.0", "a", "c") + "," + step("two", "1.1.0", "b", "c"));
    const char *three = R"({"a":1,"b":2,"c":3})";
    QCOMPARE(found(same, oneFile(three)), "one! 0 | two! 0");
    QCOMPARE(both(same, three, UseOld, UseOld), "main {b:2,c:1}");
    QCOMPARE(both(same, three, UseOld, KeepNew), "main {b:2,c:1}");
    QCOMPARE(both(same, three, KeepNew, UseOld), "main {c:2}");
    QCOMPARE(both(same, three, KeepNew, KeepNew), "main {c:3}");
    // The new value is the same as before: nothing to ask again.
    QCOMPARE(both(same, R"({"a":3,"b":2,"c":3})", UseOld, UseOld), "main {c:2}");

    // A new key that is the old one of the next migration.
    const auto chain =
        schemasWith(step("one", "1.1.0", "a", "b") + "," + step("two", "1.2.0", "b", "c"));
    QCOMPARE(found(chain, oneFile(three)), "one! 0 | two! 0");
    QCOMPARE(both(chain, three, UseOld, UseOld), "main {b:1,c:3}");
    QCOMPARE(both(chain, three, KeepNew, UseOld), "main {c:2}");

    // The key that goes away gets another value first.
    const auto gone = schemasWith(step("one", "1.1.0", "a", "b") + R"(, { "id": "gone",
        "in": "1.2.0", "op": "remove", "at": { "location": "main", "path": ["b"] } })");
    QCOMPARE(both(gone, R"({"a":1,"b":2})", UseOld, Apply), "main {b:1}");
    QCOMPARE(both(gone, R"({"a":1,"b":2})", KeepNew, Apply), "main {}");
}

void MigrateTest::theSameIdInTwoFiles()
{
    std::vector<SchemaFile> schemas;
    schemas.push_back(schemaWith("1.0.0", "2.0.0", rename(R"(["n", "half"])")));
    schemas.push_back(schemaWith("2.0.0", "null", rename(R"(["n", "half"])")));
    const auto files = oneFile(R"({"n":{"old":1}})");
    QCOMPARE(found(schemas, files), "moved 0");
    QCOMPARE(all(schemas, files), "main {n:{half:1}}");
}

void MigrateTest::neverReplacesWhatIsInTheWay()
{
    const auto schemas = schemasWith(rename(R"(["new", "key"])"));
    for (const char *text : {
             R"({"n":{"old":1},"new":5})",
             R"({"n":{"old":1},"new":null})",
             R"({"n":{"old":1},"new":[]})",
         }) {
        QCOMPARE(found(schemas, oneFile(text)), "");
    }
    QCOMPARE(all(schemas, oneFile(R"({"n":{"old":1},"new":{"a":2}})")),
             "main {n:{},new:{a:2,key:1}}");
}

void MigrateTest::refusesWrongChoices()
{
    using enum MigrationChoice;
    const auto schemas = schemasWith(rename(R"(["n", "half"])"));
    const auto files = oneFile(R"({"n":{"old":1}})");
    const auto conflict = oneFile(R"({"n":{"old":1,"half":2}})");
    QCOMPARE(applied(schemas, files, {{.found = 1}}), "NoSuchMigration");
    QCOMPARE(applied(schemas, oneFile("{}"), {{.found = 0}}), "NoSuchMigration");
    QCOMPARE(applied(schemas, files, {{.found = 0, .choice = KeepNew}}), "BadChoice");
    QCOMPARE(applied(schemas, files, {{.found = 0, .choice = UseOld}}), "BadChoice");
    QCOMPARE(applied(schemas, conflict, {{.found = 0, .choice = Apply}}), "BadChoice");
    QCOMPARE(applied(schemas, files, {{.found = 0}, {.found = 0}}), "BadChoice");
    QCOMPARE(applied(schemas, files, {}), "");
}

void MigrateTest::runningTwiceChangesNothing()
{
    const auto schemas = schemasWith(
        rename(R"(["n", "whole"])", R"(, "convert": { "name": "scale", "factor": 1000 })") + R"(,
        { "id": "type", "in": "1.2.0", "op": "retype", "convert": { "name": "wrap_in_list" },
          "at": { "location": "main", "path": ["n", "list"] } },
        { "id": "names", "in": "1.3.0", "op": "rename_value", "values": { "flat": "plain" },
          "at": { "location": "main", "path": ["style"] } },
        { "id": "gone", "in": "1.4.0", "op": "remove",
          "at": { "location": "main", "path": ["gone"] } })");
    const auto files = oneFile(R"({"n":{"old":2,"list":"x"},"style":"flat","gone":1,"keep":[]})");
    QCOMPARE(found(schemas, files), "moved 0 | type 0 | names 0 | gone 0");
    QCOMPARE(all(schemas, files), "main {n:{list:['x'],whole:2000},style:'plain',keep:[]}");
    QCOMPARE(found(schemas, oneFile(R"({"n":{"whole":2000,"list":["x"]},"style":"plain"})")), "");
}

constexpr const char *kInteger = R"("type": "integer", "default": 1)";
constexpr Version kOneOne{.major = 1, .minor = 1, .patch = 0};
constexpr Version kOneTwo{.major = 1, .minor = 2, .patch = 0};

// The key is `a`, then `b` in 1.1, then `a` again from 1.2 on.
void MigrateTest::migrationsThatUndoEachOther()
{
    std::vector<SchemaFile> schemas;
    schemas.push_back(schemaWithKey("1.0.0", "1.1.0", "a", kInteger, ""));
    schemas.push_back(
        schemaWithKey("1.1.0", "1.2.0", "b", kInteger, step("there", "1.1.0", "a", "b")));
    schemas.push_back(
        schemaWithKey("1.2.0", "2.0.0", "a", kInteger, step("back", "1.2.0", "b", "a")));

    QCOMPARE(found(schemas, oneFile(R"({"a":1})"), kOneOne), "there 0");
    QCOMPARE(found(schemas, oneFile(R"({"b":1})"), kOneOne), "");
    for (const Version installed : {kOneTwo, kNewest}) { // newer than every schema: the last one
        QCOMPARE(found(schemas, oneFile(R"({"a":1})"), installed), "");
        QCOMPARE(found(schemas, oneFile(R"({"b":1})"), installed), "back 0");
        QCOMPARE(found(schemas, oneFile(R"({"a":1,"b":2})"), installed), "back! 0");
    }
    QCOMPARE(all(schemas, oneFile(R"({"b":1})")), "main {a:1}");
    // No longer what this version takes, so it is the old `a`.
    QCOMPARE(found(schemas, oneFile(R"({"a":"x"})"), kOneTwo), "there 0");
}

void MigrateTest::aKeyInUseStays()
{
    const auto one = [](const std::string &node, const std::string &migration) {
        std::vector<SchemaFile> schemas;
        schemas.push_back(schemaWithKey("1.0.0", "null", "a", node, migration));
        return schemas;
    };
    const std::string at = R"("at": { "location": "main", "path": ["a"] } })";

    // Gone in 1.1, and back in 1.2.
    const std::string gone = R"({ "id": "gone", "in": "1.1.0", "op": "remove", )" + at;
    const auto back = one(std::string(kInteger) + R"(, "x-since": "1.2.0")", gone);
    QCOMPARE(found(back, oneFile(R"({"a":1})"), kOneOne), "gone 0");
    QCOMPARE(found(back, oneFile(R"({"a":1})"), kOneTwo), "");
    QCOMPARE(found(back, oneFile(R"({"a":"x"})"), kOneTwo), "gone 0");

    // In the version that reads the key for the last time, and in the next one.
    const auto until = one(std::string(kInteger) + R"(, "x-until": "1.2.0")", gone);
    QCOMPARE(found(until, oneFile(R"({"a":1})"), kOneOne), "");
    QCOMPARE(found(until, oneFile(R"({"a":1})"), kOneTwo), "gone 0");

    // The option takes the old form too.
    const auto either =
        one(R"("x-anyType": ["boolean", "integer"], "default": 1)",
            R"({ "id": "type", "in": "1.1.0", "op": "retype", "convert": { "name": "bool_to_int" },
                 )" +
                at);
    QCOMPARE(found(either, oneFile(R"({"a":true})")), "");
    const auto names =
        one(R"("type": "string", "enum": ["flat", "plain"], "x-enumLabels": ["Flat", "Plain"],
               "default": "plain")",
            R"({ "id": "names", "in": "1.1.0", "op": "rename_value",
                 "values": { "flat": "plain", "round": "plain" }, )" +
                at);
    QCOMPARE(found(names, oneFile(R"({"a":"flat"})")), "");
    // A command that this version still runs.
    const auto command = one(R"("type": "string", "x-executes": true, "default": "")", gone);
    QCOMPARE(found(command, oneFile(R"({"a":"ls"})")), "");
    QCOMPARE(found(names, oneFile(R"({"a":"round"})")), "names 0");
}

// The key was a switch, and is now a table with options.
void MigrateTest::aKeyWithOptionsInsideStays()
{
    const auto gone = [](const std::string &key) {
        return schemasWith(R"({ "id": "gone", "in": "1.1.0", "op": "remove",
                                "at": { "location": "main", "path": [")" +
                           key + R"("] } })");
    };
    const auto table = gone("n");
    QCOMPARE(found(table, oneFile(R"({"n":true})")), "gone 0");
    QCOMPARE(all(table, oneFile(R"({"n":true})")), "main {}");
    QCOMPARE(found(table, oneFile(R"({"n":{"whole":5}})")), "");
    QCOMPARE(found(table, oneFile(R"({"n":{"old":1,"percent":500,"flag":true}})")), "");
    QCOMPARE(found(table, oneFile(R"({"n":{"tints":["#80112233"]}})")), "");

    // Nothing in it is of the installed version.
    QCOMPARE(found(table, oneFile(R"({"n":{}})")), "gone 0");
    QCOMPARE(found(table, oneFile(R"({"n":{"old":1}})")), "gone 0");
    QCOMPARE(found(table, oneFile(R"({"n":{"percent":500}})")), "gone 0");

    // Each file by itself.
    std::vector<FileTree> files = oneFile(R"({"n":true})");
    files.push_back(file("main", R"({"n":{"whole":5}})"));
    QCOMPARE(found(table, files), "gone 0");

    // The same key in another file is another key.
    const auto other = schemasWith(R"({ "id": "gone", "in": "1.1.0", "op": "remove",
                                        "at": { "location": "secrets", "path": ["n"] } })");
    std::vector<FileTree> secrets;
    secrets.push_back(file("secrets", R"({"n":{"whole":5}})"));
    QCOMPARE(found(other, secrets), "gone 0");

    // Moving the table would take its options away too.
    const auto moved = schemasWith(step("moved", "1.1.0", "n", "m"));
    QCOMPARE(found(moved, oneFile(R"({"n":{"whole":5}})")), "");
    QCOMPARE(all(moved, oneFile(R"({"n":{"whole":"x"}})")), "main {m:{whole:'x'}}");

    // A command that this version still runs.
    QCOMPARE(found(gone("run"), oneFile(R"({"run":{"command":"ls"}})")), "");
    QCOMPARE(found(gone("run"), oneFile(R"({"run":"ls"})")), "gone 0");
}

// #AARRGGBB in the file. Read as #RRGGBBAA, it would have an alpha, which the option doesn't allow.
void MigrateTest::aColorIsReadAsItIsStored()
{
    std::vector<SchemaFile> schemas;
    schemas.push_back(parsedSchema(R"j({ "hyprconfigSchema": 1, "target": "test_shell",
        "title": "Test", "versions": { "min": "1.0.0", "max": null },
        "groups": [ { "id": "all", "title": "All", "sections": [
          { "id": "main", "options": ["tint"] } ] } ],
        "options": { "tint": { "type": "string", "format": "color", "x-alpha": false,
                               "default": "#000000", "title": "Tint" } },
        "storage": {
          "bindings": { "tint": {
            "global": { "location": "main", "path": ["look", "tint"] },
            "colorEncoding": "hex_argb" } },
          "migrations": [ { "id": "gone", "in": "1.1.0", "op": "remove",
                            "at": { "location": "main", "path": ["look"] } } ]
        } })j"));
    QCOMPARE(found(schemas, oneFile(kSolidTint)), "");
    QCOMPARE(found(schemas, oneFile(kClearTint)), "gone 0");

    // Also in a list with a bad item.
    std::vector<SchemaFile> list;
    list.push_back(parsedSchema(R"j({ "hyprconfigSchema": 1, "target": "test_shell",
        "title": "Test", "versions": { "min": "1.0.0", "max": null },
        "groups": [ { "id": "all", "title": "All", "sections": [
          { "id": "main", "options": ["tints"] } ] } ],
        "options": { "tints": { "type": "array", "maxItems": 9, "default": [], "title": "Tints",
          "items": { "type": "string", "format": "color", "x-alpha": false } } },
        "storage": {
          "bindings": { "tints": {
            "global": { "location": "main", "path": ["tints"] },
            "colorEncoding": "hex_argb" } },
          "migrations": [ { "id": "gone", "in": "1.1.0", "op": "remove",
                            "at": { "location": "main", "path": ["tints"] } } ]
        } })j"));
    QCOMPARE(found(list, oneFile(kSolidTints)), "");
    QCOMPARE(found(list, oneFile(kClearTints)), "gone 0");
}

void MigrateTest::aPartOfAnOptionStays()
{
    const auto one = [](const std::string &node, const std::string &path) {
        std::vector<SchemaFile> schemas;
        schemas.push_back(schemaWithKey("1.0.0", "null", "a", node,
                                        R"({ "id": "gone", "in": "1.1.0", "op": "remove",
                                             "at": { "location": "main", "path": )" +
                                            path + " } }"));
        return schemas;
    };
    // The key was an option of its own, and is now a field of a group.
    const std::string group = R"("type": "object", "default": {}, "x-order": ["b", "c", "d"],
        "properties": {
          "b": { "type": "integer", "title": "B" },
          "c": { "type": "object", "title": "C", "x-order": ["e"],
                 "properties": { "e": { "type": "string", "format": "color", "title": "E" } } },
          "d": { "type": "integer", "title": "D", "deprecated": true }
        })";
    QCOMPARE(found(one(group, R"(["a", "b"])"), oneFile(R"({"a":{"b":1}})")), "");
    QCOMPARE(found(one(group, R"(["a", "b"])"), oneFile(R"({"a":{"b":"x"}})")), "gone 0");
    QCOMPARE(found(one(group, R"(["a", "c", "e"])"), oneFile(R"({"a":{"c":{"e":"#112233"}}})")),
             "");
    QCOMPARE(found(one(group, R"(["a", "old"])"), oneFile(R"({"a":{"b":1,"old":1}})")), "gone 0");
    QCOMPARE(found(one(group, R"(["a", "b", "old"])"), oneFile(R"({"a":{"b":{"old":1}}})")),
             "gone 0");
    QCOMPARE(found(one(group, R"(["a", "d"])"), oneFile(R"({"a":{"d":1}})")), "gone 0");

    const std::string map = R"("type": "object", "default": {}, "maxProperties": 9,
        "additionalProperties": { "type": "integer" })";
    QCOMPARE(found(one(map, R"(["a", "b"])"), oneFile(R"({"a":{"b":1}})")), "");
    QCOMPARE(found(one(map, R"(["a", "b"])"), oneFile(R"({"a":{"b":"x"}})")), "gone 0");

    // The option itself is not in use, so neither is a part of it.
    QCOMPARE(
        found(one(group + R"(, "x-since": "9.1.0")", R"(["a", "b"])"), oneFile(R"({"a":{"b":1}})")),
        "gone 0");
    QCOMPARE(
        found(one(group + R"(, "deprecated": true)", R"(["a", "b"])"), oneFile(R"({"a":{"b":1}})")),
        "gone 0");
}

// The options of each monitor are in one table.
void MigrateTest::aKeyWithMonitorsInsideStays()
{
    const auto gone = [](const std::string &path) {
        std::vector<SchemaFile> one;
        one.push_back(parsedSchema(R"({ "hyprconfigSchema": 1, "target": "test_shell",
            "title": "Test", "versions": { "min": "1.0.0", "max": null },
            "groups": [ { "id": "all", "title": "All", "sections": [
              { "id": "main", "options": ["size"] } ] } ],
            "options": { "size": { "type": "integer", "default": 1, "title": "Size",
                                   "x-scopes": ["monitor"] } },
            "storage": {
              "bindings": { "size": { "monitor": {
                "location": "main_keys", "path": ["screens", "{monitor}", "size"] } } },
              "migrations": [ { "id": "gone", "in": "1.1.0", "op": "remove",
                                "at": { "location": "main", "path": )" +
                                   path + " } } ] } }"));
        return one;
    };
    const auto one = gone(R"(["screens", "DP-1"])");
    QCOMPARE(found(one, oneFile(R"({"screens":{"DP-1":{"size":2}}})")), "");
    QCOMPARE(found(one, oneFile(R"({"screens":{"DP-1":2,"DP-2":{"size":2}}})")), "gone 0");
    const auto schemas = gone(R"(["screens"])");
    QCOMPARE(found(schemas, oneFile(R"({"screens":2})")), "gone 0");
    QCOMPARE(found(schemas, oneFile(R"({"screens":{"DP-1":{"old":1}}})")), "gone 0");
    QCOMPARE(found(schemas, oneFile(R"({"screens":{"DP-1":{"old":1},"DP-2":{"size":2}}})")), "");
}

void MigrateTest::aDeprecatedKeyIsNotInUse()
{
    std::vector<SchemaFile> schemas;
    schemas.push_back(schemaWithKey("1.0.0", "null", "a",
                                    std::string(kInteger) + R"(, "deprecated": true)",
                                    step("moved", "1.1.0", "a", "b")));
    QCOMPARE(found(schemas, oneFile(R"({"a":1})")), "moved 0");
    QCOMPARE(all(schemas, oneFile(R"({"a":1})")), "main {b:1}");
}

// The ids of the migrations that delete a command.
std::string deleting(const std::vector<SchemaFile> &schemas, const std::vector<FileTree> &files)
{
    std::string ids;
    for (const FoundMigration &one : findMigrations(schemas, testLocations(), kNewest, files)) {
        if (deletesCommand(schemas, testLocations(), files, one)) {
            ids += schemas[one.schema].migrations[one.migration].id + ' ';
        }
    }
    return ids;
}

void MigrateTest::theCommandsThatAreDeleted()
{
    const auto gone = [](const std::string &id, const std::string &path) {
        return R"({ "id": ")" + id + R"(", "in": "2.0.0", "op": "remove",
                    "at": { "location": "main", "path": )" +
               path + " } }";
    };
    // Only the old version has the command `run.command`.
    std::vector<SchemaFile> schemas;
    schemas.push_back(schemaWith("1.0.0", "2.0.0", ""));
    schemas.push_back(schemaWithKey("2.0.0", "null", "a", std::string(kInteger),
                                    gone("key", R"(["run", "command"])") + ',' +
                                        gone("part", R"(["n", "old"])") + ',' +
                                        gone("inside", R"(["run", "command", "x"])") + ',' +
                                        step("moved", "2.0.0", "style", "b")));
    QCOMPARE(deleting(schemas, oneFile(R"({"run":{"command":"ls"},"n":{"old":1},"style":"x"})")),
             "key ");
    // Whatever the value is: it can be one that the program ran anyway.
    QCOMPARE(deleting(schemas, oneFile(R"({"run":{"command":{"x":1}}})")), "key inside ");
    QCOMPARE(deleting(schemas, oneFile(R"({"n":{"old":1},"style":"x"})")), "");

    // The table around it, when the command is there.
    schemas.pop_back();
    schemas.push_back(schemaWithKey("2.0.0", "null", "a", std::string(kInteger),
                                    gone("table", R"(["run"])") + ',' + gone("n", R"(["n"])")));
    QCOMPARE(deleting(schemas, oneFile(R"({"run":{"command":"ls"},"n":{"whole":1}})")), "table ");
    QCOMPARE(deleting(schemas, oneFile(R"({"run":{"other":1},"n":{"whole":1}})")), "");
    // In one of the files is enough. The same key of another file is no command.
    std::vector<FileTree> files = oneFile(R"({"run":{"other":1}})");
    files.push_back(file("main", R"({"run":{"command":"ls"}})"));
    QCOMPARE(deleting(schemas, files), "table ");
    std::vector<SchemaFile> elsewhere;
    elsewhere.push_back(schemaWith("1.0.0", "2.0.0", ""));
    elsewhere.push_back(schemaWithKey("2.0.0", "null", "a", std::string(kInteger),
                                      R"({ "id": "gone", "in": "2.0.0", "op": "remove",
                                           "at": { "location": "secrets", "path": ["run"] } })"));
    files.clear();
    files.push_back(file("secrets", R"({"run":{"command":"ls"}})"));
    QCOMPARE(found(elsewhere, files), "gone 0");
    QCOMPARE(deleting(elsewhere, files), "");
}

void MigrateTest::theCommandOfAMonitorIsDeleted()
{
    std::vector<SchemaFile> schemas;
    schemas.push_back(parsedSchema(R"({ "hyprconfigSchema": 1, "target": "test_shell",
        "title": "Test", "versions": { "min": "1.0.0", "max": "2.0.0" },
        "groups": [ { "id": "all", "title": "All", "sections": [
          { "id": "main", "options": ["run"] } ] } ],
        "options": { "run": { "type": "string", "default": "", "title": "Run",
                              "x-executes": true, "x-scopes": ["monitor"] } },
        "storage": { "bindings": { "run": { "monitor": {
          "location": "main_keys", "path": ["screens", "{monitor}", "run"] } } } } })"));
    schemas.push_back(schemaWithKey("2.0.0", "null", "a", std::string(kInteger),
                                    R"({ "id": "all", "in": "2.0.0", "op": "remove",
                                         "at": { "location": "main", "path": ["screens"] } },
                                       { "id": "one", "in": "2.0.0", "op": "remove",
                                         "at": { "location": "main",
                                                 "path": ["screens", "DP-1"] } })"));
    QCOMPARE(deleting(schemas, oneFile(R"({"screens":{"DP-1":{"run":"ls"}}})")), "all one ");
    QCOMPARE(deleting(schemas, oneFile(R"({"screens":{"DP-1":{},"DP-2":{"run":"ls"}}})")), "all ");
    QCOMPARE(deleting(schemas, oneFile(R"({"screens":{"DP-1":{"size":1}}})")), "");
}

// One bad item, field or entry does not make the rest of the value unused.
void MigrateTest::aValueWithAGoodPartIsInUse()
{
    // An option inside the old key, and one at it.
    for (const char *path : {R"(["n"])", R"(["n","list"])"}) {
        const auto schemas = schemasWith(removal("1.1.0", path));
        QCOMPARE(found(schemas, oneFile(R"({"n":{"list":["a","b",{}]}})")), "");
        QCOMPARE(found(schemas, oneFile(R"({"n":{"list":[{},[],"b"]}})")), "");
        // Too many, but each of them is good.
        QCOMPARE(found(schemas, oneFile(R"({"n":{"list":[1,2,3,4,5,6,7,8,9,10]}})")), "");
        // Nothing good in it.
        QCOMPARE(found(schemas, oneFile(R"({"n":{"list":[{},[]]}})")), "gone 0");
        QCOMPARE(found(schemas, oneFile(R"({"n":{"list":{"a":1}}})")), "gone 0");
        QCOMPARE(found(schemas, oneFile(R"({"n":{"list":"a"}})")), "gone 0");
    }

    const auto gone = [](const std::string &node, const std::string &value) {
        std::vector<SchemaFile> schemas;
        schemas.push_back(schemaWithKey("1.0.0", "null", "a", node, removal("1.1.0", R"(["a"])")));
        return found(schemas, oneFile(R"({"a":)" + value + "}"));
    };
    const std::string group = R"("type": "object", "default": {}, "x-order": ["b", "c", "d"],
        "properties": {
          "b": { "type": "integer", "title": "B" },
          "c": { "type": "array", "maxItems": 9, "items": { "type": "integer" }, "title": "C" },
          "d": { "type": "integer", "title": "D", "deprecated": true }
        })";
    QCOMPARE(gone(group, R"({"b":1,"c":"x"})"), "");
    QCOMPARE(gone(group, R"({"b":"x","c":[1,"x"]})"), "");
    QCOMPARE(gone(group, R"({"b":"x","c":["x"]})"), "gone 0");
    QCOMPARE(gone(group, R"({"b":"x","mine":1})"), "gone 0");
    QCOMPARE(gone(group, R"({"b":"x","d":1})"), "gone 0"); // only a deprecated field
    QCOMPARE(gone(group, "[1]"), "gone 0");

    const std::string map = R"("type": "object", "default": {}, "maxProperties": 9,
        "additionalProperties": { "type": "integer" })";
    QCOMPARE(gone(map, R"({"b":"x","c":1})"), "");
    QCOMPARE(gone(map, R"({"b":"x"})"), "gone 0");

    // A part of a part.
    const std::string groups = R"("type": "array", "maxItems": 9, "default": [], "items": {
        "type": "object", "x-order": ["b", "c"], "properties": {
          "b": { "type": "integer", "title": "B" }, "c": { "type": "integer", "title": "C" } } })";
    QCOMPARE(gone(groups, R"([5,{"b":"x","c":1}])"), "");
    QCOMPARE(gone(groups, R"([5,{"b":"x","c":"x"}])"), "gone 0");

    const std::string texts = R"("x-anyType": ["array-of-string", "boolean"], "maxLength": 3,
        "maxItems": 9, "default": false)";
    QCOMPARE(gone(texts, R"(["abc",1])"), "");
    QCOMPARE(gone(texts, R"(["abcd",1])"), "gone 0");
    QCOMPARE(gone(texts, R"("abc")"), "gone 0");
}

// Of two migrations that apply, the one that would take the value away from the other.
void MigrateTest::aKeyThatAnotherOneNeedsWaits()
{
    // `n` was a switch, then a table with `old`, which is called `half` now. In any order.
    const std::string inside = move("moved", "1.2.0", R"(["n","old"])", R"(["n","half"])");
    const auto files = oneFile(R"({"n":{"old":5}})");
    for (const char *in : {"1.1.0", "1.2.0", "1.3.0"}) {
        for (const auto &schemas : {
                 schemasWith(removal(in, R"(["n"])") + "," + inside),
                 schemasWith(inside + "," + removal(in, R"(["n"])")),
             }) {
            QCOMPARE(found(schemas, files), "moved 0");
            QCOMPARE(all(schemas, files), "main {n:{half:5}}");
            QCOMPARE(found(schemas, oneFile(R"({"n":{"half":5}})")), "");
            // With a value at both, the user chooses first.
            QCOMPARE(found(schemas, oneFile(R"({"n":{"old":5,"half":"x"}})")), "moved! 0");
            // The old switch itself.
            QCOMPARE(found(schemas, oneFile(R"({"n":true})")), "gone 0");
        }
    }

    // The value leaves the table, which can go afterwards.
    const auto out =
        schemasWith(removal("1.1.0", R"(["n"])") + "," +
                    move("moved", "1.2.0", R"(["n","deep","old"])", R"(["m","half"])"));
    QCOMPARE(found(out, oneFile(R"({"n":{"deep":{"old":5}}})")), "moved 0");
    QCOMPARE(all(out, oneFile(R"({"n":{"deep":{"old":5}}})")), "main {n:{deep:{}},m:{half:5}}");
    QCOMPARE(found(out, oneFile(R"({"n":{"deep":{}},"m":{"half":5}})")), "gone 0");

    // Moving the whole table takes the value away too.
    const auto moved = schemasWith(move("outer", "1.1.0", R"(["n"])", R"(["m"])") + "," + inside);
    QCOMPARE(found(moved, files), "moved 0");
    QCOMPARE(found(moved, oneFile(R"({"n":{"other":5}})")), "outer 0");

    // Converting a value counts as well, and so does the very key that a Remove deletes.
    const auto list = schemasWith(
        removal("1.1.0", R"(["n"])") + "," +
        migration("type", "1.2.0", "retype",
                  at("at", R"(["n","list"])") + R"(, "convert": { "name": "wrap_in_list" })"));
    QCOMPARE(all(list, oneFile(R"({"n":{"list":"x"}})")), "main {n:{list:['x']}}");
    const auto style =
        schemasWith(removal("1.1.0", R"(["style"])") + "," +
                    migration("names", "1.2.0", "rename_value",
                              at("at", R"(["style"])") + R"(, "values": { "flat": "plain" })"));
    QCOMPARE(all(style, oneFile(R"({"style":"flat"})")), "main {style:'plain'}");
    QCOMPARE(found(style, oneFile(R"({"style":"other"})")), "gone 0");
    const auto same = schemasWith(removal("1.1.0", R"(["a"])") + "," +
                                  move("moved", "1.2.0", R"(["a"])", R"(["b"])"));
    QCOMPARE(all(same, oneFile(R"({"a":1})")), "main {b:1}");

    // Also when the two are in different schema files.
    std::vector<SchemaFile> two;
    two.push_back(schemaWith("1.0.0", "2.0.0", inside));
    two.push_back(schemaWith("2.0.0", "null", removal("2.0.0", R"(["n"])")));
    QCOMPARE(found(two, files), "moved 0");
}

void MigrateTest::onlyWhatAnotherOneNeedsWaits()
{
    const std::string gone = removal("1.1.0", R"(["n"])");
    const auto with = [&gone](const std::string &other) { return schemasWith(gone + "," + other); };
    const auto files = oneFile(R"({"n":{"old":5}})");

    // One that deletes something in it needs nothing.
    const auto twice = with(migration("inner", "1.2.0", "remove", at("at", R"(["n","old"])")));
    QCOMPARE(found(twice, files), "gone 0 | inner 0");
    QCOMPARE(all(twice, files), "main {}");
    // One of a version that is not installed.
    const auto later = with(move("moved", "1.2.0", R"(["n","old"])", R"(["n","half"])"));
    QCOMPARE(found(later, files, kOneOne), "gone 0");
    // One that does not apply: something is in the way of the new key.
    const auto blocked = with(move("moved", "1.2.0", R"(["n","old"])", R"(["m","half"])"));
    QCOMPARE(found(blocked, oneFile(R"({"n":{"old":5},"m":1})")), "gone 0");
    // Another key that begins the same way, and the key around it.
    QCOMPARE(found(with(move("moved", "1.2.0", R"(["nn","old"])", R"(["m"])")),
                   oneFile(R"({"n":1,"nn":{"old":5}})")),
             "gone 0 | moved 0");
    QCOMPARE(found(schemasWith(removal("1.1.0", R"(["n","old"])") + "," +
                               move("outer", "1.2.0", R"(["n"])", R"(["m"])")),
                   files),
             "gone 0 | outer 0");

    // Two that move the same key do not wait for each other.
    const auto same =
        schemasWith(step("one", "1.1.0", "a", "b") + "," + step("two", "1.2.0", "a", "c"));
    QCOMPARE(found(same, oneFile(R"({"a":1})")), "one 0 | two 0");
    QCOMPARE(all(same, oneFile(R"({"a":1})")), "main {b:1}");

    // Each file by itself, and each path root.
    std::vector<FileTree> both = oneFile(R"({"n":{"old":5}})");
    both.push_back(file("main", R"({"n":true})"));
    QCOMPARE(found(later, both), "gone 1 | moved 0");
    const auto other = with(R"({ "id": "moved", "in": "1.2.0", "op": "rename",
        "from": { "location": "secrets", "path": ["n", "old"] },
        "to": { "location": "secrets", "path": ["n", "new"] } })");
    std::vector<FileTree> secrets = oneFile(R"({"n":{"old":5}})");
    secrets.push_back(file("secrets", R"({"n":{"old":6}})"));
    QCOMPARE(found(other, secrets), "gone 0 | moved 1");
}

// The first one puts a value in the table, and the last one then needs it there.
void MigrateTest::waitsForOneThatIsNewlyPossible()
{
    const auto schemas = schemasWith(move("first", "1.1.0", R"(["x"])", R"(["n","old"])") + "," +
                                     move("outer", "1.2.0", R"(["n"])", R"(["m"])") + "," +
                                     move("last", "1.3.0", R"(["n","old"])", R"(["n","half"])"));
    const auto files = oneFile(R"({"x":5,"n":{"mine":1}})");
    QCOMPARE(found(schemas, files), "first 0 | outer 0");
    QCOMPARE(all(schemas, files), "main {n:{mine:1,old:5}}");
    QCOMPARE(found(schemas, oneFile(R"({"n":{"mine":1,"old":5}})")), "last 0");
}

} // namespace

QTEST_GUILESS_MAIN(MigrateTest)
#include "tst_migrate.moc"
