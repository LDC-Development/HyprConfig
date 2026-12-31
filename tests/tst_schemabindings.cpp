// Tests for reading where options are stored (core/schemabindings.h).
//
// What each rule accepts and refuses is in the cases shared with tools/check_schemas.py
// (documents.json, run by tst_schemaconformance). Here: what the reader keeps of a good file, the
// code of each error, the overlap rule on every pair of short paths, and files made to be slow.

#include "core/json.h"
#include "core/schemabindings.h"
#include "core/schemacatalog.h"

#include <algorithm>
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
using Path = std::vector<std::size_t>;
using Keys = std::vector<std::string>;

// The made-up module of tests/data/schemas/README.md, as a module defines its locations.
std::vector<Location> exampleLocations()
{
    return {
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
    };
}

const Locations &locations()
{
    static const std::optional<Locations> all = makeLocations(exampleLocations());
    if (!all) {
        qFatal("the example locations are not valid");
    }
    return *all;
}

// A schema file and what was read from it. An error of the catalog ends the test: only the bindings
// are under test here.
struct Read
{
    Catalog catalog;
    std::variant<std::vector<Binding>, SchemaError> result;
};

Read read(const std::string &text)
{
    auto document = json::parse(text, json::schemaFileLimits);
    const auto *value = std::get_if<json::Value>(&document);
    if (value == nullptr) {
        qFatal("bad JSON in test: %s", text.substr(0, 2000).c_str());
    }
    auto catalog = parseCatalog(*value);
    auto *good = std::get_if<Catalog>(&catalog);
    if (good == nullptr) {
        qFatal("bad catalog in test: %s", text.substr(0, 2000).c_str());
    }
    auto result = parseBindings(*value, *good, locations());
    return {.catalog = std::move(*good), .result = std::move(result)};
}

// The members of a document: format, target, title, versions, $defs, options, groups, storage.
constexpr std::size_t kOptionsAt = 5;
constexpr std::size_t kStorageAt = 7;

std::string documentWith(const std::string &options, const std::vector<std::string> &ids,
                         const std::string &storage, const std::string &defs = {})
{
    std::string list;
    for (const std::string &id : ids) {
        list += (list.empty() ? "\"" : ", \"") + id + '"';
    }
    return R"({"hyprconfigSchema": 1, "target": "shell", "title": "Shell",
               "versions": {"min": "1.0.0", "max": null}, "$defs": {)" +
           defs + R"(}, "options": {)" + options +
           R"(}, "groups": [{"id": "p", "title": "P", "sections": [{"id": "s", "options": [)" +
           list + R"(]}]}], "storage": )" + storage + "}";
}

// Options `a` (global), `b` (both scopes), `c` (a color) and `m` (monitor only).
std::string withStorage(const std::string &storage)
{
    return documentWith(R"("a": {"type": "boolean", "title": "A", "default": true},
        "b": {"type": "boolean", "title": "B", "default": true, "x-scopes": ["monitor", "global"]},
        "c": {"type": "string", "format": "color", "title": "C", "default": "#000000"},
        "m": {"type": "boolean", "title": "M", "default": true, "x-scopes": ["monitor"]})",
                        {"a", "b", "c", "m"}, storage);
}

std::string withBindings(const std::string &bindings)
{
    return withStorage(R"({"bindings": {)" + bindings + "}}");
}

// Good bindings for them.
constexpr const char *kA = R"("a": {"global": {"location": "main", "path": ["a"]}})";
constexpr const char *kB = R"("b": {"global": {"location": "extras", "path": ["b"]},
    "monitor": {"path": ["monitors", "{monitor}", "b"], "location": "extras_monitor"}})";
constexpr const char *kC = R"("c": {"global": {"location": "secrets", "path": ["x", "c-1"]},
                                    "colorEncoding": "hypr_rgba"})";
constexpr const char *kM = R"("m": {"monitor": {"location": "main_monitor", "path": ["m"]}})";

