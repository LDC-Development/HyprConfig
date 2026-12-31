// Tests for reading the catalog of a schema file (core/schemacatalog.h).
//
// What each rule accepts and refuses is in the cases shared with tools/check_schemas.py
// (documents.json, run by tst_schemaconformance). Here: what the reader keeps of a good file, a
// wrong value for each keyword of an option's root, the shapes the shared cases leave out, and
// files made to be slow.

#include "core/json.h"
#include "core/schemacatalog.h"

#include <cstddef>
#include <filesystem>
#include <optional>
#include <QByteArray>
#include <QElapsedTimer>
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

using enum SchemaErrorCode;
using Path = std::vector<std::size_t>;

json::Value parsed(std::string_view text)
{
    auto result = json::parse(text, json::schemaFileLimits);
    if (auto *value = std::get_if<json::Value>(&result)) {
        return std::move(*value);
    }
    qFatal("bad JSON in test: %s", std::string(text).c_str());
}

// The members of a document: format, target, title, versions, options, groups, storage.
constexpr std::size_t kOptionsAt = 4;
constexpr std::size_t kGroupsAt = 5;

std::string documentWith(const std::string &options, const std::string &groups)
{
    return R"({"hyprconfigSchema": 1, "target": "shell", "title": "Shell",
               "versions": {"min": "1.0.0", "max": "2.0.0"}, "options": {)" +
           options + R"(}, "groups": [)" + groups + R"(], "storage": {"bindings": {}}})";
}

// One page with one section that lists `ids`.
std::string onePage(const std::vector<std::string> &ids)
{
    std::string list;
    for (const std::string &id : ids) {
        list += (list.empty() ? "\"" : ", \"") + id + '"';
    }
    return R"({"id": "p", "title": "P", "sections": [{"id": "s", "options": [)" + list + "]}]}";
}

std::variant<Catalog, SchemaError> read(const std::string &text)
{
    return parseCatalog(parsed(text));
}

Catalog catalogOf(const std::string &text)
{
    auto result = read(text);
    if (auto *catalog = std::get_if<Catalog>(&result)) {
        return std::move(*catalog);
    }
    qFatal("document rejected in test: %s", text.c_str());
}

const Condition &whenOf(const Option &option)
{
    if (!option.when) {
        qFatal("no condition on %s", option.id.c_str());
    }
    return *option.when;
}

const Deprecation &deprecationOf(const Option &option)
{
    if (!option.deprecation) {
        qFatal("no deprecation on %s", option.id.c_str());
    }
    return *option.deprecation;
}

bool isError(const std::string &text, SchemaErrorCode code, std::size_t member, const Path &path)
{
    const auto result = read(text);
    const auto *failure = std::get_if<SchemaError>(&result);
    return failure != nullptr && failure->code == code && failure->member == member &&
           failure->path == path;
}

// The error of a file whose only faulty option is `b`, a boolean with `keyword` as its fourth
// member. Options `a` (boolean), `n` (integer) and `e` (an enum) are there to be named.
struct KeywordError
{
    SchemaErrorCode code;
    std::size_t member;
    Path path; // inside the option
};

std::string withKeyword(const std::string &keyword)
{
    return documentWith(R"("a": {"type": "boolean", "title": "A", "default": true},
        "n": {"type": "integer", "title": "N", "default": 1},
        "e": {"type": "string", "enum": ["x", "y"], "x-enumLabels": ["X", "Y"], "title": "E",
              "default": "x"},
        "b": {"type": "boolean", "title": "B", "default": true, )" +
                            keyword + "}",
                        onePage({"a", "n", "e", "b"}));
}

std::optional<KeywordError> keywordError(const std::string &keyword)
{
    const auto result = read(withKeyword(keyword));
    const auto *failure = std::get_if<SchemaError>(&result);
    if (failure == nullptr || failure->path.size() < 2 || failure->path[0] != kOptionsAt ||
        failure->path[1] != 3) {
        return std::nullopt;
    }
    return KeywordError{
        .code = failure->code,
        .member = failure->member,
        .path = {failure->path.begin() + 2, failure->path.end()},
    };
}

