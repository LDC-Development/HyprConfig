// Tests for the colors of a stored value (core/storedcolor.h).

#include "core/json.h"
#include "core/schemabindings.h"
#include "core/storedcolor.h"
#include "core/valueschema.h"

#include <QTest>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

using namespace hyprconfig::core;
using namespace hyprconfig::core::schema;

namespace {

json::Value parsed(std::string_view text)
{
    auto result = json::parse(text, json::schemaFileLimits);
    auto *value = std::get_if<json::Value>(&result);
    if (value == nullptr) {
        qFatal("the test's JSON is not valid: %s", std::string(text).c_str());
    }
    return std::move(*value);
}

ValueSchema schemaOf(std::string_view text)
{
    auto result = parseValueSchema(parsed(text), NodeContext{});
    auto *schema = std::get_if<ValueSchema>(&result);
    if (schema == nullptr) {
        qFatal("the test's schema is not valid: %s", std::string(text).c_str());
    }
    return std::move(*schema);
}

constexpr std::string_view kColor = R"({ "type": "string", "format": "color" })";

// A list of groups with a color, a list of colors, a map of colors and a plain text.
constexpr std::string_view kNested = R"({
  "type": "array", "maxItems": 9, "items": {
    "type": "object", "x-order": ["one", "many", "named", "text"], "properties": {
      "one": { "type": "string", "format": "color", "title": "One" },
      "many": { "type": "array", "maxItems": 9, "title": "Many",
                "items": { "type": "string", "format": "color" } },
      "named": { "type": "object", "maxProperties": 9, "title": "Named",
                 "additionalProperties": { "type": "string", "format": "color" } },
      "text": { "type": "string", "title": "Text" }
    }
  }
})";

QString dump(const json::Value &value) // NOLINT(misc-no-recursion): test data
{
    switch (value.kind()) {
    case json::Kind::String:
        return '"' + QString::fromStdString(std::string(value.string())) + '"';
    case json::Kind::Array: {
        QStringList items;
        for (const json::Value &item : value.items()) {
            items.append(dump(item));
        }
        return '[' + items.join(',') + ']';
    }
    case json::Kind::Object: {
        QStringList members;
        for (const json::Member &member : value.members()) {
            members.append(QString::fromStdString(member.key) + ':' + dump(member.value));
        }
        return '{' + members.join(',') + '}';
    }
    default:
        return QString::number(value.number());
    }
}

class StoredColorTest : public QObject
{
    Q_OBJECT

  private slots:
    void eachEncoding_data();
    void eachEncoding();
    void anEditedColorIsWrittenInTheEncoding();
    void onlyColorsChange();
    void aMovedColorKeepsItsText();
};

void StoredColorTest::eachEncoding_data()
{
    QTest::addColumn<int>("encoding");
    QTest::addColumn<QString>("stored");
    QTest::addColumn<QString>("inside");
    QTest::addColumn<QString>("edited"); // `inside`, written without knowing the file

    const auto row = [](const char *name, ColorEncoding encoding, const char *stored,
                        const char *inside, const char *edited) {
        QTest::newRow(name) << static_cast<int>(encoding) << stored << inside << edited;
    };
    using enum ColorEncoding;
    row("rgba", HexRgba, "#11223344", "#11223344", "#11223344");
    row("rgba, opaque", HexRgba, "#aAbBcC", "#aAbBcC", "#aAbBcCFF");
    row("argb", HexArgb, "#44112233", "#11223344", "#44112233");
    row("argb, case", HexArgb, "#fFaAbBcC", "#aAbBcCfF", "#fFaAbBcC");
    row("argb, opaque", HexArgb, "#112233", "#112233", "#FF112233");
    row("rgb", HexRgb, "#112233", "#112233", "#112233");
    row("hypr", HyprRgba, "rgba(1a2B3c4D)", "#1a2B3c4D", "rgba(1a2B3c4D)");
    // Not a color in that encoding: left as it is.
    row("argb, other form", HexArgb, "rgba(11223344)", "rgba(11223344)", "rgba(11223344)");
    row("argb, short", HexArgb, "#1234", "#1234", "#1234");
    row("argb, not hex", HexArgb, "#1122334g", "#1122334g", "#1122334g");
    row("hypr, no alpha", HyprRgba, "rgba(112233)", "rgba(112233)", "rgba(112233)");
    row("hypr, not hex", HyprRgba, "rgba(1122334g)", "rgba(1122334g)", "rgba(1122334g)");
    row("hypr, cut", HyprRgba, "rgba(11223344", "rgba(11223344", "rgba(11223344");
    row("hypr, only the start", HyprRgba, "rgba(", "rgba(", "rgba(");
    row("empty", HexArgb, "", "", "");
}

