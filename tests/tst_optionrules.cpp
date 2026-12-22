// Tests for when an option exists and when it has an effect (core/optionrules.h).

#include "core/json.h"
#include "core/optionrules.h"
#include "core/schemacatalog.h"
#include "core/schemasyntax.h"

#include <cstddef>
#include <optional>
#include <QByteArray>
#include <QTest>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

using namespace hyprconfig::core;
using namespace hyprconfig::core::schema;

namespace {

json::Value parseJson(const QByteArray &text)
{
    auto read =
        json::parse(std::string_view(text.constData(), static_cast<std::size_t>(text.size())),
                    json::schemaFileLimits);
    auto *value = std::get_if<json::Value>(&read);
    if (value == nullptr) {
        qFatal("the test has invalid JSON");
    }
    return std::move(*value);
}

// Four options to depend on, and `last`, with `keywords` after its title.
Catalog catalogWith(const QByteArray &keywords)
{
    const QByteArray text =
        R"({"hyprconfigSchema":1,"target":"test_shell","title":"Test",)"
        R"("versions":{"min":"1.0.0","max":null},"groups":[{"id":"page","title":"Page","sections":)"
        R"([{"id":"main","options":["on","side","size","ratio","last"]}]}],"options":{)"
        R"("on":{"type":"boolean","default":true,"title":"On"},)"
        R"("side":{"type":"string","enum":["Left","Right"],"x-enumLabels":["Left","Right"],)"
        R"("x-enumCaseInsensitive":true,"default":"Left","title":"Side"},)"
        R"("size":{"type":"integer","default":1,"title":"Size"},)"
        R"("ratio":{"type":"number","default":0.5,"title":"Ratio"},)"
        R"("last":{"type":"boolean","default":true,"title":"Last")" +
        keywords + R"(}},"storage":{"bindings":{},"migrations":[]}})";
    auto read = parseCatalog(parseJson(text));
    auto *catalog = std::get_if<Catalog>(&read);
    if (catalog == nullptr) {
        qFatal("the test schema is not valid");
    }
    return std::move(*catalog);
}

const Condition &conditionOf(const Catalog &catalog)
{
    const std::optional<Condition> &when = catalog.options.back().when;
    if (!when) {
        qFatal("the test option has no condition");
    }
    return *when;
}

class TestOptionRules : public QObject
{
    Q_OBJECT

