// Tests for finding options by their texts and ids (core/optionsearch.h).

#include "core/json.h"
#include "core/optionsearch.h"
#include "core/schemacatalog.h"
#include "core/schematranslation.h"

#include <cstddef>
#include <QByteArray>
#include <QTest>
#include <string_view>
#include <utility>
#include <variant>

using namespace hyprconfig::core;
using namespace hyprconfig::core::schema;

namespace {

// The order of the options is not the one of the pages.
constexpr std::string_view kSchema = R"({
  "hyprconfigSchema": 1,
  "target": "test_shell",
  "title": "Test",
  "versions": { "min": "1.0.0", "max": null },
  "$defs": {
    "line": {
      "type": "object",
      "title": "Line",
      "description": "A line around windows.",
      "properties": { "width": { "type": "integer", "title": "Thickness" } }
    }
  },
  "groups": [
    {
      "id": "look",
      "title": "Look",
      "sections": [
        { "id": "main", "title": "Main", "options": ["gaps", "window.vrr_mode", "edge"] },
        { "id": "rest", "options": ["size"] }
      ]
    },
    { "id": "more", "title": "More", "sections": [{ "id": "main", "options": ["blur"] }] }
  ],
  "options": {
    "blur": {
      "type": "integer",
      "enum": [0, 1],
      "x-enumLabels": ["Off", "Strong"],
      "default": 0,
      "title": "Blur",
      "x-keywords": ["glass"]
    },
    "size": { "type": "integer", "default": 0, "title": "Window size" },
    "window.vrr_mode": { "type": "boolean", "default": false, "title": "Adaptive sync" },
    "gaps": {
      "type": "integer",
      "default": 0,
      "title": "Gaps",
      "description": "Space between windows: in pixels.",
      "x-keywords": ["margin", "outer space"]
    },
    "edge": { "$ref": "#/$defs/line", "title": "Edge", "default": {} }
  },
  "storage": { "bindings": {} }
})";

constexpr std::string_view kTranslation = R"({
  "hyprconfigTranslation": 1,
  "locale": "pt_BR",
  "strings": {
    "gaps:title": "Espaços",
    "gaps:description": "Distância entre as janelas.",
    "gaps:keywords": ["margem"],
    "$defs/line:description": "Uma linha em volta das janelas.",
    "size:title": "Tamanho da janela",
    "blur:keywords": ["Straße", "İyi", "ᾠδή", "ที่"]
  }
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

Catalog catalog()
{
    auto read = parseCatalog(parseJson(kSchema));
    auto *parsed = std::get_if<Catalog>(&read);
    if (parsed == nullptr) {
        qFatal("the test schema is not valid");
    }
    return std::move(*parsed);
}

Translation portuguese()
{
    auto read = parseTranslation(parseJson(kTranslation), "pt_BR");
    auto *translation = std::get_if<Translation>(&read);
    if (translation == nullptr) {
        qFatal("the test translation is not valid");
    }
    return std::move(*translation);
}

class TestOptionSearch : public QObject
{
    Q_OBJECT

  private slots:
    void find_data();
    void find();
};

void TestOptionSearch::find_data()
{
    QTest::addColumn<bool>("translated");
    QTest::addColumn<QByteArray>("text");
    QTest::addColumn<QByteArray>("expected");
    const auto english = [](const char *name, const char *text, const char *expected) {
        QTest::newRow(name) << false << QByteArray(text) << QByteArray(expected);
    };
    const auto translated = [](const char *name, const char *text, const char *expected) {
        QTest::newRow(name) << true << QByteArray(text) << QByteArray(expected);
    };

    english("titles, then other texts, then ids", "window", "size gaps edge window.vrr_mode");
    english("case", "gAPS", "gaps");
    english("description", "between", "gaps");
    english("description of a definition", "around", "edge");
    english("search word", "glass", "blur");
    english("part of a word", "argi", "gaps");
    english("words in any order", "windows space", "gaps");
    english("words of two texts", "edge line", "edge");
    english("id", "window.vrr_mode", "window.vrr_mode");
    english("part of an id, in another case", "Vrr_Mode", "window.vrr_mode");
    english("id with a colon", "window:vrr_mode", "window.vrr_mode");
    english("a colon is a dot in every text", "windows:", "gaps edge");
    english("words of a title and an id", "adaptive vrr", "window.vrr_mode");
    english("words of the title in any order", "size window", "size");
    english("one word that matches nothing", "gaps nothing", "");
    english("nothing across two texts", "gapsspace", "");
    english("nothing across a text and an id", "glassblur", "");
    english("spaces around words", " \t gaps \n space\u00A0", "gaps");
    english("no text", "", "");
    english("only spaces", " \t\n", "");
    english("only an accent", "\u0301", "");
    english("not UTF-8", "\xff", "");
    english("title of a field", "thickness", "");
    english("label of a value", "strong", "");
    english("title of a page", "look", "");
    english("id of the target", "test_shell", "");
    english("an accent that the text does not have", "gáps", "gaps");
    english("no translation", "janela", "");

    translated("titles first", "janela", "size gaps edge");
    translated("English too", "window", "size gaps edge window.vrr_mode");
    translated("id", "vrr_mode", "window.vrr_mode");
    translated("no accent", "espacos", "gaps");
    translated("accent", "ESPAÇOS", "gaps");
    translated("accent as a character of its own", "espac\u0327os", "gaps");
    translated("translated description", "distancia", "gaps");
    translated("translated description of a definition", "volta", "edge");
    translated("translated search word", "margem", "gaps");
    translated("words of two languages", "margem gaps", "gaps");
    translated("option without a translation", "blur", "blur");
    translated("sharp s", "Strasse", "blur");
    translated("capital sharp s", "STRAẞE", "blur");
    translated("dotted capital i", "iyi", "blur");
    translated("Greek", "ωδη", "blur");
    translated("Thai", "ที", "blur");
    translated("another vowel in Thai", "ทื", "");
}

void TestOptionSearch::find()
{
    QFETCH(const bool, translated);
    QFETCH(const QByteArray, text);
    QFETCH(const QByteArray, expected);
    const Catalog all = catalog();
    const OptionSearch search(all, translated ? portuguese() : Translation{});
    QByteArray found;
    for (const std::size_t index : search.find(text.toStdString())) {
        found += (found.isEmpty() ? "" : " ") + QByteArray::fromStdString(all.options[index].id);
    }
    QCOMPARE(found, expected);
}

} // namespace

QTEST_GUILESS_MAIN(TestOptionSearch)
#include "tst_optionsearch.moc"