bool isKeywordError(const std::string &keyword, SchemaErrorCode code, std::size_t member = 3,
                    const Path &path = {})
{
    const std::optional<KeywordError> failure = keywordError(keyword);
    return failure && failure->code == code && failure->member == member && failure->path == path;
}

class TestSchemaCatalog : public QObject
{
    Q_OBJECT

  private slots:
    void exampleSchema();
    void document();
    void rootKeywords();
    void defaultsOfRootKeywords();
    void badRootKeywords_data();
    void badRootKeywords();
    void conditions();
    void badConditions();
    void conditionsThroughReferences();
    void pages();
    void badPages();
    void optionLimit();
    void longChainOfConditions();
    void manyConditions();
};

} // namespace

void TestSchemaCatalog::exampleSchema()
{
    const std::filesystem::path path =
        std::filesystem::path(HYPRCONFIG_TEST_DATA_DIR) / "schemas" / "example_shell" / "1.0.json";
    const auto file = json::readFile(path, json::schemaFileLimits.maxBytes);
    QVERIFY(std::holds_alternative<std::string>(file));
    const Catalog catalog = catalogOf(std::get<std::string>(file));

    QCOMPARE(catalog.target, std::string("example_shell"));
    QCOMPARE(catalog.versions.min(), (Version{.major = 1, .minor = 0, .patch = 0}));
    QVERIFY(!catalog.versions.max());
    QVERIFY(catalog.definitions.find("gradient") != nullptr);

    std::size_t placed = 0;
    for (const Page &page : catalog.pages) {
        for (const Section &section : page.sections) {
            placed += section.options.size();
        }
    }
    QCOMPARE(placed, catalog.options.size());
    for (const Option &option : catalog.options) {
        QCOMPARE(catalog.find(option.id), &option);
    }
    QCOMPARE(catalog.find("panel.nope"), nullptr);
    QCOMPARE(catalog.find(""), nullptr);

    const Option *height = catalog.find("panel.height");
    QVERIFY(height != nullptr && height->global && height->monitor);
    QCOMPARE(whenOf(*height).kind, Condition::Kind::All);
    QCOMPARE(catalog.options[whenOf(*height).children.at(1).option].id,
             std::string("panel.position"));

    const Option *autohide = catalog.find("panel.autohide");
    QVERIFY(autohide != nullptr);
    const std::size_t replacement = deprecationOf(*autohide).replacement.value_or(0);
    QCOMPARE(catalog.options[replacement].id, std::string("panel.visibility"));
}

void TestSchemaCatalog::document()
{
    QVERIFY(isError("[]", NotAnObject, kNoMember, {}));
    QVERIFY(isError("{}", MissingKeyword, kNoMember, {}));

    // A file of another format is refused as such, whatever else it holds.
    QVERIFY(isError(R"({"new": 1, "hyprconfigSchema": 2})", UnsupportedFormat, 1, {}));
    QVERIFY(isError(R"({"hyprconfigSchema": "1"})", UnsupportedFormat, 0, {}));
    QVERIFY(isError(R"({"hyprconfigSchema": 1.5})", UnsupportedFormat, 0, {}));

    // No option and no page is an empty catalog.
    const Catalog empty = catalogOf(documentWith("", ""));
    QVERIFY(empty.options.empty() && empty.pages.empty());
    QCOMPARE(empty.title, std::string("Shell"));
    QCOMPARE(empty.versions.max(), (Version{.major = 2, .minor = 0, .patch = 0}));

    QVERIFY(isError(documentWith(R"("a": 1)", ""), NotAnObject, kNoMember, {kOptionsAt, 0}));
    QVERIFY(isError(documentWith(R"("a": {"type": "array"})", ""), MissingKeyword, kNoMember,
                    {kOptionsAt, 0}));
}