std::string joined(const std::vector<std::string> &bindings)
{
    std::string all;
    for (const std::string &binding : bindings) {
        all += all.empty() ? "" : ",";
        all += binding;
    }
    return all;
}

// Whether the first binding is refused with this error. `path` is inside the binding.
bool isError(const std::string &bindings, SchemaErrorCode code, std::size_t member,
             const Path &path = {})
{
    const Read all = read(withBindings(bindings));
    const auto *failure = std::get_if<SchemaError>(&all.result);
    Path full{kStorageAt, 0, 0};
    full.insert(full.end(), path.begin(), path.end());
    return failure != nullptr && failure->code == code && failure->member == member &&
           failure->path == full;
}

bool isPlace(const std::optional<Place> &place, std::string_view location, const Keys &path,
             std::optional<std::size_t> monitorAt = std::nullopt)
{
    return place && locations().all()[place->location].id == location && place->path == path &&
           place->monitorAt == monitorAt;
}

class TestSchemaBindings : public QObject
{
    Q_OBJECT

  private slots:
    void moduleLocations();
    void exampleSchema();
    void orderOfTheCatalog();
    void storage();
    void missingBindings();
    void badBindings();
    void badPlaces();
    void colorEncodings();
    void luaNames();
    void overlaps();
    void largeDefinition();
    void longPaths();
    void manyOptions();
};

} // namespace

void TestSchemaBindings::moduleLocations()
{
    QCOMPARE(locations().all().size(), std::size_t{5});
    QCOMPARE(locations().find("main"), std::size_t{0});
    QCOMPARE(locations().find("extras_monitor"), std::size_t{4});
    QVERIFY(!locations().find("extra") && !locations().find(""));
    QVERIFY(makeLocations({}).has_value());

    // Each change to a good list makes it bad.
    const auto refused = [](auto change) {
        std::vector<Location> all = exampleLocations();
        change(all);
        return !makeLocations(std::move(all));
    };
    QVERIFY(!refused([](auto &) {}));
    QVERIFY(refused([](auto &all) { all[1].id = "main"; }));
    QVERIFY(refused([](auto &all) { all[1].id = ""; }));
    QVERIFY(refused([](auto &all) { all[1].id = "~/.bashrc"; }));
    QVERIFY(refused([](auto &all) { all[1].pathRoot = "Main"; }));
    // `extras` and `extras_monitor` are the same file.
    QVERIFY(refused([](auto &all) { all[3].format = FileFormat::Json; }));
    QVERIFY(refused([](auto &all) { all[4].format = FileFormat::Toml; }));
    // A module says how monitors are kept apart, and only where there are any.
    QVERIFY(refused([](auto &all) { all[1].monitorsIn.reset(); }));
    QVERIFY(refused([](auto &all) { all[0].monitorsIn = MonitorsIn::Files; }));
    QVERIFY(!refused([](auto &all) { all[1].monitorsIn = MonitorsIn::Keys; }));
    // Only the global scope has something to join.
    QVERIFY(!refused([](auto &all) { all[0].joins = true; }));
    QVERIFY(refused([](auto &all) { all[1].joins = true; }));
}