void StoredColorTest::eachEncoding()
{
    QFETCH(const int, encoding);
    QFETCH(const QString, stored);
    QFETCH(const QString, inside);
    QFETCH(const QString, edited);
    const auto how = static_cast<ColorEncoding>(encoding);
    const ValueSchema schema = schemaOf(kColor);
    const json::Value file = json::Value::fromString(stored.toStdString());

    const json::Value read = readColors(schema, file, how);
    QCOMPARE(QString::fromStdString(std::string(read.string())), inside);
    QCOMPARE(dump(writeColors(schema, read, how, nullptr)), '"' + edited + '"');
    // Nothing edited: the same text goes back.
    QCOMPARE(dump(writeColors(schema, read, how, &file)), dump(file));
}

void StoredColorTest::anEditedColorIsWrittenInTheEncoding()
{
    const json::Value color = json::Value::fromString("#11223344");
    const json::Value opaque = json::Value::fromString("#112233FF");
    const json::Value stored = json::Value::fromString("#445566");
    const ValueSchema schema = schemaOf(kColor);
    QCOMPARE(dump(writeColors(schema, color, ColorEncoding::HexArgb, &stored)), "\"#44112233\"");
    QCOMPARE(dump(writeColors(schema, color, ColorEncoding::HyprRgba, &stored)),
             "\"rgba(11223344)\"");
    QCOMPARE(dump(writeColors(schema, opaque, ColorEncoding::HexRgb, &stored)), "\"#112233\"");
}

// Colors at any depth change, and nothing else does, however much it looks like one.
void StoredColorTest::onlyColorsChange()
{
    const ValueSchema schema = schemaOf(kNested);
    const json::Value stored = parsed(R"([
        { "one": "#44112233", "text": "#44112233", "unknown": "#44112233", "many": [] },
        { "many": ["#44112233", 5, "#112233"], "named": { "a": "#44112233" }, "one": 7 },
        "#44112233"
    ])");
    const json::Value read = readColors(schema, stored, ColorEncoding::HexArgb);
    QCOMPARE(dump(read), dump(parsed(R"([
        { "one": "#11223344", "text": "#44112233", "unknown": "#44112233", "many": [] },
        { "many": ["#11223344", 5, "#112233"], "named": { "a": "#11223344" }, "one": 7 },
        "#44112233"
    ])")));
    QCOMPARE(dump(writeColors(schema, read, ColorEncoding::HexArgb, &stored)), dump(stored));
}

// The items moved and one is new: the others keep the text they had.
void StoredColorTest::aMovedColorKeepsItsText()
{
    const ValueSchema schema = schemaOf(
        R"({ "type": "array", "maxItems": 9, "items": { "type": "string", "format": "color" } })");
    const json::Value stored = parsed(R"(["#112233", "#ff445566", "oops"])");
    const json::Value edited = parsed(R"(["oops", "#778899AA", "#445566ff", "#112233"])");
    QCOMPARE(dump(writeColors(schema, edited, ColorEncoding::HexArgb, &stored)),
             dump(parsed(R"(["oops", "#AA778899", "#ff445566", "#112233"])")));
}

} // namespace

QTEST_GUILESS_MAIN(StoredColorTest)
#include "tst_storedcolor.moc"
