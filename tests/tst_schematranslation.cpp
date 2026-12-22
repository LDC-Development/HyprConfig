// Tests for the translated texts of a schema (core/schematranslation.h).
//
// What a translation file may hold is in the cases shared with tools/check_schemas.py (run by
// tst_schemaconformance). Here: which text each key translates.

#include "core/json.h"
#include "core/schemacatalog.h"
#include "core/schematranslation.h"
#include "core/valueschema.h"

#include <cstddef>
#include <initializer_list>
#include <QByteArray>
#include <QTest>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

using namespace hyprconfig::core;
using namespace hyprconfig::core::schema;

namespace {

// One of each kind of text of §10. `border` and `shadow` point to the same definition.
constexpr std::string_view kSchema = R"({
  "hyprconfigSchema": 1,
  "target": "test_shell",
  "title": "Test",
  "versions": { "min": "1.0.0", "max": null },
  "$defs": {
    "edge": {
      "type": "object",
      "title": "Edge",
      "description": "An edge.",
      "properties": {
        "style": {
          "type": "string",
          "enum": ["solid", "a:b"],
          "x-enumLabels": ["Solid", "Odd"],
          "x-enumDescriptions": ["One line.", "Two."],
          "title": "Style"
        }
      }
    }
  },
  "groups": [
    {
      "id": "look",
      "title": "Look",
      "sections": [
        { "id": "main", "title": "Main", "description": "The main part.", "options": ["mode"] },
        { "id": "rest", "options": ["border", "shadow", "steps", "rules"] }
      ]
    }
  ],
  "options": {
    "mode": {
      "type": "integer",
      "enum": [0, -1],
      "x-enumLabels": ["Off", "Auto"],
      "default": 0,
      "title": "Mode",
      "x-keywords": ["kind"]
    },
    "border": { "$ref": "#/$defs/edge", "title": "Border", "default": {} },
    "shadow": {
      "$ref": "#/$defs/edge",
      "title": "Shadow",
      "description": "Below the window.",
      "default": {}
    },
    "steps": {
      "type": "array",
      "maxItems": 4,
      "default": [],
      "title": "Steps",
      "items": {
        "type": "object",
        "title": "Step",
        "x-order": ["name", "edge"],
        "properties": {
          "name": { "type": "string", "title": "Name" },
          "edge": { "$ref": "#/$defs/edge" }
        }
      }
    },
    "rules": {
      "type": "object",
      "maxProperties": 4,
      "default": {},
      "title": "Rules",
      "additionalProperties": { "type": "string", "description": "What to do." }
    }
  },
  "storage": { "bindings": {} }
})";

json::Value parseJson(std::string_view text)
{
    auto read = json::parse(text, json::schemaFileLimits);
    auto *value = std::get_if<json::Value>(&read);
    if (value == nullptr) {
        qFatal("the test has invalid JSON");
    }
    return std::move(*value);
}

const Catalog &catalog()
{
    static const Catalog all = [] {
        auto read = parseCatalog(parseJson(kSchema));
        auto *parsed = std::get_if<Catalog>(&read);
        if (parsed == nullptr) {
            qFatal("the test schema is not valid");
        }
        return std::move(*parsed);
    }();
    return all;
}

const Option &option(std::string_view id)
{
    const Option *found = catalog().find(id);
    if (found == nullptr) {
        qFatal("the test schema has no such option");
    }
    return *found;
}

Translation translationOf(std::string_view strings)
{
    const std::string text =
        R"({"hyprconfigTranslation":1,"locale":"de","strings":{)" + std::string(strings) + "}}";
    auto read = parseTranslation(parseJson(text), "de");
    auto *translation = std::get_if<Translation>(&read);
    if (translation == nullptr) {
        qFatal("the test translation is not valid");
    }
    return std::move(*translation);
}

// A translation of `keys`, where the text of each key is the key itself.
Translation echo(std::initializer_list<const char *> keys)
{
    std::string strings;
    for (const char *key : keys) {
        strings += (strings.empty() ? "\"" : ",\"") + std::string(key) + R"(":")" + key + '"';
    }
    return translationOf(strings);
}

std::string joined(const std::vector<std::string_view> &texts)
{
    std::string text;
    for (const std::string_view one : texts) {
        text += (text.empty() ? "" : "|") + std::string(one);
    }
    return text;
}

class TestSchemaTranslation : public QObject
{
    Q_OBJECT

  private slots:
    void locale_data();
    void locale();
    void pagesAndSections();
    void values();
    void references();
    void nestedNodes();
    void words();
    void english();
};

void TestSchemaTranslation::locale_data()
{
    QTest::addColumn<bool>("valid");
    for (const char *name : {"pt_BR", "de", "ast", "ast_ES"}) {
        QTest::newRow(name) << true;
    }
    for (const char *name : {
             "",
             "p",
             "port",
             "PT",
             "pt_",
             "pt_B",
             "pt_br",
             "pt_bR",
             "pt_Br",
             "pt_BRA",
             "pt-BR",
             "pt_BR_",
             "pt_BR.UTF-8",
             "_BR",
             "p1",
             "../x",
             "pt_BR/",
             "pt_B\n",
         }) {
        QTest::newRow(name) << false;
    }
}

void TestSchemaTranslation::locale()
{
    QFETCH(const bool, valid);
    QCOMPARE(isLocale(QTest::currentDataTag()), valid);
}