void TestSchemaBindings::exampleSchema()
{
    const std::filesystem::path path =
        std::filesystem::path(HYPRCONFIG_TEST_DATA_DIR) / "schemas" / "example_shell" / "1.0.json";
    const auto file = json::readFile(path, json::schemaFileLimits.maxBytes);
    QVERIFY(std::holds_alternative<std::string>(file));
    const Read all = read(std::get<std::string>(file));
    const auto *bindings = std::get_if<std::vector<Binding>>(&all.result);
    QVERIFY(bindings != nullptr);
    QCOMPARE(bindings->size(), all.catalog.options.size());
    for (std::size_t i = 0; i < bindings->size(); ++i) {
        QCOMPARE((*bindings)[i].global.has_value(), all.catalog.options[i].global);
        QCOMPARE((*bindings)[i].monitor.has_value(), all.catalog.options[i].monitor);
    }
    const auto bindingOf = [&](std::string_view id) -> const Binding & {
        const Option *option = all.catalog.find(id);
        if (option == nullptr) {
            qFatal("the example has no such option");
        }
        return (*bindings)[static_cast<std::size_t>(option - all.catalog.options.data())];
    };
    QVERIFY(isPlace(bindingOf("panel.height").global, "main", {"panel", "height"}));
    QVERIFY(isPlace(bindingOf("panel.height").monitor, "main_monitor", {"panel", "height"}));
    QVERIFY(isPlace(bindingOf("panel.margins").global, "extras", {"panel", "margins"}));
    QVERIFY(isPlace(bindingOf("panel.margins").monitor, "extras_monitor",
                    {"monitors", "{monitor}", "panel_margins"}, 1));
    QCOMPARE(bindingOf("panel.accent").colors, ColorEncoding::HexRgb);
    QCOMPARE(bindingOf("panel.border").colors, ColorEncoding::HexArgb);
    QCOMPARE(bindingOf("panel.inactive_border").colors, ColorEncoding::HexRgba);
    QCOMPARE(bindingOf("game_mode.border_color").colors, ColorEncoding::HyprRgba);
}

// The bindings may come in another order than the options; the result follows the options.
void TestSchemaBindings::orderOfTheCatalog()
{
    const Read all = read(withBindings(joined({kM, kC, kB, kA})));
    const auto *bindings = std::get_if<std::vector<Binding>>(&all.result);
    QVERIFY(bindings != nullptr);
    QCOMPARE(bindings->size(), std::size_t{4});
    const Binding &a = bindings->at(0);
    QVERIFY(isPlace(a.global, "main", {"a"}) && !a.monitor);
    QCOMPARE(a.colors, ColorEncoding::HexRgba);
    const Binding &b = bindings->at(1);
    QVERIFY(isPlace(b.global, "extras", {"b"}));
    QVERIFY(isPlace(b.monitor, "extras_monitor", {"monitors", "{monitor}", "b"}, 1));
    const Binding &c = bindings->at(2);
    QVERIFY(isPlace(c.global, "secrets", {"x", "c-1"}) && !c.monitor);
    QCOMPARE(c.colors, ColorEncoding::HyprRgba);
    const Binding &m = bindings->at(3);
    QVERIFY(!m.global && isPlace(m.monitor, "main_monitor", {"m"}));
}

void TestSchemaBindings::storage()
{
    const auto fails = [](const std::string &storage, SchemaErrorCode code, std::size_t member) {
        const Read all = read(withStorage(storage));
        const auto *failure = std::get_if<SchemaError>(&all.result);
        return failure != nullptr && failure->code == code && failure->member == member &&
               failure->path == Path{kStorageAt};
    };
    QVERIFY(fails("{}", MissingKeyword, kNoMember));
    QVERIFY(fails(R"({"bindings": []})", WrongKeywordType, 0));
    QVERIFY(fails(R"({"bindings": {}, "migrations": {}})", WrongKeywordType, 1));
    QVERIFY(fails(R"({"bindings": {}, "files": []})", UnknownKeyword, 1));

    // The migrations are not read here.
    const Read all =
        read(withStorage(R"({"migrations": [5], "bindings": {)" + joined({kA, kB, kC, kM}) + "}}"));
    QVERIFY(std::holds_alternative<std::vector<Binding>>(all.result));

    // Without options there is nothing to bind.
    const Read none = read(R"({"hyprconfigSchema": 1, "target": "shell", "title": "Shell",
        "versions": {"min": "1.0.0", "max": null}, "options": {}, "groups": [],
        "storage": {"bindings": {}}})");
    const auto *bindings = std::get_if<std::vector<Binding>>(&none.result);
    QVERIFY(bindings != nullptr && bindings->empty());
}