void TestSchemaCatalog::rootKeywords()
{
    const Catalog catalog = catalogOf(withKeyword(
        R"("deprecated": true, "x-scopes": ["monitor"], "x-apply": "restart",
           "x-keywords": ["one", "two"], "x-advanced": true, "x-sensitive": true,
           "x-defaultFromTarget": true, "x-since": "1.1.0", "x-until": "1.2.0",
           "x-deprecation": {"message": "Old.\nUse A.", "replacement": "a"},
           "x-when": {"option": "a", "equals": false}, "x-whenHint": "Only\nwithout A.")"));
    const Option *b = catalog.find("b");
    QVERIFY(b != nullptr);
    QVERIFY(!b->global && b->monitor);
    QCOMPARE(b->apply, ApplyMode::Restart);
    QCOMPARE(b->searchWords, (std::vector<std::string>{"one", "two"}));
    QVERIFY(b->advanced && b->sensitive && b->defaultFromTarget);
    QCOMPARE(b->since, (Version{.major = 1, .minor = 1, .patch = 0}));
    QCOMPARE(b->until, (Version{.major = 1, .minor = 2, .patch = 0}));
    QVERIFY(b->value.scalar.deprecated);
    QCOMPARE(deprecationOf(*b).message, std::string("Old.\nUse A."));
    QCOMPARE(deprecationOf(*b).replacement, std::size_t{0});
    const Condition &when = whenOf(*b);
    QCOMPARE(when.kind, Condition::Kind::Equals);
    QCOMPARE(when.option, std::size_t{0});
    QCOMPARE(when.values.size(), std::size_t{1});
    QVERIFY(when.values[0].kind() == json::Kind::Boolean && !when.values[0].boolean());
    QCOMPARE(b->whenHint, std::string("Only\nwithout A."));

    // Both fields of `x-deprecation` are optional.
    const Catalog bare = catalogOf(withKeyword(R"("deprecated": true, "x-deprecation": {})"));
    QVERIFY(!deprecationOf(bare.options[3]).replacement);
}

void TestSchemaCatalog::defaultsOfRootKeywords()
{
    const Catalog catalog = catalogOf(withKeyword(R"("readOnly": true)"));
    const Option &b = catalog.options[3];
    QVERIFY(b.global && !b.monitor);
    QCOMPARE(b.apply, ApplyMode::Live);
    QVERIFY(!b.advanced && !b.sensitive && !b.defaultFromTarget);
    QVERIFY(!b.when && !b.since && !b.until && !b.deprecation && b.searchWords.empty());
    QVERIFY(b.whenHint.empty());
}

// The node readers let the eleven root keywords through with any value (findKeywords()): each one
// is refused here when its value is of the wrong kind.
void TestSchemaCatalog::badRootKeywords_data()
{
    QTest::addColumn<QByteArray>("keyword");
    for (const char *keyword : {
             "x-scopes",
             "x-apply",
             "x-when",
             "x-whenHint",
             "x-keywords",
             "x-advanced",
             "x-sensitive",
             "x-defaultFromTarget",
             "x-since",
             "x-until",
             "x-deprecation",
         }) {
        QTest::newRow(keyword) << QByteArray(keyword);
    }
}

void TestSchemaCatalog::badRootKeywords()
{
    QFETCH(const QByteArray, keyword);
    for (const char *value : {
             "null",
             "5",
             "1.5",
             "[[]]",
             "[5]",
             "[null]",
             "{\"x\": 1}",
             "\"os.exit\"",
             "[\"os.exit\", {}]",
         }) {
        const std::string member = '"' + keyword.toStdString() + "\": " + value;
        QVERIFY2(keywordError(member), member.c_str());
    }
    if (keyword != "x-advanced" && keyword != "x-sensitive" && keyword != "x-defaultFromTarget") {
        QVERIFY(keywordError('"' + keyword.toStdString() + "\": true"));
    }
}

void TestSchemaCatalog::conditions()
{
    const Catalog catalog = catalogOf(withKeyword(
        R"("x-when": {"any": [{"in": ["y", "x"], "option": "e"},
                              {"all": [{"option": "n", "notEquals": 2.0}]}]})"));
    const Condition &when = whenOf(catalog.options[3]);
    QCOMPARE(when.kind, Condition::Kind::Any);
    QCOMPARE(when.children.size(), std::size_t{2});
    // The operator may come before `option`.
    QCOMPARE(when.children[0].kind, Condition::Kind::In);
    QCOMPARE(when.children[0].option, std::size_t{2});
    QCOMPARE(when.children[0].values.size(), std::size_t{2});
    QCOMPARE(when.children[0].values[0].string(), "y"sv);
    QCOMPARE(when.children[1].kind, Condition::Kind::All);
    QCOMPARE(when.children[1].children[0].kind, Condition::Kind::NotEquals);
    QCOMPARE(when.children[1].children[0].values[0].integer(), 2);
}