void TestSchemaTranslation::pagesAndSections()
{
    const Page &page = catalog().pages.front();
    QCOMPARE(placeOf(page), "group/look");
    QCOMPARE(placeOf(page, page.sections.front()), "group/look/main");

    const Translation all = echo({
        "target:title",
        "group/look:title",
        "group/look/main:title",
    });
    QCOMPARE(all.text(kTargetPlace, "title", catalog().title), "target:title");
    QCOMPARE(all.text("group/look", "title", page.title), "group/look:title");
    QCOMPARE(all.text("group/look/main", "title", "Main"), "group/look/main:title");
    QCOMPARE(all.text("group/look/main", "description", "The main part."), "The main part.");
}

void TestSchemaTranslation::values()
{
    const Translation all = echo({"mode:title", "mode:enum.0", "mode:enum.-1"});
    const NodeTexts mode = nodeTexts(option("mode").value, "mode", all);
    QCOMPARE(mode.title, "mode:title");
    QCOMPARE(mode.description, "");
    const EnumTexts values = enumTexts(option("mode").value, "mode", all);
    QCOMPARE(joined(values.labels), "mode:enum.0|mode:enum.-1");
    QVERIFY(values.descriptions.empty());
}

// §10, "Keys under $ref": only the texts written next to a `$ref` have keys of their own.
void TestSchemaTranslation::references()
{
    const Translation all = echo({
        "border:title",
        "border:description",
        "shadow:title",
        "shadow:description",
        "$defs/edge:title",
        "$defs/edge:description",
    });
    const NodeTexts border = nodeTexts(option("border").value, "border", all);
    QCOMPARE(border.title, "border:title");
    QCOMPARE(border.description, "$defs/edge:description");
    const NodeTexts shadow = nodeTexts(option("shadow").value, "shadow", all);
    QCOMPARE(shadow.title, "shadow:title");
    QCOMPARE(shadow.description, "shadow:description");

    // The definition's translation never takes the place of a text written next to `$ref`.
    const Translation shared = echo({"$defs/edge:title", "$defs/edge:description"});
    QCOMPARE(nodeTexts(option("shadow").value, "shadow", shared).title, "Shadow");
    QCOMPARE(nodeTexts(option("shadow").value, "shadow", shared).description, "Below the window.");
}

void TestSchemaTranslation::nestedNodes()
{
    const Translation all = echo({
        "steps/items:title",
        "steps/items/properties/name:title",
        "$defs/edge:title",
        "$defs/edge/properties/style:title",
        "$defs/edge/properties/style:enum.solid",
        "$defs/edge/properties/style:enum.a:b",
        "$defs/edge/properties/style:enumDescription.solid",
        "rules/additionalProperties:description",
        // These match nothing: the fields are those of the definition.
        "border/properties/style:title",
        "steps/items/properties/edge/properties/style:title",
    });

    const ValueSchema &steps = option("steps").value;
    const std::string item = itemsPlace(steps, "steps");
    QCOMPARE(item, "steps/items");
    QCOMPARE(nodeTexts(*steps.items, item, all).title, "steps/items:title");
    const std::string name = fieldPlace(*steps.items, item, "name");
    QCOMPARE(name, "steps/items/properties/name");
    QCOMPARE(nodeTexts(*steps.items->findField("name")->schema, name, all).title,
             "steps/items/properties/name:title");

    const ValueSchema &edge = *steps.items->findField("edge")->schema;
    const std::string edgeAt = fieldPlace(*steps.items, item, "edge");
    QCOMPARE(nodeTexts(edge, edgeAt, all).title, "$defs/edge:title");
    const std::string style = fieldPlace(edge, edgeAt, "style");
    QCOMPARE(style, "$defs/edge/properties/style");
    QCOMPARE(fieldPlace(option("border").value, "border", "style"), style);
    const ValueSchema &styleNode = *resolved(edge).findField("style")->schema;
    QCOMPARE(nodeTexts(styleNode, style, all).title, "$defs/edge/properties/style:title");
    const EnumTexts texts = enumTexts(styleNode, style, all);
    QCOMPARE(joined(texts.labels),
             "$defs/edge/properties/style:enum.solid|$defs/edge/properties/style:enum.a:b");
    QCOMPARE(joined(texts.descriptions), "$defs/edge/properties/style:enumDescription.solid|Two.");

    const ValueSchema &rules = option("rules").value;
    const std::string entry = entriesPlace(rules, "rules");
    QCOMPARE(entry, "rules/additionalProperties");
    QCOMPARE(nodeTexts(*rules.entries, entry, all).description,
             "rules/additionalProperties:description");
}

void TestSchemaTranslation::words()
{
    const Translation all =
        translationOf(R"("mode:keywords":["art","sorte"],"border:keywords":["x"])");
    QCOMPARE(joined(searchWords(option("mode"), all)), "art|sorte|kind");
    // Without English words, the key matches nothing.
    QVERIFY(searchWords(option("border"), all).empty());
    QCOMPARE(joined(searchWords(option("mode"), {})), "kind");
}

// English is what is left: for a language without a file, a missing key and an empty text.
void TestSchemaTranslation::english()
{
    for (const Translation &translation :
         {Translation{}, translationOf(""), translationOf(R"("mode:title":"","mode:enum.0":"")")}) {
        const NodeTexts mode = nodeTexts(option("mode").value, "mode", translation);
        QCOMPARE(mode.title, "Mode");
        QCOMPARE(joined(enumTexts(option("mode").value, "mode", translation).labels), "Off|Auto");
        const NodeTexts border = nodeTexts(option("border").value, "border", translation);
        QCOMPARE(border.title, "Border");
        QCOMPARE(border.description, "An edge.");
    }
    // A text the schema does not have: its key matches nothing.
    QCOMPARE(echo({"mode:description"}).text("mode", "description", ""), "");
}

} // namespace

QTEST_GUILESS_MAIN(TestSchemaTranslation)
#include "tst_schematranslation.moc"
