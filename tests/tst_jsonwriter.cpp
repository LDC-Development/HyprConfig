// Tests for writing JSON (core/jsonwriter.h).
//
// QJsonDocument is the reference for the layout, because Caelestia writes its files with it. What
// it cannot keep is checked against our own reader.

#include "core/json.h"
#include "core/jsonwriter.h"

#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <limits>
#include <QByteArray>
#include <QJsonDocument>
#include <QTest>
#include <random>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace json = hyprconfig::core::json;
using json::Value;

namespace {

constexpr json::Limits kLimits{.maxBytes = std::size_t{1024} * 1024, .maxDepth = 64};

Value parsed(std::string_view text)
{
    auto result = json::parse(text, kLimits);
    auto *value = std::get_if<Value>(&result);
    return value != nullptr ? std::move(*value) : Value();
}

Value object(std::initializer_list<std::string> keys)
{
    std::vector<json::Member> members;
    for (const std::string &key : keys) {
        members.push_back({.key = key, .value = Value::fromBoolean(true)});
    }
    return Value::fromMembers(std::move(members)).value_or(Value());
}

Value listOf(Value item)
{
    std::vector<Value> items;
    items.push_back(std::move(item));
    return Value::fromItems(std::move(items));
}

// The text, or nothing at all when it is refused: write() never gives an empty one.
std::string written(const Value &value, const json::Limits &limits = kLimits)
{
    return json::write(value, limits).value_or(std::string());
}

std::string byQt(std::string_view text)
{
    return QJsonDocument::fromJson(QByteArray(text.data(), static_cast<qsizetype>(text.size())))
        .toJson(QJsonDocument::Indented)
        .toStdString();
}

class TestJsonWriter : public QObject
{
    Q_OBJECT

  private slots:
    void writesLikeQt_data()
    {
        QTest::addColumn<QByteArray>("text");
        QTest::newRow("empty object") << QByteArray("{}");
        QTest::newRow("empty list") << QByteArray("[]");
        QTest::newRow("empty ones inside") << QByteArray(R"({"b": {}, "a": [], "c": [[], {}]})");
        QTest::newRow("every kind") << QByteArray(
            R"({"z": null, "y": [true, false], "x": "text", "w": {"b": 1, "a": 2.5}})");
        QTest::newRow("whole numbers") << QByteArray(
            "[0, -1, 5.0, 1e3, 9007199254740991, 9007199254740993, 9223372036854775807,"
            " -9223372036854775808, 9223372036854775808, 1e19, 1e300]");
        QTest::newRow("other numbers") << QByteArray(
            "[0.1, -0.5, 1234567.5, 0.0001, 0.00001, 1e-7, 123456789012.25, 0.30000000000000004,"
            " 1.7976931348623157e308, 2.2250738585072014e-308, 33.333333333333336]");
        // \u0022 is the quote: moc cannot read a raw string that has one after a backslash.
        QTest::newRow("escapes") << QByteArray(
            R"(["\u0022\\\/\b\f\n\r\t", "\u0001\u001f\u007f", "é ☃ 😀", "\u2028", "</script>"])");
        QTest::newRow("keys with escapes") << QByteArray(R"({"a\u0022b": 1, "a\nb": 2, "a b": 3})");
        QTest::newRow("order of keys") << QByteArray(
            R"({"b": 1, "B": 2, "a": 3, "ab": 4, "": 5, "a.b": 6, "é": 7, "_": 8, "10": 9, "9": 1})");
        // UTF-16 would put these the other way round than UTF-8 does.
        QTest::newRow("order above U+FFFF") << QByteArray(
            R"({"\uffee": 1, "\ue000": 2, "😀": 3, "\ud7ff": 4, "x\uffee": 5, "x😀": 6})");
    }
    void writesLikeQt()
    {
        QFETCH(const QByteArray, text);
        const std::string_view source(text.constData(), static_cast<std::size_t>(text.size()));
        const Value value = parsed(source);
        QVERIFY(value.kind() != json::Kind::Null);
        const std::string result = written(value);
        QCOMPARE(result, byQt(source));
        QVERIFY(parsed(result) == value);
        // Writing what was written changes nothing.
        QCOMPARE(written(parsed(result)), result);
    }

    void writesASingleValue()
    {
        QCOMPARE(written(Value::fromBoolean(true)), std::string("true\n"));
        QCOMPARE(written(Value()), std::string("null\n"));
    }

    void keepsTheMarkQtDrops()
    {
        // U+FEFF, also the byte order mark. With it and without it are two keys, and stay two.
        const std::string mark = "\xEF\xBB\xBF";
        const Value value = object({mark + "a", "a"});
        QVERIFY(value.kind() == json::Kind::Object);
        QVERIFY(parsed(written(value)) == value);

        const Value text = listOf(Value::fromString(mark + "text"));
        QVERIFY(parsed(written(text)) == text);
    }

    void refusesWhatCouldNotBeReadAgain()
    {
        using Limits = std::numeric_limits<double>;
        const std::vector<double> numbers{
            Limits::quiet_NaN(),  Limits::infinity(), -Limits::infinity(),
            Limits::denorm_min(), Limits::min() / 2,
        };
        for (const double number : numbers) {
            QCOMPARE(written(listOf(Value::fromNumber(number))), std::string());
        }
        std::vector<std::string> texts{"\xFF", "\xC3", "\xED\xA0\x80", "\xC0\x80"};
        texts.emplace_back("a\0b", 3);
        for (const std::string &text : texts) {
            QCOMPARE(written(listOf(Value::fromString(text))), std::string());
            QCOMPARE(written(object({"a", text})), std::string());
        }
    }

    void keepsToTheLimits()
    {
        Value value = Value::fromInteger(1);
        for (std::size_t depth = 1; depth <= 5; ++depth) {
            value = listOf(std::move(value));
        }
        QVERIFY(json::write(value, {.maxBytes = 1000, .maxDepth = 5}));
        QVERIFY(!json::write(value, {.maxBytes = 1000, .maxDepth = 4}));

        const std::size_t size = written(value).size();
        QVERIFY(json::write(value, {.maxBytes = size, .maxDepth = 5}));
        QVERIFY(!json::write(value, {.maxBytes = size - 1, .maxDepth = 5}));

        // parse() never goes deeper than this, whatever the limits say.
        while (json::write(value, {.maxBytes = 1000000, .maxDepth = 1000})) {
            value = listOf(std::move(value));
        }
        std::size_t depth = 0;
        for (const Value *at = &value; !at->items().empty(); at = at->items().data()) {
            ++depth;
        }
        QCOMPARE(depth, json::maxDepthCeiling + 1);
    }

    void anyDoubleComesBack()
    {
        // Bit patterns from a fixed seed: every run tests the same numbers.
        // NOLINTNEXTLINE(bugprone-random-generator-seed,cert-msc32-c,cert-msc51-cpp)
        std::mt19937_64 random(20261223);
        int tested = 0;
        while (tested < 20000) {
            const std::uint64_t bits = random();
            const auto number = std::bit_cast<double>(bits);
            if (!std::isnormal(number)) {
                continue;
            }
            ++tested;
            const Value value = listOf(Value::fromNumber(number));
            QVERIFY(parsed(written(value)) == value);
        }
    }
};

} // namespace

QTEST_GUILESS_MAIN(TestJsonWriter)

#include "tst_jsonwriter.moc"