void TestSchemaCatalog::badConditions()
{
    QVERIFY(isKeywordError(R"("x-when": 5)", NotAnObject, kNoMember, {3}));
    QVERIFY(isKeywordError(R"("x-when": {})", MissingKeyword, kNoMember, {3}));
    QVERIFY(
        isKeywordError(R"("x-when": {"equals": 1, "in": [1]})", MissingKeyword, kNoMember, {3}));
    QVERIFY(isKeywordError(R"("x-when": {"option": 1, "equals": 1})", WrongKeywordType, 0, {3}));
    QVERIFY(isKeywordError(R"("x-when": {"option": "n", "in": 1})", WrongKeywordType, 1, {3}));
    QVERIFY(
        isKeywordError(R"("x-when": {"option": "n", "equals": [1]})", BadConditionValue, 1, {3}));
    QVERIFY(
        isKeywordError(R"("x-when": {"option": "n", "equals": null})", BadConditionValue, 1, {3}));
    QVERIFY(isKeywordError(R"("x-when": {"option": "a", "equals": "true"})", BadConditionValue, 1,
                           {3}));
    QVERIFY(
        isKeywordError(R"("x-when": {"option": "e", "equals": "X"})", BadConditionValue, 1, {3}));
    QVERIFY(isKeywordError(R"("x-when": {"all": {"option": "a", "equals": true}})",
                           WrongKeywordType, 0, {3}));
    QVERIFY(isKeywordError(R"("x-when": {"all": [{"option": "a", "equals": true}], "option": "a"})",
                           ConflictingKeywords, kNoMember, {3}));
    QVERIFY(isKeywordError(R"("x-when": {"any": [{"option": "a", "equals": true}, 7]})",
                           NotAnObject, kNoMember, {3, 0, 1}));
    QVERIFY(isKeywordError(R"("x-when": {"option": "b", "equals": true})", ConditionCycle));

    // Both are wrong; a list longer than the enum is refused before its values are compared.
    QVERIFY(isKeywordError(R"("x-when": {"option": "e", "in": ["x", "x"]})", Repeated, 1, {3}));
    QVERIFY(isKeywordError(R"("x-when": {"option": "e", "in": ["x", "y", "x"]})", BadConditionValue,
                           1, {3}));

    // An option that only depends on a cycle comes after the cycle in the file, so the cycle is
    // reported.
    const std::string cycle =
        documentWith(R"("a": {"type": "boolean", "title": "A", "default": true},
            "b": {"type": "boolean", "title": "B", "default": true,
                  "x-when": {"option": "c", "equals": true}},
            "c": {"type": "boolean", "title": "C", "default": true,
                  "x-when": {"any": [{"option": "a", "equals": true},
                                     {"option": "b", "equals": true}]}},
            "d": {"type": "boolean", "title": "D", "default": true,
                  "x-when": {"option": "c", "equals": true}})",
                     onePage({"a", "b", "c", "d"}));
    QVERIFY(isError(cycle, ConditionCycle, 3, {kOptionsAt, 1}));
}