void TestSchemaBindings::missingBindings()
{
    // The first option of the file without one, whatever the order of the bindings.
    const Read all = read(withBindings(joined({kM, kA})));
    const auto *failure = std::get_if<SchemaError>(&all.result);
    QVERIFY(failure != nullptr);
    QCOMPARE(failure->code, MissingBinding);
    QCOMPARE(failure->member, std::size_t{1});
    QCOMPARE(failure->path, Path{kOptionsAt});
}

void TestSchemaBindings::badBindings()
{
    const Read all = read(withBindings(joined({kA, R"("nope": {})"})));
    const auto *failure = std::get_if<SchemaError>(&all.result);
    QVERIFY(failure != nullptr && failure->code == UnknownOption && failure->member == 1);
    QCOMPARE(failure->path, (Path{kStorageAt, 0}));

    const std::string place = R"({"location": "main", "path": ["x"]})";
    const std::string monitor = R"({"location": "main_monitor", "path": ["x"]})";
    QVERIFY(isError(R"("a": [])", NotAnObject, kNoMember));
    QVERIFY(isError(R"("a": {"global": "main"})", WrongKeywordType, 0));
    QVERIFY(isError(R"("a": {"workspace": )" + place + "}", UnknownKeyword, 0));
    QVERIFY(isError(R"("a": {})", WrongScopes, kNoMember));
    QVERIFY(isError(R"("a": {"monitor": )" + monitor + "}", WrongScopes, kNoMember));
    QVERIFY(
        isError(R"("a": {"monitor": )" + monitor + R"(, "global": {}})", WrongScopes, kNoMember));
    QVERIFY(isError(R"("b": {"global": )" + place + "}", WrongScopes, kNoMember));
    QVERIFY(isError(R"("m": {"global": )" + place + "}", WrongScopes, kNoMember));
}

void TestSchemaBindings::badPlaces()
{
    const auto fails = [](const std::string &place, SchemaErrorCode code, std::size_t member,
                          Path path = {}) {
        path.insert(path.begin(), 0);
        return isError(R"("a": {"global": )" + place + "}", code, member, path);
    };
    QVERIFY(fails("{}", MissingKeyword, kNoMember));
    QVERIFY(fails(R"({"path": ["x"]})", MissingKeyword, kNoMember));
    QVERIFY(fails(R"({"location": "main"})", MissingKeyword, kNoMember));
    QVERIFY(fails(R"({"location": 1, "path": ["x"]})", WrongKeywordType, 0));
    QVERIFY(fails(R"({"location": "main", "path": "x"})", WrongKeywordType, 1));
    QVERIFY(fails(R"({"location": "main", "path": ["x"], "file": "/etc/x"})", UnknownKeyword, 2));

    QVERIFY(fails(R"({"location": "main", "path": []})", BadKeywordValue, 1));
    QVERIFY(fails(R"({"location": "main", "path": ["x", 0]})", WrongKeywordType, 1, {1}));
    QVERIFY(fails(R"({"location": "main", "path": ["x", null]})", WrongKeywordType, 1, {1}));
    for (const char *segment : {
             "",
             " ",
             "9a",
             "-a",
             "a b",
             "a.b",
             "a/b",
             "a[1]",
             "a\\n", // a line break, as JSON text
             "a\\\"b",
             "é",
             "{Monitor}",
             "{monitor}x",
             "{}",
         }) {
        const std::string place =
            std::string(R"({"location": "main", "path": ["x", ")") + segment + "\"]}";
        QVERIFY2(fails(place, BadKeywordValue, 1, {1}), segment);
    }

    QVERIFY(fails(R"({"path": ["x"], "location": "MAIN"})", UnknownLocation, 1));
    QVERIFY(fails(R"({"path": ["x"], "location": ""})", UnknownLocation, 1));
    QVERIFY(fails(R"({"path": ["x"], "location": "../main"})", UnknownLocation, 1));
    QVERIFY(fails(R"({"path": ["x"], "location": "main_monitor"})", WrongLocationScope, 1));

    // The placeholder: exactly once where the monitors are in keys, and nowhere else.
    QVERIFY(fails(R"({"location": "extras", "path": ["{monitor}", "x"]})", BadKeywordValue, 1));
    const auto monitorFails = [](const std::string &location, const std::string &path) {
        return isError(R"("m": {"monitor": {"location": ")" + location + R"(", "path": [)" + path +
                           "]}}",
                       BadKeywordValue, 1, {0});
    };
    QVERIFY(monitorFails("extras_monitor", R"("{monitor}", "x", "{monitor}")"));
    QVERIFY(monitorFails("extras_monitor", R"("monitors", "x")"));
    QVERIFY(monitorFails("main_monitor", R"("{monitor}", "x")"));
    QVERIFY(monitorFails("main_monitor", R"("{monitor}")"));
}

