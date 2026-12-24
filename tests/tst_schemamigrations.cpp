// Tests for reading the migrations of a schema file (core/schemamigrations.h).
//
// What each rule accepts and refuses is in the cases shared with tools/check_schemas.py
// (documents.json, run by tst_schemaconformance). Here: what the reader keeps of a good file, the
// code of each error, every operation on every kind of command, and files made to be slow.

#include "core/json.h"
#include "core/schemabindings.h"
#include "core/schemacatalog.h"
#include "core/schemamigrations.h"

#include <array>
#include <cstddef>
#include <filesystem>
#include <optional>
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

using enum SchemaErrorCode;
using Op = Migration::Op;
using Path = std::vector<std::size_t>;
using Keys = std::vector<std::string>;
using Result = std::variant<std::vector<Migration>, SchemaError>;

// The made-up module of tests/data/schemas/README.md.
const Locations &locations()
{
    static const std::optional<Locations> all = makeLocations({
        {.id = "main", .format = FileFormat::Json, .scope = Scope::Global, .pathRoot = "main"},
        {
            .id = "main_monitor",
            .format = FileFormat::Json,
            .scope = Scope::Monitor,
            .pathRoot = "main_monitor",
            .monitorsIn = MonitorsIn::Files,
        },
        {
            .id = "secrets",
            .format = FileFormat::Json,
            .scope = Scope::Global,
            .pathRoot = "secrets",
        },
        {.id = "extras", .format = FileFormat::Lua, .scope = Scope::Global, .pathRoot = "extras"},
        {
            .id = "extras_monitor",
            .format = FileFormat::Lua,
            .scope = Scope::Monitor,
            .pathRoot = "extras",
            .monitorsIn = MonitorsIn::Keys,
        },
    });
    if (!all) {
        qFatal("the example locations are not valid");
    }
    return *all;
}

// Only the migrations are under test: an error before them ends the test.
Result read(const std::string &text)
{
    const auto document = json::parse(text, json::schemaFileLimits);
    const auto *value = std::get_if<json::Value>(&document);
    if (value == nullptr) {
        qFatal("bad JSON in test: %s", text.substr(0, 2000).c_str());
    }
    const auto catalog = parseCatalog(*value);
    const auto *options = std::get_if<Catalog>(&catalog);
    if (options == nullptr) {
        qFatal("bad catalog in test: %s", text.substr(0, 2000).c_str());
    }
    const auto bindings = parseBindings(*value, *options, locations());
    const auto *places = std::get_if<std::vector<Binding>>(&bindings);
    if (places == nullptr) {
        qFatal("bad bindings in test: %s", text.substr(0, 2000).c_str());
    }
    return parseMigrations(*value, *options, *places, locations());
}

// An option to put in a file, stored in `main` at its own id.
struct TestOption
{
    std::string id;
    std::string node; // without its title
};

std::string documentWith(const std::vector<TestOption> &options, const std::string &migrations)
{
    std::string ids;
    std::string nodes;
    std::string bindings;
    for (const auto &[id, node] : options) {
        std::string name = ids.empty() ? "\"" : ",\"";
        name += id;
        name += '"';
        ids += name;
        nodes += name;
        nodes += R"(:{"title":"T",)";
        nodes += node;
        nodes += '}';
        bindings += name;
        bindings += R"(:{"global":{"location":"main","path":[")";
        bindings += id;
        bindings += "\"]}}";
    }
    return R"({"hyprconfigSchema": 1, "target": "shell", "title": "Shell",
               "versions": {"min": "1.0.0", "max": null},
               "storage": {"migrations": [)" +
           migrations + R"(], "bindings": {)" + bindings + R"(}}, "options": {)" + nodes +
           R"(}, "groups": [{"id": "p", "title": "P", "sections": [{"id": "s", "options": [)" +
           ids + R"(]}]}]})";
}

// Options `side` (an enum of texts), `mode` (one of numbers), `size` (a number) and `run` (a
// command).
std::string withMigrations(const std::string &migrations)
{
    return documentWith(
        {
            {
                .id = "side",
                .node =
                    R"("type":"string","enum":["l","r"],"x-enumLabels":["L","R"],"default":"l")",
            },
            {
                .id = "mode",
                .node = R"("type":"integer","enum":[1,2],"x-enumLabels":["A","B"],"default":1)",
            },
            {.id = "size", .node = R"("type":"integer","default":1)"},
            {.id = "run", .node = R"("type":"string","x-executes":true,"default":"")"},
        },
        migrations);
}

