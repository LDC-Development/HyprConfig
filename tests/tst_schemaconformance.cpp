#include "core/issue.h"
#include "core/json.h"
#include "core/schemabindings.h"
#include "core/schemacatalog.h"
#include "core/schemamigrations.h"
#include "core/valuecheck.h"
#include "core/valueschema.h"

#include <cstddef>
#include <filesystem>
#include <optional>
#include <QByteArray>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocale>
#include <QString>
#include <QTest>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

// The conformance cases the core shares with tools/check_schemas.py
// (tests/data/schemas/conformance/README.md): both must give the same answers.

namespace json = hyprconfig::core::json;
namespace schema = hyprconfig::core::schema;
using hyprconfig::core::Issue;
using hyprconfig::core::issueCodeName;
using hyprconfig::core::ValuePathStep;

namespace {

// The case files hold nodes that nest up to the contract's own limit, a few levels down.
constexpr json::Limits kCaseFileLimits{.maxBytes = std::size_t{1024} * 1024, .maxDepth = 64};

// A file of tests/data/schemas/, or null when it cannot be read.
json::Value readData(const std::filesystem::path &name)
{
    const std::filesystem::path path =
        std::filesystem::path(HYPRCONFIG_TEST_DATA_DIR) / "schemas" / name;
    const auto file = json::readFile(path, kCaseFileLimits.maxBytes);
    const auto *bytes = std::get_if<std::string>(&file);
    if (bytes == nullptr) {
        return {};
    }
    auto result = json::parse(*bytes, kCaseFileLimits);
    auto *value = std::get_if<json::Value>(&result);
    return value != nullptr ? std::move(*value) : json::Value{};
}

json::Value readCases(const char *name)
{
    return readData(std::filesystem::path("conformance") / name);
}

std::string_view textOf(const json::Value &object, std::string_view key)
{
    const json::Value *value = object.find(key);
    return value != nullptr ? value->string() : std::string_view{};
}

bool flagOf(const json::Value &object, std::string_view key)
{
    const json::Value *value = object.find(key);
    return value != nullptr && value->boolean();
}

// The case's `node`, read with its `defs`; nothing when the core refuses either.
std::optional<schema::ValueSchema> readNode(const json::Value &testCase)
{
    schema::Definitions definitions;
    if (const json::Value *defs = testCase.find("defs")) {
        auto parsed = schema::parseDefinitions(*defs);
        auto *read = std::get_if<schema::Definitions>(&parsed);
        if (read == nullptr) {
            return std::nullopt;
        }
        definitions = std::move(*read);
    }
    const schema::NodeContext context{.optionRoot = flagOf(testCase, "root")};
    auto parsed = schema::parseValueSchema(*testCase.find("node"), context, definitions);
    auto *node = std::get_if<schema::ValueSchema>(&parsed);
    return node != nullptr ? std::optional(std::move(*node)) : std::nullopt;
}

// Whether the node's default, if it has one, passes validateValue(). The parser has checked it on
// its own, so both checks must agree.
bool defaultIsValid(const schema::ValueSchema &node)
{
    // A scalar keeps its annotations in `scalar`.
    const std::optional<json::Value> &value = node.kind == schema::ValueSchema::Kind::Scalar
                                                  ? node.scalar.defaultValue
                                                  : node.defaultValue;
    return !value || schema::validateValue(node, *value).empty();
}

// "/a/2: WrongType", one per line: the issues as text, so a failure shows what differs.
std::string line(std::span<const ValuePathStep> path, std::string_view code)
{
    std::string text;
    for (const ValuePathStep &step : path) {
        const auto *key = std::get_if<std::string>(&step);
        text += '/' + (key != nullptr ? *key : std::to_string(std::get<std::size_t>(step)));
    }
    return text + ": " + std::string(code) + '\n';
}

// A string as JSON text.
std::string jsonString(std::string_view text)
{
    const QJsonArray array{QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size()))};
    const QByteArray json = QJsonDocument(array).toJson(QJsonDocument::Compact);
    return json.sliced(1, json.size() - 2).toStdString(); // without the [ ]
}