// The type and the `enum` of an option may come from `$defs`.
void TestSchemaCatalog::conditionsThroughReferences()
{
    const auto text = [](const std::string &value) {
        return R"({"hyprconfigSchema": 1, "target": "shell", "title": "Shell",
            "versions": {"min": "1.0.0", "max": null},
            "$defs": {"side": {"type": "string", "enum": ["l", "r"], "x-enumLabels": ["L", "R"]}},
            "options": {"a": {"$ref": "#/$defs/side", "title": "A", "default": "l"},
                        "b": {"type": "boolean", "title": "B", "default": true,
                              "x-when": {"option": "a", "equals": )" +
               value + R"(}}},
            "groups": [)" +
               onePage({"a", "b"}) + R"(], "storage": {}})";
    };
    const Catalog catalog = catalogOf(text(R"("r")"));
    QCOMPARE(whenOf(catalog.options[1]).option, std::size_t{0});
    QVERIFY(isError(text(R"("x")"), BadConditionValue, 1, {5, 1, 3}));
    QVERIFY(isError(text("1"), BadConditionValue, 1, {5, 1, 3}));
}

void TestSchemaCatalog::pages()
{
    const std::string options = R"("a": {"type": "boolean", "title": "A", "default": true},
        "b": {"type": "boolean", "title": "B", "default": true},
        "c": {"type": "boolean", "title": "C", "default": true})";
    const Catalog catalog = catalogOf(documentWith(
        options,
        R"({"id": "x", "title": "X", "description": "Dx", "icon": "panel", "sections": [
               {"id": "s", "title": "S", "description": "Ds", "options": ["c", "a"]}]},
           {"id": "y.z", "title": "Y", "sections": [{"id": "s", "options": ["b"]}]})"));
    // In file order, not by id; a section id may repeat on another page.
    QCOMPARE(catalog.pages.size(), std::size_t{2});
    const Page &x = catalog.pages[0];
    QCOMPARE(x.id, std::string("x"));
    QCOMPARE(x.title, std::string("X"));
    QCOMPARE(x.description, std::string("Dx"));
    QCOMPARE(x.icon, std::string("panel"));
    QCOMPARE(x.sections.at(0).title, std::string("S"));
    QCOMPARE(x.sections.at(0).description, std::string("Ds"));
    QCOMPARE(x.sections.at(0).options, (std::vector<std::size_t>{2, 0}));
    QCOMPARE(catalog.pages[1].id, std::string("y.z"));
    QVERIFY(catalog.pages[1].icon.empty() && catalog.pages[1].sections.at(0).title.empty());
}