std::vector<Migration> migrationsOf(const std::string &text)
{
    Result result = read(text);
    if (auto *all = std::get_if<std::vector<Migration>>(&result)) {
        return std::move(*all);
    }
    qFatal("migrations rejected in test: %s", text.substr(0, 2000).c_str());
}

// Whether the only migration, with these fields after `id` and `in`, is refused with this error.
// `path` is inside the migration.
bool isError(const std::string &fields, SchemaErrorCode code, std::size_t member,
             const Path &path = {})
{
    const Result result = read(withMigrations(R"({"id": "x", "in": "1.2.0", )" + fields + "}"));
    const auto *failure = std::get_if<SchemaError>(&result);
    // `storage` is the document's fifth member, and `migrations` its first.
    Path full{4, 0, 0};
    full.insert(full.end(), path.begin(), path.end());
    return failure != nullptr && failure->code == code && failure->member == member &&
           failure->path == full;
}

bool isPlace(const Place &place, std::string_view location, const Keys &path)
{
    return locations().all()[place.location].id == location && place.path == path &&
           !place.monitorAt;
}

// The value of an optional that must be set.
template <typename Value> const Value &valueOf(const std::optional<Value> &optional)
{
    if (!optional) {
        qFatal("nothing where the test expects a value");
    }
    return *optional;
}

class TestSchemaMigrations : public QObject
{
    Q_OBJECT

  private slots:
    void exampleSchema();
    void noMigrations();
    void everyField();
    void ids();
    void badFields();
    void badPlaces();
    void badRenames();
    void badConverters();
    void renamedValues();
    void commands();
    void manyMigrations();
};

} // namespace

void TestSchemaMigrations::exampleSchema()
{
    const std::filesystem::path path =
        std::filesystem::path(HYPRCONFIG_TEST_DATA_DIR) / "schemas" / "example_shell" / "1.0.json";
    const auto file = json::readFile(path, json::schemaFileLimits.maxBytes);
    QVERIFY(std::holds_alternative<std::string>(file));
    const std::vector<Migration> all = migrationsOf(std::get<std::string>(file));
    QCOMPARE(all.size(), std::size_t{9});
    // In file order, which is not the order of their versions in every file.
    QCOMPARE(all.front().id, std::string("osd_mode_became_enabled"));
    QCOMPARE(all.back().id, std::string("legacy_mode_removed"));
    QCOMPARE(all.back().op, Op::Remove);
    QCOMPARE(all.back().in, (Version{.major = 1, .minor = 5, .patch = 0}));
    QVERIFY(isPlace(all.back().from, "main", {"general", "_legacyMode"}));
}

void TestSchemaMigrations::noMigrations()
{
    QVERIFY(migrationsOf(withMigrations("")).empty());
    // `migrations` is optional.
    const std::string without = R"({"hyprconfigSchema": 1, "target": "shell", "title": "Shell",
        "versions": {"min": "1.0.0", "max": null}, "options": {}, "groups": [],
        "storage": {"bindings": {}}})";
    QVERIFY(migrationsOf(without).empty());
}