// The JSON pointer of the member or item `step` of what `pointer` leads to.
std::string childPointer(std::string pointer, std::string_view step)
{
    pointer += '/';
    pointer += step;
    return pointer;
}

// Writes a document back as JSON text with the changes of a case (documents.json): what it sets and
// what it removes, both by JSON pointer.
class Changed
{
  public:
    explicit Changed(const json::Value &testCase)
        : m_set(testCase.find("set")), m_remove(testCase.find("remove"))
    {
    }

    // NOLINTNEXTLINE(misc-no-recursion)
    [[nodiscard]] std::string write(const json::Value &value, const std::string &pointer) const
    {
        switch (value.kind()) {
        case json::Kind::Null:
            return "null";
        case json::Kind::Boolean:
            return value.boolean() ? "true" : "false";
        case json::Kind::Integer:
            return std::to_string(value.integer().value_or(0));
        case json::Kind::Number:
            return QByteArray::number(value.number(), 'g', QLocale::FloatingPointShortest)
                .toStdString();
        case json::Kind::String:
            return jsonString(value.string());
        case json::Kind::Array:
            return '[' + writeItems(value, pointer) + ']';
        case json::Kind::Object:
            return '{' + writeMembers(value, pointer) + '}';
        }
        return {};
    }

  private:
    // NOLINTNEXTLINE(misc-no-recursion)
    [[nodiscard]] std::string writeItems(const json::Value &array, const std::string &pointer) const
    {
        std::string text;
        for (std::size_t i = 0; i < array.items().size(); ++i) {
            const std::string at = childPointer(pointer, std::to_string(i));
            const json::Value *other = setAt(at);
            text += i > 0 ? "," : "";
            text += write(other != nullptr ? *other : array.items()[i], at);
        }
        return text;
    }

    // NOLINTNEXTLINE(misc-no-recursion)
    [[nodiscard]] std::string writeMembers(const json::Value &object,
                                           const std::string &pointer) const
    {
        std::string text;
        for (const auto &[key, value] : membersAt(object, pointer)) {
            text += text.empty() ? "" : ",";
            text += jsonString(key);
            text += ':';
            text += write(*value, childPointer(pointer, key));
        }
        return text;
    }

    // The object's members with the case's changes: the ones it sets, then the ones it adds.
    [[nodiscard]] std::vector<std::pair<std::string, const json::Value *>>
    membersAt(const json::Value &object, const std::string &pointer) const
    {
        std::vector<std::pair<std::string, const json::Value *>> members;
        for (const auto &[key, value] : object.members()) {
            const std::string at = childPointer(pointer, key);
            if (!isRemoved(at)) {
                const json::Value *other = setAt(at);
                members.emplace_back(key, other != nullptr ? other : &value);
            }
        }
        if (m_set != nullptr) {
            for (const auto &[at, value] : m_set->members()) {
                const std::size_t slash = at.rfind('/');
                const std::string key = at.substr(slash + 1);
                if (at.substr(0, slash) == pointer && object.find(key) == nullptr) {
                    members.emplace_back(key, &value);
                }
            }
        }
        return members;
    }

    [[nodiscard]] const json::Value *setAt(std::string_view pointer) const
    {
        return m_set != nullptr ? m_set->find(pointer) : nullptr;
    }

    [[nodiscard]] bool isRemoved(std::string_view pointer) const
    {
        if (m_remove != nullptr) {
            for (const json::Value &removed : m_remove->items()) {
                if (removed.string() == pointer) {
                    return true;
                }
            }
        }
        return false;
    }

    const json::Value *m_set;
    const json::Value *m_remove;
};

// The place of an error as a JSON pointer.
std::string pointerTo(const json::Value &document, const schema::SchemaError &failure)
{
    std::vector<std::size_t> steps = failure.path;
    if (failure.member != schema::kNoMember) {
        steps.push_back(failure.member);
    }
    std::string pointer;
    const json::Value *value = &document;
    for (const std::size_t step : steps) {
        if (value->kind() == json::Kind::Array) {
            pointer += '/' + std::to_string(step);
            value = &value->items()[step];
        } else {
            pointer += '/' + value->members()[step].key;
            value = &value->members()[step].value;
        }
    }
    return pointer;
}