void TestSchemaCatalog::badPages()
{
    const std::string option = R"("a": {"type": "boolean", "title": "A", "default": true})";
    const auto fails = [&option](const std::string &groups, SchemaErrorCode code,
                                 std::size_t member, Path path) {
        path.insert(path.begin(), kGroupsAt);
        return isError(documentWith(option, groups), code, member, path);
    };
    QVERIFY(fails("5", NotAnObject, kNoMember, {0}));
    QVERIFY(fails(R"({"id": "P", "title": "P", "sections": []})", BadKeywordValue, 0, {0}));
    QVERIFY(fails(R"({"id": 5, "title": "P", "sections": []})", WrongKeywordType, 0, {0}));
    QVERIFY(
        fails(R"({"id": "p", "title": "P", "sections": [[]]})", NotAnObject, kNoMember, {0, 2, 0}));
    QVERIFY(fails(R"({"id": "p", "title": "P", "sections": [{"id": "s", "options": [5]}]})",
                  WrongKeywordType, 0, {0, 2, 0, 1}));
    QVERIFY(fails(R"({"id": "p", "title": "P", "sections": [{"id": "s s", "options": ["a"]}]})",
                  BadKeywordValue, 0, {0, 2, 0}));
    QVERIFY(fails(R"({"id": "p", "title": "P", "sections": [
                         {"id": "s", "description": "</b>", "options": ["a"]}]})",
                  BadText, 1, {0, 2, 0}));
    QVERIFY(fails(R"({"id": "p", "title": "P", "sections": [{"id": "s", "options": ["a", "a"]}]})",
                  Repeated, 1, {0, 2, 0, 1}));
    QVERIFY(fails(onePage({"a"}) + "," + onePage({"b"}), UnknownOption, 0, {1, 2, 0, 1}));
    QVERIFY(isError(documentWith(option, ""), NotInASection, 0, {kOptionsAt}));

    const std::string two = option + R"(, "b": {"type": "boolean", "title": "B", "default": true})";
    QVERIFY(isError(documentWith(two, onePage({"a"}) + "," + onePage({"b"})), Repeated, 1,
                    {kGroupsAt}));
}

namespace {

// Booleans `o0`, `o1`, … up to `count`, each with `keywords(i)` after its default.
template <typename Keywords> std::string manyOptions(std::size_t count, Keywords keywords)
{
    std::string options;
    std::vector<std::string> ids;
    for (std::size_t i = 0; i < count; ++i) {
        ids.push_back("o" + std::to_string(i));
        options += (i > 0 ? ",\"" : "\"") + ids.back() +
                   R"(":{"type":"boolean","title":"T","default":true)" + keywords(i) + "}";
    }
    return documentWith(options, onePage(ids));
}

std::string dependsOn(std::size_t i)
{
    return R"({"option":"o)" + std::to_string(i) + R"(","equals":true})";
}

} // namespace

void TestSchemaCatalog::optionLimit()
{
    const auto none = [](std::size_t) { return std::string(); };
    QCOMPARE(catalogOf(manyOptions(5000, none)).options.size(), std::size_t{5000});
    QVERIFY(isError(manyOptions(5001, none), BadKeywordValue, kOptionsAt, {}));
}

// Every option depends on the next one, and the last on none: no recursion over the chain, and no
// work that grows with its square.
void TestSchemaCatalog::longChainOfConditions()
{
    constexpr std::size_t count = 5000;
    const auto next = [](std::size_t i) {
        return i + 1 < count ? R"(,"x-when":)" + dependsOn(i + 1) : std::string();
    };
    QElapsedTimer timer;
    timer.start();
    QCOMPARE(catalogOf(manyOptions(count, next)).options.size(), count);
    const auto around = [](std::size_t i) { return R"(,"x-when":)" + dependsOn((i + 1) % count); };
    QVERIFY(isError(manyOptions(count, around), ConditionCycle, 3, {kOptionsAt, 0}));
    QVERIFY2(timer.elapsed() < 10'000, "reading a long chain of conditions is slow");
}

// One option with as many conditions as a file can hold.
void TestSchemaCatalog::manyConditions()
{
    std::string list = dependsOn(0);
    for (std::size_t i = 1; i < 50'000; ++i) {
        list += ',' + dependsOn(i % 100);
    }
    const auto last = [&list](std::size_t i) {
        return i == 100 ? R"(,"x-when":{"all":[)" + list + "]}" : std::string();
    };
    QElapsedTimer timer;
    timer.start();
    const Catalog catalog = catalogOf(manyOptions(101, last));
    QCOMPARE(whenOf(catalog.options[100]).children.size(), std::size_t{50'000});
    QVERIFY2(timer.elapsed() < 10'000, "reading many conditions is slow");
}

QTEST_GUILESS_MAIN(TestSchemaCatalog)
#include "tst_schemacatalog.moc"