void TestSchemaMigrations::everyField()
{
    const std::vector<Migration> all = migrationsOf(withMigrations(
        R"({"id": "a", "in": "3.2.1", "op": "rename", "note": "One.\nTwo.",
            "from": {"location": "main", "path": ["x", "y"]},
            "to": {"path": ["size"], "location": "main"},
            "convert": {"factor": 0.5, "name": "scale"}},
           {"id": "b.c", "in": "0.1.0", "op": "rename",
            "from": {"location": "main", "path": ["old-mode"]},
            "to": {"location": "secrets", "path": ["old-mode"]}},
           {"id": "d", "in": "1.0.0", "op": "retype", "at": {"location": "main", "path": ["mode"]},
            "convert": {"name": "int_to_bool"}},
           {"id": "e", "in": "1.0.0", "op": "rename_value",
            "at": {"location": "main", "path": ["side"]}, "values": {"up": "l", "": "r"}},
           {"id": "f", "in": "1.0.0", "op": "remove",
            "at": {"location": "extras", "path": ["x"]}})"));
    QCOMPARE(all.size(), std::size_t{5});

    const Migration &scale = all[0];
    QCOMPARE(scale.id, std::string("a"));
    QCOMPARE(scale.in, (Version{.major = 3, .minor = 2, .patch = 1}));
    QCOMPARE(scale.op, Op::Rename);
    QCOMPARE(scale.note, std::string("One.\nTwo."));
    QVERIFY(isPlace(scale.from, "main", {"x", "y"}));
    QVERIFY(isPlace(valueOf(scale.to), "main", {"size"}));
    QCOMPARE(valueOf(scale.conversion).converter, Converter::Scale);
    QCOMPARE(valueOf(scale.conversion).factor, 0.5);

    QVERIFY(isPlace(all[1].from, "main", {"old-mode"}));
    QVERIFY(isPlace(valueOf(all[1].to), "secrets", {"old-mode"}));
    QVERIFY(!all[1].conversion && all[1].note.empty() && all[1].values.empty());

    QCOMPARE(all[2].op, Op::Retype);
    QVERIFY(isPlace(all[2].from, "main", {"mode"}) && !all[2].to);
    QCOMPARE(valueOf(all[2].conversion).converter, Converter::IntToBool);

    const Migration &values = all[3];
    QCOMPARE(values.op, Op::RenameValue);
    QVERIFY(!values.to && !values.conversion);
    QCOMPARE(values.values.size(), std::size_t{2});
    QCOMPARE(values.values[0].from, std::string("up"));
    QCOMPARE(values.values[0].to, std::string("l"));
    QCOMPARE(values.values[1].from, std::string());

    QCOMPARE(all[4].op, Op::Remove);
    QVERIFY(isPlace(all[4].from, "extras", {"x"}) && !all[4].to && !all[4].conversion);
}

void TestSchemaMigrations::ids()
{
    const auto migration = [](const std::string &id) {
        return R"({"id": ")" + id +
               R"(", "in": "1.0.0", "op": "remove", "at": {"location": "main", "path": ["x"]}})";
    };
    std::string three = migration("a");
    three += "," + migration("b");
    three += "," + migration("a");
    const Result result = read(withMigrations(three));
    const auto *failure = std::get_if<SchemaError>(&result);
    QVERIFY(failure != nullptr && failure->code == Repeated);
    QCOMPARE(failure->member, std::size_t{2});
    QCOMPARE(failure->path, (Path{4, 0}));

    const Result bad = read(withMigrations(migration("a-b")));
    failure = std::get_if<SchemaError>(&bad);
    QVERIFY(failure != nullptr && failure->code == BadKeywordValue && failure->member == 0);
}

void TestSchemaMigrations::badFields()
{
    const std::string at = R"("at": {"location": "main", "path": ["x"]})";
    QVERIFY(isError(at, MissingKeyword, kNoMember));
    QVERIFY(isError(R"("op": 1)", WrongKeywordType, 2));
    QVERIFY(isError(R"("op": "run")", BadKeywordValue, 2));
    QVERIFY(isError(R"("op": "remove")", MissingKeyword, kNoMember));
    QVERIFY(isError(R"("op": "remove", "at": "x")", WrongKeywordType, 3));
    QVERIFY(isError(R"("op": "remove", "command": "x", )" + at, UnknownKeyword, 3));
    QVERIFY(isError(R"("op": "remove", )" + at + R"(, "note": 1)", WrongKeywordType, 4));
    QVERIFY(isError(R"("op": "remove", )" + at + R"(, "note": "<b>")", BadText, 4));
    QVERIFY(isError(R"("op": "retype", )" + at, MissingKeyword, kNoMember));
    QVERIFY(isError(R"("op": "rename_value", )" + at, MissingKeyword, kNoMember));
    QVERIFY(isError(R"("op": "rename", )" + at, UnknownKeyword, 3));
    for (const char *version : {"1.2", "", "1.02.0", "v1.0.0", "1.0.0-rc1", "1.0.4294967296"}) {
        const Result result = read(withMigrations(R"({"id": "x", "op": "remove", "in": ")" +
                                                  std::string(version) + "\", " + at + "}"));
        const auto *failure = std::get_if<SchemaError>(&result);
        QVERIFY2(failure != nullptr && failure->code == BadKeywordValue && failure->member == 2,
                 version);
    }
}

