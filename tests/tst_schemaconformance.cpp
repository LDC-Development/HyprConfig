#include "core/issue.h"
#include "core/json.h"
#include "core/valuecheck.h"
#include "core/valueschema.h"

#include <cstddef>
#include <filesystem>
#include <optional>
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

json::Value readCases(const char *name)
{
    const std::filesystem::path path =
        std::filesystem::path(HYPRCONFIG_TEST_DATA_DIR) / "schemas" / "conformance" / name;
    const auto file = json::readFile(path, kCaseFileLimits.maxBytes);
    const auto *bytes = std::get_if<std::string>(&file);
    if (bytes == nullptr) {
        return {};
    }
    auto result = json::parse(*bytes, kCaseFileLimits);
    auto *value = std::get_if<json::Value>(&result);
    return value != nullptr ? std::move(*value) : json::Value{};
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

class TestSchemaConformance : public QObject
{
    Q_OBJECT

    json::Value m_json = readCases("json.json");
    json::Value m_nodes = readCases("nodes.json");
    json::Value m_values = readCases("values.json");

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