void TestSchemaBindings::colorEncodings()
{
    // Each value node with the encodings it takes, besides none at all.
    struct Case
    {
        const char *description;
        std::string node;
        bool anyEncoding = false;  // takes hex_rgba, hex_argb and hypr_rgba
        bool withoutAlpha = false; // takes hex_rgb too
    };
    const std::string color = R"({"type": "string", "format": "color"})";
    const std::string opaque = R"({"type": "string", "format": "color", "x-alpha": false})";
    const std::vector<Case> cases{
        {.description = "text", .node = R"("type": "string", "default": "")"},
        {
            .description = "text or number",
            .node = R"("x-anyType": ["integer", "string"], "default": 1)",
        },
        {
            .description = "color",
            .node = R"("type": "string", "format": "color", "default": "#000000")",
            .anyEncoding = true,
        },
        {
            .description = "opaque color",
            .node =
                R"("type": "string", "format": "color", "x-alpha": false, "default": "#000000")",
            .anyEncoding = true,
            .withoutAlpha = true,
        },
        {
            .description = "list",
            .node = R"("type": "array", "maxItems": 2, "default": [], "items": )" + opaque,
            .anyEncoding = true,
            .withoutAlpha = true,
        },
        {
            .description = "map",
            .node =
                R"("type": "object", "maxProperties": 2, "default": {}, "additionalProperties": )" +
                color,
            .anyEncoding = true,
        },
        {
            .description = "group with one of each",
            .node =
                R"("type": "object", "default": {}, "x-order": ["x", "y"], "properties": {"x": )" +
                opaque + R"(, "y": )" + color + "}",
            .anyEncoding = true,
        },
        {
            .description = "list of $ref",
            .node = R"("type": "array", "maxItems": 2, "default": [],
                    "items": {"$ref": "#/$defs/opaque"})",
            .anyEncoding = true,
            .withoutAlpha = true,
        },
    };
    for (const Case &one : cases) {
        for (const auto &[name, encoding] : {
                 std::pair{"hex_rgba", ColorEncoding::HexRgba},
                 std::pair{"hex_argb", ColorEncoding::HexArgb},
                 std::pair{"hex_rgb", ColorEncoding::HexRgb},
                 std::pair{"hypr_rgba", ColorEncoding::HyprRgba},
             }) {
            const Read all = read(
                documentWith(R"("a": {"title": "A", )" + one.node + "}", {"a"},
                             R"({"bindings": {"a": {"global": {"location": "main", "path": ["a"]},
                                       "colorEncoding": ")" +
                                 std::string(name) + R"("}}})",
                             R"("opaque": )" + opaque));
            const bool allowed =
                encoding == ColorEncoding::HexRgb ? one.withoutAlpha : one.anyEncoding;
            if (const auto *bindings = std::get_if<std::vector<Binding>>(&all.result)) {
                QVERIFY2(allowed && bindings->at(0).colors == encoding, one.description);
            } else {
                const auto &failure = std::get<SchemaError>(all.result);
                QVERIFY2(!allowed, one.description);
                QCOMPARE(failure.code, one.anyEncoding ? ConflictingKeywords : NotForThisType);
                QCOMPARE(failure.member, std::size_t{1});
                QCOMPARE(failure.path, (Path{kStorageAt, 0, 0}));
            }
        }
    }
    const std::string place = R"("c": {"global": {"location": "main", "path": ["c"]}, )";
    QVERIFY(isError(place + R"("colorEncoding": "HEX_RGBA"})", BadKeywordValue, 1));
    QVERIFY(isError(place + R"("colorEncoding": ""})", BadKeywordValue, 1));
    QVERIFY(isError(place + R"("colorEncoding": null})", WrongKeywordType, 1));
}