void TestSchemaMigrations::badPlaces()
{
    // Each of the three fields that hold a place.
    const std::string good = R"({"location": "main", "path": ["ok"]})";
    const auto fails = [&good](const std::string &place, SchemaErrorCode code, std::size_t member,
                               const Path &path = {}) {
        const auto inField = [&](std::size_t field) {
            Path full{field};
            full.insert(full.end(), path.begin(), path.end());
            return full;
        };
        return isError(R"("op": "remove", "at": )" + place, code, member, inField(3)) &&
               isError(R"("op": "rename", "from": )" + place + R"(, "to": )" + good, code, member,
                       inField(3)) &&
               isError(R"("op": "rename", "from": )" + good + R"(, "to": )" + place, code, member,
                       inField(4));
    };
    QVERIFY(fails("{}", MissingKeyword, kNoMember));
    QVERIFY(fails(R"({"location": "main", "path": ["x"], "file": "x"})", UnknownKeyword, 2));
    QVERIFY(fails(R"({"location": "home", "path": ["x"]})", UnknownLocation, 0));
    QVERIFY(fails(R"({"location": "main", "path": []})", BadKeywordValue, 1));
    QVERIFY(fails(R"({"location": "main", "path": ["x", 0]})", WrongKeywordType, 1, {1}));
    QVERIFY(fails(R"({"location": "main", "path": ["../x"]})", BadKeywordValue, 0, {1}));
    QVERIFY(fails(R"({"location": "extras", "path": ["x", "end"]})", NotALuaName, 1));
    // Never the placeholder, not even for a monitor (§11.3).
    QVERIFY(fails(R"({"location": "extras_monitor", "path": ["x", "{monitor}", "y"]})",
                  BadKeywordValue, 1, {1}));
    // So nothing there says which monitor a path is for.
    QVERIFY(fails(R"({"location": "extras_monitor", "path": ["x"]})", MonitorsInKeys, 0));
    std::string longPath = R"("x")";
    for (std::size_t i = 0; i < kMaxPathSegments; ++i) {
        longPath += R"(,"x")";
    }
    QVERIFY(fails(R"({"location": "main", "path": [)" + longPath + "]}", BadKeywordValue, 1));
}

void TestSchemaMigrations::badRenames()
{
    const auto rename = [](const std::string &from, const std::string &to) {
        return R"("op": "rename", "from": )" + from + R"(, "to": )" + to;
    };
    const std::string all = R"({"location": "main", "path": ["a", "b"]})";
    const std::string each = R"({"location": "main_monitor", "path": ["a", "b"]})";
    QVERIFY(isError(rename(all, each), WrongLocationScope, 0, {4}));
    QVERIFY(isError(rename(each, all), WrongLocationScope, 0, {4}));
    QVERIFY(isError(rename(all, all), OverlappingPaths, 1, {4}));
    QVERIFY(isError(rename(each, each), OverlappingPaths, 1, {4}));
    for (const char *path : {R"("a")", R"("a", "b", "c")"}) {
        const std::string place = std::string(R"({"location": "main", "path": [)") + path + "]}";
        QVERIFY2(isError(rename(all, place), OverlappingPaths, 1, {4}), path);
        QVERIFY2(isError(rename(place, all), OverlappingPaths, 1, {4}), path);
    }
    // The same path in another file, and a path next to it.
    for (const char *place : {
             R"({"location": "secrets", "path": ["a", "b"]})",
             R"({"location": "main", "path": ["a", "c"]})",
         }) {
        const Result result =
            read(withMigrations(R"({"id": "x", "in": "1.2.0", )" + rename(all, place) + "}"));
        QVERIFY2(std::holds_alternative<std::vector<Migration>>(result), place);
    }
}

void TestSchemaMigrations::badConverters()
{
    const auto fails = [](const std::string &convert, SchemaErrorCode code, std::size_t member,
                          const Path &path = {5}) {
        return isError(R"("op": "rename", "from": {"location": "main", "path": ["a"]},
                          "to": {"location": "main", "path": ["b"]}, "convert": )" +
                           convert,
                       code, member, path);
    };
    QVERIFY(fails("{}", MissingKeyword, kNoMember));
    QVERIFY(fails(R"({"name": 1})", WrongKeywordType, 0));
    QVERIFY(fails(R"({"name": "exec"})", BadKeywordValue, 0));
    QVERIFY(fails(R"({"name": "wrap_in_list", "command": "x"})", UnknownKeyword, 1));
    QVERIFY(fails(R"({"name": "wrap_in_list", "factor": 1})", NotForThisType, 1));
    QVERIFY(fails(R"({"name": "scale"})", MissingKeyword, kNoMember));
    QVERIFY(fails(R"({"name": "scale", "factor": null})", WrongKeywordType, 1));
    QVERIFY(isError(R"("op": "retype", "at": {"location": "main", "path": ["a"]},
                       "convert": {"name": "scale", "factor": 2})",
                    BadKeywordValue, 0, {4}));

    // No option is stored where the converted value goes.
    QVERIFY(fails(R"({"name": "wrap_in_list"})", NoOptionThere, 4, {}));
    QVERIFY(isError(R"("op": "retype", "at": {"location": "main", "path": ["a"]},
                       "convert": {"name": "wrap_in_list"})",
                    NoOptionThere, 3));
}