  private slots:
    void condition_data();
    void condition();
    void optionsOfACondition();
    void versions_data();
    void versions();
};

void TestOptionRules::condition_data()
{
    QTest::addColumn<QByteArray>("when");
    QTest::addColumn<QByteArray>("values"); // of on, side, size and ratio
    QTest::addColumn<bool>("holds");

    const QByteArray plain = R"([true,"Left",1,0.5])";
    const QByteArray equals = R"({"option":"on","equals":true})";
    const QByteArray left = R"({"option":"side","equals":"Left"})";
    const QByteArray one = R"({"option":"size","equals":1})";

    QTest::newRow("equals") << equals << plain << true;
    QTest::newRow("equals, another value")
        << equals << QByteArray(R"([false,"Left",1,0.5])") << false;
    QTest::newRow("notEquals") << QByteArray(R"({"option":"size","notEquals":2})") << plain << true;
    QTest::newRow("notEquals, the same value")
        << QByteArray(R"({"option":"size","notEquals":1})") << plain << false;
    QTest::newRow("in") << QByteArray(R"({"option":"size","in":[3,1]})") << plain << true;
    QTest::newRow("in, not listed")
        << QByteArray(R"({"option":"size","in":[3,4]})") << plain << false;
    QTest::newRow("1 is 1.0") << one << QByteArray(R"([true,"Left",1.0,0.5])") << true;
    QTest::newRow("a fraction") << QByteArray(R"({"option":"ratio","equals":0.5})") << plain
                                << true;

    // A value from the user's file can have another case, or another type.
    QTest::newRow("another case") << left << QByteArray(R"([true,"lEFT",1,0.5])") << true;
    QTest::newRow("notEquals, another case")
        << QByteArray(R"({"option":"side","notEquals":"Left"})")
        << QByteArray(R"([true,"left",1,0.5])") << false;
    QTest::newRow("a text is not a boolean")
        << equals << QByteArray(R"(["true","Left",1,0.5])") << false;
    QTest::newRow("true is not 1") << one << QByteArray(R"([true,"Left",true,0.5])") << false;

    const QByteArray no = R"({"option":"size","equals":9})";
    QTest::newRow("all") << QByteArray(R"({"all":[)" + equals + "," + left + "]}") << plain << true;
    QTest::newRow("all, one does not")
        << QByteArray(R"({"all":[)" + equals + "," + no + "]}") << plain << false;
    QTest::newRow("any, the last one does")
        << QByteArray(R"({"any":[)" + no + "," + left + "]}") << plain << true;
    QTest::newRow("any, none does")
        << QByteArray(R"({"any":[)" + no + "," + no + "]}") << plain << false;
    QTest::newRow("any inside all")
        << QByteArray(R"({"all":[)" + equals + R"(,{"any":[)" + no + "," + left + "]}]}") << plain
        << true;
    QTest::newRow("all inside any")
        << QByteArray(R"({"any":[)" + no + R"(,{"all":[)" + equals + "," + no + "]}]}") << plain
        << false;
}

void TestOptionRules::condition()
{
    QFETCH(const QByteArray, when);
    QFETCH(const QByteArray, values);
    QFETCH(const bool, holds);

    const Catalog catalog = catalogWith(R"(,"x-when":)" + when);
    const json::Value effective = parseJson(values);
    const auto value = [&effective](std::size_t option) -> const json::Value & {
        return effective.items()[option];
    };
    QCOMPARE(conditionHolds(catalog, conditionOf(catalog), value), holds);
}

void TestOptionRules::optionsOfACondition()
{
    const Catalog catalog = catalogWith(
        R"(,"x-when":{"any":[{"option":"size","equals":1},{"all":[{"option":"on","equals":true},)"
        R"({"option":"size","notEquals":3}]},{"option":"side","equals":"Left"}]})");
    QCOMPARE(optionsIn(conditionOf(catalog)), (std::vector<std::size_t>{2, 0, 1}));

    const Catalog leaf = catalogWith(R"(,"x-when":{"option":"ratio","equals":1})");
    QCOMPARE(optionsIn(conditionOf(leaf)), std::vector<std::size_t>{3});
}

void TestOptionRules::versions_data()
{
    QTest::addColumn<QByteArray>("keywords");
    QTest::addColumn<QByteArray>("version");
    QTest::addColumn<bool>("exists");

    const QByteArray since = R"(,"x-since":"1.2.0")";
    const QByteArray until = R"(,"x-until":"1.5.0")";
    QTest::newRow("no range") << QByteArray() << QByteArray("9.0.0") << true;
    QTest::newRow("before since") << since << QByteArray("1.1.9") << false;
    QTest::newRow("at since") << since << QByteArray("1.2.0") << true;
    QTest::newRow("before until") << until << QByteArray("1.4.99") << true;
    QTest::newRow("at until") << until << QByteArray("1.5.0") << false;
    QTest::newRow("between") << since + until << QByteArray("1.3.0") << true;
    QTest::newRow("after both") << since + until << QByteArray("1.10.0") << false;
}

void TestOptionRules::versions()
{
    QFETCH(const QByteArray, keywords);
    QFETCH(const QByteArray, version);
    QFETCH(const bool, exists);

    const std::optional<Version> parsed = parseVersion(version.toStdString());
    QVERIFY(parsed.has_value());
    QCOMPARE(existsIn(catalogWith(keywords).options.back(), parsed.value_or(Version{})), exists);
}

} // namespace

QTEST_GUILESS_MAIN(TestOptionRules)
#include "tst_optionrules.moc"