schema::FileFormat formatOf(std::string_view name)
{
    if (name == "lua") {
        return schema::FileFormat::Lua;
    }
    return name == "toml" ? schema::FileFormat::Toml : schema::FileFormat::Json;
}

// The locations of `example_shell` in locations.json, the same list the checker uses.
std::optional<schema::Locations> readLocations()
{
    const json::Value file = readData("locations.json");
    const json::Value *targets = file.find("targets");
    const json::Value *target = targets != nullptr ? targets->find("example_shell") : nullptr;
    if (target == nullptr) {
        return std::nullopt;
    }
    std::vector<schema::Location> locations;
    for (const auto &[id, fields] : target->members()) {
        const bool monitor = textOf(fields, "scope") == "monitor";
        locations.push_back({
            .id = id,
            .format = formatOf(textOf(fields, "format")),
            .scope = monitor ? schema::Scope::Monitor : schema::Scope::Global,
            .pathRoot = std::string(textOf(fields, "pathRoot")),
        });
    }
    return schema::makeLocations(std::move(locations));
}

// What the core says about a whole document, or nothing when it accepts it.
std::optional<schema::SchemaError> documentError(const json::Value &document,
                                                 const schema::Locations &locations)
{
    const auto catalog = schema::parseCatalog(document);
    if (const auto *failure = std::get_if<schema::SchemaError>(&catalog)) {
        return *failure;
    }
    const auto &options = std::get<schema::Catalog>(catalog);
    const auto bindings = schema::parseBindings(document, options, locations);
    if (const auto *failure = std::get_if<schema::SchemaError>(&bindings)) {
        return *failure;
    }
    const auto migrations = schema::parseMigrations(
        document, options, std::get<std::vector<schema::Binding>>(bindings), locations);
    const auto *failure = std::get_if<schema::SchemaError>(&migrations);
    return failure != nullptr ? std::optional(*failure) : std::nullopt;
}

// The rule of documents.json that the core does not have yet: the name of the folder.
bool isLeftToTheLoader(const json::Value &testCase)
{
    return textOf(testCase, "name") == "a target that is not the folder";
}

class TestSchemaConformance : public QObject
{
    Q_OBJECT

    json::Value m_json = readCases("json.json");
    json::Value m_nodes = readCases("nodes.json");
    json::Value m_values = readCases("values.json");
    json::Value m_documents = readCases("documents.json");

    // One row per case, with its index: a json::Value cannot be copied into a test column.
    static void addRows(const json::Value &file)
    {
        QTest::addColumn<qsizetype>("index");
        const json::Value *cases = file.find("cases");
        QVERIFY2(cases != nullptr, "the case file is missing or not valid");
        const auto all = cases->items();
        QVERIFY(!all.empty());
        for (std::size_t i = 0; i < all.size(); ++i) {
            QTest::newRow(std::string(textOf(all[i], "name")).c_str()) << static_cast<qsizetype>(i);
        }
    }

    static const json::Value &currentCase(const json::Value &file)
    {
        QFETCH(const qsizetype, index);
        return file.find("cases")->items()[static_cast<std::size_t>(index)];
    }

  private slots:
    void jsonText_data() { addRows(m_json); }
    void jsonText()
    {
        const json::Value &testCase = currentCase(m_json);
        const auto parsed = json::parse(textOf(testCase, "text"), json::schemaFileLimits);
        QCOMPARE(std::holds_alternative<json::Value>(parsed), flagOf(testCase, "valid"));
    }

    void valueNode_data() { addRows(m_nodes); }
    void valueNode()
    {
        const json::Value &testCase = currentCase(m_nodes);
        QVERIFY(testCase.find("node") != nullptr);
        const std::optional<schema::ValueSchema> node = readNode(testCase);
        QCOMPARE(node.has_value(), flagOf(testCase, "valid"));
        QVERIFY(!node || defaultIsValid(*node));
    }