void TestSchemaMigrations::renamedValues()
{
    const auto text = [](const std::string &option, const std::string &values) {
        return R"("op": "rename_value", "at": {"location": "main", "path": [")" + option +
               R"("]}, "values": )" + values;
    };
    const auto accepts = [&text](const std::string &option, const std::string &values) {
        const Result result =
            read(withMigrations(R"({"id": "x", "in": "1.2.0", )" + text(option, values) + "}"));
        return std::holds_alternative<std::vector<Migration>>(result);
    };
    // `old` is no option's place, which is the last thing checked: a value that gets there is good.
    QVERIFY(isError(text("old", R"({"a": "b", "c": "tab\tand\nline"})"), BadRenamedValues, 3));
    QVERIFY(
        isError(text("old", R"({"a": ")" + std::string(4096, 'x') + "\"}"), BadRenamedValues, 3));
    QVERIFY(isError(text("old", "{}"), BadRenamedValues, 3));
    QVERIFY(isError(text("old", R"({"a": ")" + std::string(4097, 'x') + "\"}"), BadKeywordValue, 0,
                    {4}));
    QVERIFY(isError(text("old", R"({"a": "b", "c": "\u0085"})"), BadKeywordValue, 1, {4}));
    QVERIFY(isError(text("old", R"({"a": "b", "c": null})"), WrongKeywordType, 1, {4}));
    QVERIFY(isError(text("old", "[]"), WrongKeywordType, 4));

    // No chains, whatever the order.
    QVERIFY(isError(text("old", R"({"a": "b", "b": "c"})"), BadRenamedValues, 4));
    QVERIFY(isError(text("old", R"({"b": "c", "a": "b"})"), BadRenamedValues, 4));
    QVERIFY(isError(text("old", R"({"a": "a"})"), BadRenamedValues, 4));

    QVERIFY(accepts("side", R"({"a": "l", "b": "l"})"));
    QVERIFY(isError(text("side", R"({"a": "l", "b": "x"})"), BadRenamedValues, 4));
    QVERIFY(isError(text("size", R"({"a": "l"})"), BadRenamedValues, 4));
    // The option must hold one of a list of texts, even when no value is renamed.
    QVERIFY(accepts("side", "{}"));
    QVERIFY(isError(text("size", "{}"), BadRenamedValues, 4));
    QVERIFY(isError(text("mode", "{}"), BadRenamedValues, 4));
}