void TestSchemaBindings::luaNames()
{
    const auto inLocation = [](const std::string &location, const std::string &segment) {
        std::string binding = R"("a": {"global": {"location": ")" + location;
        binding += R"(", "path": ["x", ")" + segment;
        return binding + "\"]}}";
    };
    for (const char *segment : {"end", "global", "goto", "a-b", "nil"}) {
        QVERIFY2(isError(inLocation("extras", segment), NotALuaName, 1, {0}), segment);
        // The same name is fine in a JSON file.
        const Read all = read(withBindings(joined({inLocation("main", segment), kB, kC, kM})));
        QVERIFY2(std::holds_alternative<std::vector<Binding>>(all.result), segment);
    }
    // After the placeholder too, and the placeholder itself is no reason to refuse.
    QVERIFY(
        isError(R"("m": {"monitor": {"location": "extras_monitor", "path": ["{monitor}", "end"]}})",
                NotALuaName, 1, {0}));

    // The fields inside the value (§5.5): at any depth, and through `$ref`.
    const std::string bad = R"({"type": "object", "properties": {"end": {"type": "boolean"}}})";
    const auto cases = std::to_array<std::pair<std::string, bool>>({
        {R"("type": "object", "default": {}, "properties": {"ok": {"type": "boolean"}})", true},
        {R"("type": "object", "default": {}, "properties": {"a-b": {"type": "boolean"}})", false},
        {R"("type": "object", "default": {}, "properties": {"ok": )" + bad + "}", false},
        {R"("type": "array", "maxItems": 2, "default": [], "items": )" + bad, false},
        {
            R"("type": "object", "maxProperties": 2, "default": {}, "additionalProperties": )" +
                bad,
            false,
        },
        {R"("$ref": "#/$defs/bad", "default": {})", false},
        {
            R"("type": "array", "maxItems": 2, "default": [], "items": {"$ref": "#/$defs/bad"})",
            false,
        },
        // Map keys are written as strings, so they need not be names.
        {
            R"("type": "object", "maxProperties": 2, "default": {"end": 1, "a-b": 2},
            "additionalProperties": {"type": "integer"})",
            true,
        },
    });
    for (const auto &[node, allowed] : cases) {
        for (const bool lua : {false, true}) {
            const Read all =
                read(documentWith(R"("a": {"title": "A", )" + node + "}", {"a"},
                                  R"({"bindings": {"a": {"global": {"path": ["a"], "location": ")" +
                                      std::string(lua ? "extras" : "main") + R"("}}}})",
                                  R"("bad": )" + bad));
            const auto *failure = std::get_if<SchemaError>(&all.result);
            QVERIFY2((failure == nullptr) == (allowed || !lua), node.c_str());
            if (failure != nullptr) {
                QCOMPARE(failure->code, NotALuaName);
                QCOMPARE(failure->member, kNoMember);
                QCOMPARE(failure->path, (Path{kStorageAt, 0, 0, 0}));
            }
        }
    }
}