    // Every option and `$defs` entry of the schemas in schemas/, as the app reads them.
    void shippedSchemas();

    void value_data() { addRows(m_values); }
    void value()
    {
        const json::Value &testCase = currentCase(m_values);
        const std::optional<schema::ValueSchema> node = readNode(testCase);
        if (!node) {
            QFAIL("the case's node is not valid");
        }
        std::string found;
        for (const Issue &issue : schema::validateValue(*node, *testCase.find("value"))) {
            QVERIFY(issue.optionId.empty());
            found += line(issue.path, issueCodeName(issue.code));
        }
        std::string expected;
        for (const json::Value &issue : testCase.find("issues")->items()) {
            std::vector<ValuePathStep> path;
            for (const json::Value &step : issue.find("path")->items()) {
                if (const auto index = step.integer()) {
                    path.emplace_back(static_cast<std::size_t>(*index));
                } else {
                    path.emplace_back(std::string(step.string()));
                }
            }
            expected += line(path, textOf(issue, "code"));
        }
        QCOMPARE(found, expected);
    }

    void document_data() { addRows(m_documents); }
    void document()
    {
        const json::Value &testCase = currentCase(m_documents);
        const std::string text = Changed(testCase).write(*m_documents.find("base"), "");
        const auto parsed = json::parse(text, json::schemaFileLimits);
        const auto *changed = std::get_if<json::Value>(&parsed);
        QVERIFY(changed != nullptr);
        const std::optional<schema::Locations> locations = readLocations();
        if (!locations) {
            QFAIL("locations.json is missing or not valid");
        }
        const std::optional<schema::SchemaError> failure = documentError(*changed, *locations);
        std::string expected = "none";
        if (!flagOf(testCase, "valid") && !isLeftToTheLoader(testCase)) {
            expected = textOf(testCase, "where");
            if (failure && failure->code == schema::SchemaErrorCode::BadDefault) {
                // The core reports the default as a whole, not the part of it at fault.
                expected.resize(expected.find("/default") + std::string_view("/default").size());
            }
        }
        QCOMPARE(failure ? pointerTo(*changed, *failure) : "none", expected);
    }
};

void TestSchemaConformance::shippedSchemas()
{
    std::size_t files = 0;
    for (const auto &entry :
         std::filesystem::recursive_directory_iterator(HYPRCONFIG_SCHEMAS_DIR)) {
        const std::filesystem::path &path = entry.path();
        if (path.extension() != ".json" || path.parent_path().filename() == "i18n") {
            continue;
        }
        ++files;
        const auto file = json::readFile(path, json::schemaFileLimits.maxBytes);
        const auto *bytes = std::get_if<std::string>(&file);
        QVERIFY2(bytes != nullptr, path.c_str());
        const auto result = json::parse(*bytes, json::schemaFileLimits);
        const auto *document = std::get_if<json::Value>(&result);
        QVERIFY2(document != nullptr, path.c_str());

        schema::Definitions definitions;
        if (const json::Value *defs = document->find("$defs")) {
            auto parsed = schema::parseDefinitions(*defs);
            auto *read = std::get_if<schema::Definitions>(&parsed);
            QVERIFY2(read != nullptr, path.c_str());
            definitions = std::move(*read);
        }
        const json::Value *options = document->find("options");
        QVERIFY2(options != nullptr && !options->members().empty(), path.c_str());
        for (const json::Member &option : options->members()) {
            const auto parsed =
                schema::parseValueSchema(option.value, {.optionRoot = true}, definitions);
            const auto *node = std::get_if<schema::ValueSchema>(&parsed);
            QVERIFY2(node != nullptr, option.key.c_str());
            QVERIFY2(defaultIsValid(*node), option.key.c_str());
        }
    }
    QVERIFY(files > 0);
}

} // namespace

QTEST_GUILESS_MAIN(TestSchemaConformance)
#include "tst_schemaconformance.moc"
