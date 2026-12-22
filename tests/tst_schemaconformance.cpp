#include "core/json.h"
#include "core/valueschema.h"

#include <cstddef>
#include <filesystem>
#include <QTest>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

// The conformance cases the core shares with tools/check_schemas.py
// (tests/data/schemas/conformance/README.md): both must give the same answers.

namespace json = hyprconfig::core::json;
namespace schema = hyprconfig::core::schema;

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

// Whether the core accepts the case's `node`, with its `defs`.
bool acceptsNode(const json::Value &testCase)
{
    schema::Definitions definitions;
    if (const json::Value *defs = testCase.find("defs")) {
        auto parsed = schema::parseDefinitions(*defs);
        auto *read = std::get_if<schema::Definitions>(&parsed);
        if (read == nullptr) {
            return false;
        }
        definitions = std::move(*read);
    }
    const schema::NodeContext context{.optionRoot = flagOf(testCase, "root")};
    const auto parsed = schema::parseValueSchema(*testCase.find("node"), context, definitions);
    return std::holds_alternative<schema::ValueSchema>(parsed);
}

class TestSchemaConformance : public QObject
{
    Q_OBJECT

    json::Value m_json = readCases("json.json");
    json::Value m_nodes = readCases("nodes.json");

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
        QCOMPARE(acceptsNode(testCase), flagOf(testCase, "valid"));
    }
};

} // namespace

QTEST_GUILESS_MAIN(TestSchemaConformance)
#include "tst_schemaconformance.moc"