namespace {

// The overlap rules of §9.2 as the contract words them, on two whole paths.
bool overlap(const Keys &a, const Keys &b)
{
    const std::size_t common = std::min(a.size(), b.size());
    for (std::size_t i = 0; i < common; ++i) {
        if (a[i] != b[i]) {
            return a[i] == kMonitorPlaceholder || b[i] == kMonitorPlaceholder;
        }
    }
    return true;
}

bool hasPlaceholder(const Keys &path)
{
    return std::ranges::find(path, kMonitorPlaceholder) != path.end();
}

// Every path of 1 to 3 segments out of `a`, `b` and at most one `{monitor}`.
std::vector<Keys> shortPaths()
{
    std::vector<Keys> all;
    std::vector<Keys> last{{}};
    for (int length = 1; length <= 3; ++length) {
        std::vector<Keys> longer;
        for (const Keys &path : last) {
            for (const std::string segment : {"a", "b", "{monitor}"}) {
                if (segment != kMonitorPlaceholder || !hasPlaceholder(path)) {
                    longer.push_back(path);
                    longer.back().push_back(segment);
                }
            }
        }
        all.insert(all.end(), longer.begin(), longer.end());
        last = std::move(longer);
    }
    return all;
}

// Booleans `o0`, `o1`, … stored at these paths of the Lua file: for each monitor where the path has
// the placeholder, for all of them otherwise. `lastElsewhere` puts the last one in another file.
std::string manyBindings(const std::vector<Keys> &paths, bool lastElsewhere = false)
{
    std::string options;
    std::string storage;
    std::vector<std::string> ids;
    for (std::size_t i = 0; i < paths.size(); ++i) {
        std::string keys;
        for (const std::string &key : paths[i]) {
            keys += (keys.empty() ? "\"" : ",\"") + key + '"';
        }
        const bool monitor = hasPlaceholder(paths[i]);
        const std::string scope = monitor ? "monitor" : "global";
        std::string location = monitor ? "extras_monitor" : "extras";
        if (lastElsewhere && i + 1 == paths.size()) {
            location = "main";
        }
        ids.push_back("o" + std::to_string(i));
        for (std::string *members : {&options, &storage}) {
            *members += i > 0 ? ",\"" : "\"";
            *members += ids.back();
        }
        options += R"(":{"type":"boolean","title":"T","default":true,"x-scopes":[")";
        options += scope;
        options += "\"]}";
        storage += R"(":{")";
        storage += scope;
        storage += R"(":{"location":")";
        storage += location;
        storage += R"(","path":[)";
        storage += keys;
        storage += "]}}";
    }
    return documentWith(options, ids, R"({"bindings":{)" + storage + "}}");
}

} // namespace

void TestSchemaBindings::overlaps()
{
    const std::vector<Keys> paths = shortPaths();
    QCOMPARE(paths.size(), std::size_t{3 + 8 + 20});
    // A path that is there already must not hide an overlap, so a third one with a name of its own
    // comes first.
    const Keys first{"c", "a"};
    for (const Keys &one : paths) {
        for (const Keys &other : paths) {
            const Read all = read(manyBindings({first, one, other}));
            const auto *failure = std::get_if<SchemaError>(&all.result);
            // The one that comes later in the file is reported.
            std::size_t expected = 0;
            if (overlap(first, one)) {
                expected = 1;
            } else if (overlap(first, other) || overlap(one, other)) {
                expected = 2;
            }
            QCOMPARE(failure != nullptr, expected != 0);
            if (failure != nullptr) {
                QCOMPARE(failure->code, OverlappingPaths);
                QCOMPARE(failure->member, std::size_t{1});
                QCOMPARE(failure->path, (Path{kStorageAt, 0, expected, 0}));
            }
            // In two files nothing overlaps.
            if (!hasPlaceholder(other)) {
                const Read apart = read(manyBindings({one, other}, true));
                QVERIFY(std::holds_alternative<std::vector<Binding>>(apart.result));
            }
        }
    }
}

// Thousands of options that point to one definition with thousands of fields: the definition is
// read once.
void TestSchemaBindings::largeDefinition()
{
    std::string fields;
    std::string order;
    for (int i = 0; i < 15'000; ++i) {
        const std::string name = "\"f" + std::to_string(i) + '"';
        const std::string comma = i > 0 ? "," : "";
        fields += comma + name + R"(:{"type":"boolean"})";
        order += comma + name;
    }
    std::string options;
    std::string bindings;
    std::vector<std::string> ids;
    for (int i = 0; i < 5000; ++i) {
        ids.push_back("o" + std::to_string(i));
        const std::string comma = i > 0 ? "," : "";
        // Half of them are lists of it.
        options += comma + '"' + ids.back() +
                   (i % 2 == 0 ? R"(":{"$ref":"#/$defs/d","title":"T","default":{}})"
                               : R"(":{"type":"array","items":{"$ref":"#/$defs/d"},"maxItems":3,)"
                                 R"("title":"T","default":[]})");
        bindings += comma + '"' + ids.back() + R"(":{"global":{"location":"extras","path":[")" +
                    ids.back() + "\"]}}";
    }
    const std::string text = documentWith(options, ids, R"({"bindings":{)" + bindings + "}}",
                                          R"("d":{"type":"object","properties":{)" + fields +
                                              R"(},"x-order":[)" + order + "]}");
    QElapsedTimer timer;
    timer.start();
    const Read all = read(text);
    QVERIFY(std::holds_alternative<std::vector<Binding>>(all.result));
    QVERIFY2(timer.elapsed() < 10'000, "reading many options with one large definition is slow");
}

// The longest paths there are, and far longer ones.
void TestSchemaBindings::longPaths()
{
    const Keys path(kMaxPathSegments, "a");
    Keys other = path;
    other.back() = "b";
    const Read good = read(manyBindings({path, other}));
    const auto *bindings = std::get_if<std::vector<Binding>>(&good.result);
    QVERIFY(bindings != nullptr && isPlace(bindings->at(0).global, "extras", path));
    other.pop_back();
    const Read bad = read(manyBindings({path, other}));
    const auto *failure = std::get_if<SchemaError>(&bad.result);
    QVERIFY(failure != nullptr && failure->code == OverlappingPaths);

    QElapsedTimer timer;
    timer.start();
    for (const std::size_t length : {kMaxPathSegments + 1, std::size_t{100'000}}) {
        const Read tooLong = read(manyBindings({Keys(length, "a")}));
        failure = std::get_if<SchemaError>(&tooLong.result);
        QVERIFY(failure != nullptr && failure->code == BadKeywordValue && failure->member == 1);
        QCOMPARE(failure->path, (Path{kStorageAt, 0, 0, 0}));
    }
    QVERIFY2(timer.elapsed() < 10'000, "reading long paths is slow");
}

// As many options as a file can have, in one table.
void TestSchemaBindings::manyOptions()
{
    std::vector<Keys> paths;
    paths.reserve(5000);
    for (int i = 0; i < 5000; ++i) {
        paths.push_back({"monitors", "{monitor}", "table", "o" + std::to_string(i)});
    }
    QElapsedTimer timer;
    timer.start();
    const Read all = read(manyBindings(paths));
    const auto *read = std::get_if<std::vector<Binding>>(&all.result);
    QVERIFY(read != nullptr);
    QVERIFY(isPlace(read->at(4999).monitor, "extras_monitor",
                    {"monitors", "{monitor}", "table", "o4999"}, 1));
    QVERIFY2(timer.elapsed() < 10'000, "reading many bindings is slow");
}

QTEST_GUILESS_MAIN(TestSchemaBindings)
#include "tst_schemabindings.moc"