void TestSchemaMigrations::commands()
{
    // Every shape of a command (§5.7), by itself and inside a value.
    const std::string command = R"({"type":"string","x-executes":true})";
    const auto nodes = std::to_array<std::pair<std::string, bool>>({
        {R"("type":"string","default":"")", false},
        {R"("type":"string","x-executes":false,"default":"")", false},
        {R"("type":"string","x-executes":true,"default":"")", true},
        {
            R"("x-anyType":["string","array-of-string"],"maxItems":2,"x-executes":true,"default":"")",
            true,
        },
        {
            R"("type":"array","maxItems":2,"items":{"type":"string"},"x-executes":true,"default":[])",
            true,
        },
        {
            R"("type":"array","maxItems":2,"default":[],"items":{"type":"object","properties":{"a":)" +
                command + "}}",
            true,
        },
        {
            R"("type":"object","maxProperties":2,"default":{},"additionalProperties":)" + command,
            true,
        },
        {
            R"("type":"object","default":{},"x-order":["a","b"],
            "properties":{"a":)" +
                command + R"(,"b":{"type":"boolean"}})",
            true,
        },
    });
    struct Case
    {
        std::string fields; // after `id` and `in`; the option is at `cmd`
        bool changes;
        bool stored = true; // an option is stored where the converted value goes
    };
    const std::string cmd = R"({"location":"main","path":["cmd"]})";
    const std::string below = R"({"location":"main","path":["cmd","a"]})";
    const std::string other = R"({"location":"main","path":["other"]})";
    const std::string wrap = R"("convert":{"name":"wrap_in_list"})";
    const std::string plain = R"("type":"string","default":"")";
    const std::vector<Case> cases{
        {.fields = R"("op":"remove","at":)" + cmd, .changes = false},
        {.fields = R"("op":"remove","at":)" + below, .changes = false},
        {.fields = R"("op":"rename","from":)" + cmd + R"(,"to":)" + other, .changes = true},
        {.fields = R"("op":"rename","from":)" + other + R"(,"to":)" + cmd, .changes = true},
        {.fields = R"("op":"rename","from":)" + other + R"(,"to":)" + below, .changes = true},
        {
            .fields = R"("op":"rename","from":)" + cmd + R"(,"to":)" + other + "," + wrap,
            .changes = true,
        },
        {.fields = R"("op":"retype","at":)" + cmd + "," + wrap, .changes = true},
        {
            .fields = R"("op":"retype","at":)" + below + "," + wrap,
            .changes = true,
            .stored = false,
        },
        {.fields = R"("op":"retype","at":)" + other + "," + wrap, .changes = false},
    };
    for (const auto &[node, isCommand] : nodes) {
        for (const auto &[fields, changes, stored] : cases) {
            const std::string migration = R"({"id":"x","in":"1.0.0",)" + fields + "}";
            const Result result = read(documentWith(
                {{.id = "cmd", .node = node}, {.id = "other", .node = plain}}, migration));
            const auto *failure = std::get_if<SchemaError>(&result);
            std::string what = node;
            what += " with ";
            what += fields;
            const bool refused = isCommand && changes;
            QVERIFY2((failure != nullptr) == (refused || !stored), what.c_str());
            if (failure != nullptr && !refused) {
                QCOMPARE(failure->code, NoOptionThere);
            } else if (failure != nullptr) {
                QCOMPARE(failure->code, ChangesCommand);
                QCOMPARE(failure->member, kNoMember);
                QCOMPARE(failure->path, (Path{4, 0, 0}));
            }
        }
    }
}

// Thousands of commands and of migrations that must not touch one, and long lists of values.
void TestSchemaMigrations::manyMigrations()
{
    std::vector<TestOption> options;
    options.reserve(3000);
    for (int i = 0; i < 3000; ++i) {
        options.push_back({
            .id = "o" + std::to_string(i),
            .node = R"("type":"string","x-executes":true,"default":"")",
        });
    }
    std::string migrations;
    for (int i = 0; i < 5000; ++i) {
        migrations += i > 0 ? "," : "";
        migrations += R"({"id":"m)" + std::to_string(i);
        migrations += R"(","in":"1.0.0","op":"rename","from":{"location":"main","path":["p)";
        migrations += std::to_string(i) + R"("]},"to":{"location":"main","path":["q)";
        migrations += std::to_string(i) + "\"]}}";
    }
    QElapsedTimer timer;
    timer.start();
    QCOMPARE(migrationsOf(documentWith(options, migrations)).size(), std::size_t{5000});

    // An enum as long as it can be, and every old value becomes its last one.
    std::string names;
    std::string labels;
    for (int i = 0; i < 256; ++i) {
        const std::string comma = i > 0 ? "," : "";
        names += comma;
        names += "\"n" + std::to_string(i) + '"';
        labels += comma;
        labels += R"("L")";
    }
    std::string values;
    for (int i = 0; i < 50'000; ++i) {
        values += i > 0 ? ",\"" : "\"";
        values += std::to_string(i) + R"(":"n255")";
    }
    const std::vector<Migration> all = migrationsOf(documentWith(
        {
            {
                .id = "e",
                .node = R"("type":"string","default":"n0","enum":[)" + names +
                        R"(],"x-enumLabels":[)" + labels + "]",
            },
        },
        R"({"id":"x","in":"1.0.0","op":"rename_value","at":{"location":"main","path":["e"]},
            "values":{)" +
            values + "}}"));
    QCOMPARE(all.at(0).values.size(), std::size_t{50'000});
    QVERIFY2(timer.elapsed() < 10'000, "reading many migrations is slow");
}

QTEST_GUILESS_MAIN(TestSchemaMigrations)
#include "tst_schemamigrations.moc"
