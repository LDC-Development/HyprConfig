// Tests for the bridge (core/bridge/, docs/contracts/ui-bridge.md), as QML sees it: each row runs a
// line of QML and compares the result, written as JSON.
//
// The example schema (tests/data/schemas/README.md) covers most of the contract; a small schema
// written here covers what it does not have.

#include "core/bridge/corebridge.h"
#include "core/bridge/issuebridge.h"
#include "core/bridge/optionbridge.h"
#include "core/bridge/pagebridge.h"
#include "core/bridge/targetbridge.h"
#include "core/bridge/valueschemabridge.h"
#include "core/confirmedversions.h"
#include "core/issue.h"
#include "core/json.h"
#include "core/optionvalues.h"
#include "core/schemabindings.h"
#include "core/schemaloader.h"
#include "core/schemasyntax.h"
#include "core/schematranslation.h"
#include "core/valuecheck.h"
#include "core/versiondetect.h"
#include "watch.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <QColor>
#include <QCoreApplication>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocale>
#include <QMetaEnum>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QSet>
#include <QSignalSpy>
#include <QString>
#include <QStringList>
#include <QTemporaryDir>
#include <QTest>
#include <QtQml/qqmlextensionplugin.h>
#include <QTranslator>
#include <random>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <variant>
#include <vector>

Q_IMPORT_QML_PLUGIN(HyprConfig_CorePlugin)

using namespace hyprconfig;
using namespace hyprconfig::bridge;
using core::schema::FileFormat;
using core::schema::MonitorsIn;
using core::schema::Scope;

namespace {

const core::schema::Locations &locations()
{
    // Those of tests/data/schemas/locations.json.
    static const auto all = core::schema::makeLocations({
        {
            .id = "main",
            .format = FileFormat::Json,
            .scope = Scope::Global,
            .pathRoot = "main",
        },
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
        {
            .id = "extras",
            .format = FileFormat::Lua,
            .scope = Scope::Global,
            .pathRoot = "extras",
        },
        {
            .id = "extras_monitor",
            .format = FileFormat::Lua,
            .scope = Scope::Monitor,
            .pathRoot = "extras",
            .monitorsIn = MonitorsIn::Keys,
        },
    });
    if (!all) {
        qFatal("the test locations are not valid");
    }
    return *all;
}

core::schema::SchemaFile exampleSchema()
{
    auto loaded = core::schema::loadSchemas(HYPRCONFIG_TEST_DATA_DIR "/schemas", "example_shell",
                                            locations());
    auto *files = std::get_if<std::vector<core::schema::SchemaFile>>(&loaded);
    if (files == nullptr || files->size() != 1) {
        qFatal("the example schema does not load");
    }
    return std::move(files->front());
}

// What the example schema does not have.
constexpr std::string_view kSmallSchema = R"({
  "hyprconfigSchema": 1,
  "target": "small",
  "title": "Small",
  "versions": { "min": "1.0.0", "max": null },
  "$defs": {
    "box": {
      "type": "object",
      "title": "Box",
      "description": "Shared text",
      "properties": { "size": { "type": "integer", "default": 7, "title": "Size" } }
    },
    "fixed": { "type": "integer", "title": "Fixed", "default": 4, "readOnly": true }
  },
  "groups": [
    {
      "id": "page",
      "title": "Page",
      "sections": [
        { "id": "main", "options": ["shared", "own", "mood", "mode", "tint", "free", "mixed", "cmd", "word", "pair", "any", "round", "acts"] }
      ]
    }
  ],
  "options": {
    "shared": { "$ref": "#/$defs/box", "title": "Shared", "default": { "size": 2 } },
    "own": {
      "$ref": "#/$defs/box",
      "title": "Own",
      "description": "Own text",
      "default": { "size": 2 },
      "readOnly": true
    },
    "mood": {
      "type": "string",
      "enum": ["Calm", "Loud"],
      "x-enumLabels": ["Calm", "Loud"],
      "x-enumCaseInsensitive": true,
      "default": "calm",
      "title": "Mood"
    },
    "mode": {
      "type": "integer",
      "enum": [0, 1, 2],
      "x-enumLabels": ["A", "B", "C"],
      "default": 1,
      "title": "Mode",
      "x-when": { "option": "mood", "equals": "Calm" }
    },
    "tint": {
      "type": "string",
      "format": "color",
      "enum": ["#ff0000", "#00FF0080"],
      "x-enumLabels": ["Red", "Green"],
      "default": "#ff0000",
      "title": "Tint"
    },
    "free": {
      "x-anyType": ["number", "boolean", "array-of-string"],
      "exclusiveMinimum": 2.5,
      "maximum": 9,
      "x-step": 0.5,
      "x-unit": "s",
      "minLength": 1,
      "maxLength": 8,
      "minItems": 1,
      "maxItems": 4,
      "x-ordered": true,
      "default": 3,
      "title": "Free"
    },
    "mixed": {
      "type": "array",
      "maxItems": 9,
      "x-itemKey": "n",
      "default": [],
      "title": "Mixed",
      "items": {
        "type": "object",
        "x-order": ["n", "opt", "need", "box", "fix", "run", "sub"],
        "required": ["n", "need"],
        "properties": {
          "n": { "type": "integer" },
          "opt": { "type": "array", "maxItems": 2, "items": { "type": "string" } },
          "need": { "x-anyType": ["integer", "string"], "minimum": 2.5 },
          "box": { "$ref": "#/$defs/box" },
          "fix": { "$ref": "#/$defs/fixed" },
          "run": { "type": "string", "x-executes": true },
          "sub": {
            "type": "object",
            "x-order": ["cmd", "ok"],
            "properties": {
              "cmd": { "type": "string", "x-executes": true },
              "ok": { "type": "boolean" }
            },
            "default": { "cmd": "example", "ok": true }
          }
        }
      }
    },
    "cmd": {
      "type": "string",
      "x-executes": true,
      "readOnly": true,
      "default": "example",
      "title": "Command"
    },
    "any": { "type": "number", "default": 0, "title": "Any" },
    "round": {
      "type": "number", "minimum": 0.0001, "maximum": 60000, "default": 1, "title": "Round"
    },
    "word": { "type": "string", "minLength": 3, "default": "abc", "title": "Word" },
    "acts": {
      "type": "array",
      "maxItems": 9,
      "x-uniqueBy": ["keys", "what"],
      "default": [],
      "title": "Acts",
      "items": {
        "type": "object",
        "x-order": ["keys", "what", "state", "to", "place"],
        "required": ["keys", "what"],
        "properties": {
          "keys": { "type": "string", "format": "key-combination" },
          "what": { "type": "string", "default": "float" },
          "state": {
            "type": "string", "default": "on", "x-when": { "field": "what", "equals": "float" }
          },
          "to": {
            "type": "string", "default": "next", "x-when": { "field": "what", "equals": "go" }
          },
          "place": { "type": "string", "x-when": { "field": "to", "notEquals": "next" } }
        }
      }
    },
    "pair": {
      "type": "object",
      "properties": { "key": { "type": "integer" } },
      "required": ["key"],
      "default": { "key": 1 },
      "title": "Pair"
    }
  },
  "storage": {
    "bindings": {
      "shared": { "global": { "location": "main", "path": ["shared"] } },
      "own": { "global": { "location": "main", "path": ["own"] } },
      "mood": { "global": { "location": "main", "path": ["mood"] } },
      "mode": { "global": { "location": "main", "path": ["mode"] } },
      "tint": { "global": { "location": "main", "path": ["tint"] } },
      "free": { "global": { "location": "main", "path": ["free"] } },
      "mixed": { "global": { "location": "main", "path": ["mixed"] } },
      "cmd": { "global": { "location": "main", "path": ["cmd"] } },
      "word": { "global": { "location": "main", "path": ["word"] } },
      "any": { "global": { "location": "main", "path": ["any"] } },
      "acts": { "global": { "location": "main", "path": ["acts"] } },
      "round": { "global": { "location": "main", "path": ["round"] } },
      "pair": { "global": { "location": "main", "path": ["pair"] } }
    },
    "migrations": []
  }
})";

// The small schema, for the versions in `range`.
core::schema::SchemaFile smallSchemaFor(std::string_view range)
{
    constexpr std::string_view every = R"({ "min": "1.0.0", "max": null })";
    std::string text(kSmallSchema);
    text.replace(text.find(every), every.size(), range);
    auto read = core::schema::parseSchemaFile(text, "small", locations());
    auto *file = std::get_if<core::schema::SchemaFile>(&read);
    if (file == nullptr) {
        const auto *error =
            std::get_if<core::schema::DocumentError>(&std::get<core::schema::FileError>(read));
        qFatal("the small schema is not valid at %s",
               error != nullptr ? error->where.c_str() : "?");
    }
    return std::move(*file);
}

core::schema::SchemaFile smallSchema()
{
    return smallSchemaFor(R"({ "min": "1.0.0", "max": null })");
}

core::schema::Translation exampleTranslation()
{
    auto loaded = core::schema::loadTranslation(HYPRCONFIG_TEST_DATA_DIR "/schemas",
                                                "example_shell", "pt_BR");
    auto *translation = std::get_if<core::schema::Translation>(&loaded);
    if (translation == nullptr || translation->locale != "pt_BR") {
        qFatal("the example translation does not load");
    }
    return std::move(*translation);
}

// The value `text` of an option in the user's files.
core::schema::SavedValue savedValue(const core::schema::SchemaFile &file, std::string_view id,
                                    std::string monitor, std::string_view text)
{
    auto read = core::json::parse(text, core::json::schemaFileLimits);
    auto *value = std::get_if<core::json::Value>(&read);
    const core::schema::Option *option = file.catalog.find(id);
    if (value == nullptr || option == nullptr) {
        qFatal("a saved value of the test is not valid");
    }
    return {
        .option = static_cast<std::size_t>(option - file.catalog.options.data()),
        .monitor = std::move(monitor),
        .value = std::move(*value),
    };
}

// The two schemas, with values in the files of the user.
std::unique_ptr<CoreBridge> makeCoreWithFiles(std::uint32_t minor = 3)
{
    const core::schema::Version version{.major = 1, .minor = minor};
    core::schema::SchemaFile example = exampleSchema();
    std::vector<core::schema::SavedValue> saved;
    const auto add = [&](std::string_view id, std::string monitor, std::string_view text) {
        saved.push_back(savedValue(example, id, std::move(monitor), text));
    };
    add("panel.height", "", "40");
    add("panel.height", "DP-1", "24");
    add("panel.position", "HDMI-A-1", R"("left")");
    add("panel.autohide", "", "true");
    add("panel.accent", "", R"("#abcdef")");
    add("panel.entries", "", R"([{"id":"clock","x":1},{"id":"tray","enabled":false}])");
    add("panel.hidden_items", "", R"(["a","-",5])");
    add("idle.timeout", "", R"("soon")");
    add("idle.steps", "", R"([{"name":"dim","seconds":9,"action":["run","me"]}])");
    add("wallpaper.fill_mode", "", R"("fit")");
    add("weather.token", "", R"("hush")");
    std::vector<std::unique_ptr<TargetBridge>> targets;
    targets.push_back(std::make_unique<TargetBridge>(
        std::move(example), version, core::schema::Translation{}, std::move(saved)));
    targets.push_back(std::make_unique<TargetBridge>(smallSchema(), version));
    return std::make_unique<CoreBridge>(std::move(targets));
}

std::unique_ptr<CoreBridge> makeCore(core::schema::Version version = {.major = 1, .minor = 3})
{
    std::vector<std::unique_ptr<TargetBridge>> targets;
    targets.push_back(std::make_unique<TargetBridge>(exampleSchema(), version));
    targets.push_back(std::make_unique<TargetBridge>(smallSchema(), version));
    return std::make_unique<CoreBridge>(std::move(targets));
}

// Runs `expression` in QML, where `ex` and `sm` give the options of the two schemas by id, and
// returns the result as JSON. Any warning of the engine fails the test.
QString run(QQmlEngine &engine, const QString &expression)
{
    QQmlComponent component(&engine);
    component.setData(
        QStringLiteral(
            "import QtQml\n"
            "import HyprConfig.Core\n"
            "QtObject {\n"
            "  function ex(id) { return Core.target('example_shell').option(id) }\n"
            "  function sm(id) { return Core.target('small').option(id) }\n"
            "  function ids(list) { return Array.from(list, o => o.id).join(' ') }\n"
            "  function on(monitor) { return Core.targets[0].setScopeMonitor(monitor) }\n"
            // The only issue of a refused edit: its code, by name, and its path.
            "  function no(result, code) {\n"
            "    return !result.ok && result.issues.length === 1\n"
            "        && result.issues[0].code === Issue[code] ? result.issues[0].path\n"
            "        : 'not ' + code\n"
            "  }\n"
            "  function run(): string { return String(JSON.stringify(%1)) }\n"
            "}\n")
            .arg(expression)
            .toUtf8(),
        QUrl(QStringLiteral("test.qml")));
    const std::unique_ptr<QObject> object(component.create());
    QString result;
    if (!object || !QMetaObject::invokeMethod(object.get(), "run", Q_RETURN_ARG(QString, result))) {
        return u"cannot run: " + component.errorString();
    }
    return result;
}

class TestBridge : public QObject
{
    Q_OBJECT

  private slots:
    void init();
    void expressions_data();
    void expressions();
    void versions();
    void editing_data();
    void editing();
    void messages_data();
    void messages();
    void limitsAreWrittenOut_data();
    void limitsAreWrittenOut();
    void messagesAreTranslated();
    void signalsTellEveryChange();
    void handlersSeeTheNewState();
    void handlersMayEdit_data();
    void handlersMayEdit();
    void handlersMayChangeTheScope();
    void handlersThatNeverAgree_data();
    void handlersThatNeverAgree();
    void manyChanges();
    void bindingsFollowEdits();
    void wholeNumbersStayWhole();
    void detectedVersions_data();
    void detectedVersions();
    void startOfATarget();
    void unreadableFiles();
    void untestedVersions();
    void translated_data();
    void translated();
    void everyTranslationIsShown();
    void binding();
    void colors();
    void installedPrograms();
    void objectsBelongToCpp();
    void issueCodes();
    void locksAsInTheCore();
};

void TestBridge::init()
{
    QTest::failOnWarning(QRegularExpression(QStringLiteral(".")));
}

void TestBridge::expressions_data()
{
    QTest::addColumn<QString>("expression");
    QTest::addColumn<QString>("expected");
    const auto row = [](const char *name, const char *expression, const char *expected) {
        QTest::newRow(name) << QString::fromUtf8(expression) << QString::fromUtf8(expected);
    };

    // §4: Core
    row("version", "Core.bridgeVersion", "1");
    row("targets", "ids(Core.targets)", R"("example_shell small")");
    row("target", "Core.target('small').title", R"("Small")");
    row("no such target", "Core.target('nope')", "null");
    row("nothing going on",
        "[Core.busy, Core.hasUnsavedChanges, Core.monitorsKnown, Core.language]",
        R"([false,false,false,""])");
    row("no monitors", "Core.connectedMonitors.length", "0");
    row("the keyboard layouts of the system",
        "[Core.keyboardLayouts.find(l => l.code === 'br')]"
        ".map(l => [l.name, l.variants.some(v => v.code === 'nodeadkeys' && v.name !== v.code)])",
        R"j([["Portuguese (Brazil)",true]])j");
    row("the keyboard options of the system",
        "Core.keyboardOptions.filter(g => g.options.some(o => o.code === 'grp:alt_shift_toggle'))"
        ".map(g => [g.name !== '', g.several])",
        "[[true,true]]");
    row("no folder with programs", "Core.installedPrograms().length", "0");
    row("valueAt", "Core.valueAt([{a: [5, 6]}], [0, 'a', 1])", "6");
    row("valueAt, whole", "Core.valueAt({a: 1}, [])", R"({"a":1})");
    row("valueAt, no such key", "Core.valueAt({a: 1}, ['b'])", "undefined");
    row("valueAt, past the end", "Core.valueAt([1], [1])", "undefined");
    row("valueAt, a name in a list", "Core.valueAt([1], ['0'])", "undefined");
    row("valueAt, a number in a group", "Core.valueAt({a: 1}, [0])", "undefined");
    row("valueAt, a bad step", "[Core.valueAt([1], [-1]), Core.valueAt([1], [0.5])]",
        "[null,null]");
    row("valueAt, past a scalar", "Core.valueAt([1], [0, 0])", "undefined");
    row("valueAt, of an option", "Core.valueAt(ex('idle.steps').effectiveValue, [1, 'action', 1])",
        R"("--now")");

    // §5: Target
    row("ready", "Core.targets[0].status === Target.Ready", "true");
    row("pages", "ids(Core.targets[0].pages)", R"("panel appearance behavior system")");
    row("page", "(p => [p.title, p.description, p.icon])(Core.targets[0].pages[0])",
        R"(["Panel","The bar at the edge of the screen.","panel"])");
    row("sections", "ids(Core.targets[0].pages[0].sections)", R"("layout content look")");
    row("section",
        "(s => [s.title, s.description, s.page.id])(Core.targets[0].pages[0].sections[1])",
        R"(["Content","What the panel shows, from start to end.","panel"])");
    row("options of a section", "ids(Core.targets[0].pages[0].sections[2].options)",
        R"("panel.accent panel.border panel.inactive_border")");
    row("monitor scope", "Core.targets.map(t => t.hasMonitorScope)", "[true,false]");
    row("no such option", "Core.targets[0].option('nope')", "null");
    row("search", "ids(Core.targets[0].findOptions('Border'))",
        R"("panel.border panel.inactive_border game_mode.border_color")");
    row("search, an id", "ids(Core.targets[0].findOptions('border_color'))",
        R"("game_mode.border_color")");
    row("search, an advanced option", "Core.targets[0].findOptions('other monitors')[0].advanced",
        "true");
    row("search, a hidden option", "Core.targets[0].findOptions('hide automatically').length", "0");
    row("search, no text", "Core.targets[0].findOptions('').length", "0");
    row("target state",
        "(t => [t.busy, t.hasUnsavedChanges, t.scopeMonitor, t.problems.length, t.notices.length])"
        "(Core.targets[0])",
        R"([false,false,"",0,0])");

    // §6.1 and §6.2: what the schema says
    row("option", "(o => [o.id, o.title, o.description])(ex('panel.position'))",
        R"(["panel.position","Position","Screen edge the panel is attached to."])");
    row("keywords", "Array.from(ex('panel.enabled').keywords)", R"(["bar","taskbar"])");
    row("where it is", "(o => [o.page.id, o.section.id, o.target.id])(ex('panel.height'))",
        R"(["panel","layout","example_shell"])");
    row("scopes", "Array.from(ex('panel.enabled').scopes)", R"(["global","monitor"])");
    row("apply",
        "[ex('panel.enabled').applyMode === Option.Live, "
        "ex('panel.position').applyMode === Option.Restart, "
        "ex('appearance.scale').applyMode === Option.Reload]",
        "[true,true,true]");
    row("flags",
        "[ex('weather.token').sensitive, ex('weather.token').advanced, "
        "ex('weather.location').advanced, ex('general.config_version').readOnly, "
        "ex('idle.lock_command').executes, ex('idle.steps').executes]",
        "[true,true,false,true,true,false]");
    row("deprecated",
        "(o => [o.deprecated, o.deprecationMessage, o.replacement.id])(ex('panel.autohide'))",
        R"([true,"Replaced by Visibility. The shell still reads this setting for now.","panel.visibility"])");
    row("not deprecated",
        "(o => [o.deprecated, o.deprecationMessage, o.replacement])(ex('panel.height'))",
        R"([false,"",null])");
    row("since and until",
        "[ex('media.visualizer_rate').since, ex('general.legacy_mode').until, "
        "ex('panel.height').since]",
        R"(["1.2.0","1.5.0",""])");

    // §6.3: nothing is set
    row("default",
        "(o => [o.effectiveValue, o.effectiveSource === Option.FromDefault])(ex('panel.height'))",
        "[32,true]");
    row("not set",
        "(o => [o.isSet, o.value, o.savedValue, o.isModified, o.isModifiedInAnyScope])"
        "(ex('panel.height'))",
        "[false,null,null,false,false]");
    row("not set anywhere",
        "(o => [o.overriddenOn.length, o.modifiedScopes.length])(ex('panel.height'))", "[0,0]");
    row("default of the target",
        "(o => [o.defaultFromTarget, o.effectiveValue === undefined, "
        "o.effectiveSource === Option.FromTarget, typeof "
        "o.defaultValue])(ex('wallpaper.directory'))",
        R"([true,true,true,"string"])");

    // §6.4 to §6.6
    row("editable",
        "(o => [o.editable, o.lockReason === Option.NotLocked, o.resettable])(ex('panel.height'))",
        "[true,true,false]");
    row("locked: a command",
        "(o => [o.editable, o.lockReason === Option.Command])(ex('idle.lock_command'))",
        "[false,true]");
    row("locked: a command that is also read only", "sm('cmd').lockReason === Option.Command",
        "true");
    row("locked: read only", "ex('general.config_version').lockReason === Option.ReadOnly", "true");
    row("locked: monitors only",
        "(o => [o.inScope, o.lockReason === Option.NotInScope])(ex('workspaces.first'))",
        "[false,true]");
    row("disabled",
        "[ex('appearance.blur').disabled, ex('panel.height').disabled, "
        "ex('panel.enabled').disabled]",
        "[true,false,false]");
    row("disabled by", "[ids(ex('panel.height').disabledBy), ids(ex('panel.enabled').disabledBy)]",
        R"(["panel.enabled panel.position",""])");
    row("enabled by a default in another case", "sm('mode').disabled", "false");
    row("hidden: deprecated", "[ex('panel.autohide').hidden, ex('panel.visibility').hidden]",
        "[true,false]");
    row("no problems",
        "(o => [o.invalid, o.problems.length, o.ineffective])(ex('appearance.blur'))",
        "[false,0,false]");

    // §3: values
    row("group", "ex('panel.margins').effectiveValue",
        R"({"bottom":0,"left":8,"right":8,"top":4})");
    row("list", "ex('idle.steps').effectiveValue[1]",
        R"({"action":["example-lock","--now"],"enabled":true,"name":"lock","seconds":300})");
    row("map", "ex('game_mode.options').effectiveValue['decoration:active_opacity']", "0.95");
    row("color without alpha", "ex('panel.accent').effectiveValue", R"("#3366FFFF")");
    row("color in a list", "ex('panel.border').effectiveValue.colors",
        R"(["#33CCFFEE","#00FF99EE"])");
    row("colors of an enum",
        "[sm('tint').effectiveValue, Array.from(sm('tint').schema.enumValues)]",
        R"(["#ff0000FF",["#ff0000FF","#00FF0080"]])");
    row("a value is a copy",
        "(o => { o.effectiveValue.top = 9; return o.effectiveValue.top })(ex('panel.margins'))",
        "4");

    // §7: ValueSchema
    row("integer",
        "(s => [s.kind === ValueSchema.Integer, s.minimum, s.maximum, s.minimumExclusive, s.step, "
        "s.unit === ValueSchema.Px, s.format === ValueSchema.NoFormat, s.maxLength, s.alpha])"
        "(ex('panel.height').schema)",
        "[true,16,96,false,2,true,true,0,false]");
    row("exclusive bounds",
        "(s => [s.minimum, s.minimumExclusive, s.maximum, "
        "s.maximumExclusive])(ex('appearance.scale').schema)",
        "[0,true,4,false]");
    row("no bounds",
        "(s => [s.minimum === undefined, s.step === undefined])(ex('panel.enabled').schema)",
        "[true,true]");
    row("string",
        "(s => [s.kind === ValueSchema.String, s.format === ValueSchema.FontFamily, s.minLength, "
        "s.maxLength])"
        "(ex('appearance.font_family').schema)",
        "[true,true,0,128]");
    row("alpha", "[ex('panel.accent').schema.alpha, ex('game_mode.border_color').schema.alpha]",
        "[false,true]");
    row("enum",
        "(s => [Array.from(s.enumValues), Array.from(s.enumLabels), s.enumDescriptions.length])"
        "(ex('panel.position').schema)",
        R"([["top","bottom","left","right"],["Top","Bottom","Left","Right"],0])");
    row("list schema",
        "(s => [s.kind === ValueSchema.List, s.minItems, s.maxItems, s.ordered, s.uniqueItems, "
        "s.itemKey])"
        "(ex('panel.entries').schema)",
        R"([true,1,32,true,false,"id"])");
    row("fields", "ex('idle.steps').schema.items.fields.map(f => [f.name, f.required, f.title])",
        R"([["name",true,"Name"],["seconds",true,"After"],["enabled",false,"Enabled"],["action",false,"Action"]])");
    row("field", "(s => [s.field('top').maximum, s.field('nope')])(ex('panel.margins').schema)",
        "[64,null]");
    row("map schema",
        "(s => [s.kind === ValueSchema.Map, s.keyFormat === ValueSchema.Identifier, "
        "s.keyMinLength, "
        "s.keyMaxLength, s.minEntries, s.maxEntries, s.entries.kind === ValueSchema.Group])"
        "(ex('media.players').schema)",
        "[true,true,2,64,0,50,true]");
    row("no keys",
        "(s => [s.keyFormat === ValueSchema.NoFormat, s.keyMaxLength, s.entries, s.items])"
        "(ex('panel.height').schema)",
        "[true,0,null,null]");
    row("anyType",
        "(s => [s.kind === ValueSchema.AnyType, Array.from(s.anyTypes), s.minimum, "
        "s.minimumExclusive, "
        "s.maximum, s.step, s.unit === ValueSchema.S, s.minLength, s.maxLength, s.minItems, "
        "s.maxItems, s.ordered])(sm('free').schema)",
        R"([true,["number","boolean","array-of-string"],2.5,true,9,0.5,true,1,8,1,4,true])");
    row("strings of an anyType",
        "(s => [s.kind === ValueSchema.String, s.minLength, s.maxLength, s.title, s.executes, "
        "s.readOnly, "
        "s.defaultValue === undefined])(sm('free').schema.items)",
        R"([true,1,8,"",false,false,true])");
    row("strings of a command", "ex('idle.steps').schemaAt([0, 'action', 1]).executes", "true");
    row("$ref",
        "(o => [o.title, o.description, o.schema.field('size').title, o.readOnly])(sm('shared'))",
        R"(["Shared","Shared text","Size",false])");
    row("$ref with its own text",
        "(o => [o.description, o.readOnly, o.schema.field('size').readOnly])(sm('own'))",
        R"(["Own text",true,true])");
    row("$ref, what the definition says",
        "(s => [s.title, s.defaultValue, s.readOnly])(sm('mixed').schema.items.field('fix'))",
        R"(["Fixed",4,true])");
    row("commands below",
        "(s => [s.containsExecutes, s.executes, s.items.containsExecutes, "
        "s.items.field('name').containsExecutes])"
        "(ex('idle.steps').schema)",
        "[true,false,true,false]");

    // §6.7: schemaAt()
    row("schemaAt", "ex('panel.entries').schemaAt([99, 'enabled']).title", R"("Enabled")");
    row("schemaAt, whole", "(o => o.schemaAt([]) === o.schema)(ex('panel.entries'))", "true");
    row("schemaAt, any key", "ex('media.players').schemaAt(['x y', 'label']).title", R"("Label")");
    row("schemaAt, no such part",
        "(o => [['0'], [-1], [0.5], [true], [0, 'nope'], [0, 'id', 0], [0, 0]].map(p => "
        "o.schemaAt(p)))"
        "(ex('panel.entries'))",
        "[null,null,null,null,null,null,null]");

    // §7: helpers
    row("enumIndexOf", "['left', 'Left', 0].map(v => ex('panel.position').schema.enumIndexOf(v))",
        "[2,-1,-1]");
    row("enumIndexOf, any case", "['LOUD', 'quiet'].map(v => sm('mood').schema.enumIndexOf(v))",
        "[1,-1]");
    row("enumIndexOf, numbers", "[2, 2.5, '2', true].map(v => sm('mode').schema.enumIndexOf(v))",
        "[2,-1,-1,-1]");
    row("typeOf",
        "[3, 2.5, true, 'a', ['a'], ['a', 1], {}, undefined].map(v => sm('free').schema.typeOf(v))",
        R"(["number","number","boolean","","array-of-string","","",""])");
    row("typeOf, integer listed",
        "[3, 3.5, NaN, false].map(v => ex('game_mode.options').schema.entries.typeOf(v))",
        R"(["integer","number","","boolean"])");
    row("typeOf, not an anyType", "ex('panel.height').schema.typeOf(3)", R"("")");
    row("itemLabels",
        "(o => Array.from(o.schema.itemLabels(o.effectiveValue)))(ex('panel.entries'))",
        R"j(["workspaces","spacer (1)","clock","spacer (2)","tray"])j");
    row("itemLabels, numbers",
        "Array.from(sm('mixed').schema.itemLabels([{n: 1000000}, {n: 2}, {}, {n: 2}, 5, {}]))",
        R"j(["1000000","2 (1)","","2 (2)","",""])j");
    row("itemLabels, no key", "Array.from(ex('panel.hidden_items').schema.itemLabels(['a', 'a']))",
        R"(["",""])");

    row("fieldsFor",
        "(i => [{what: 'go'}, {what: 'go', to: 'x'}, {}, undefined, 5]"
        ".map(v => Array.from(i.fieldsFor(v), f => f.name).join(' ')))(sm('acts').schema.items)",
        R"(["keys what to","keys what to place","keys what state","keys what state","keys what state"])");
    row("fieldsFor, no conditions",
        "Array.from(ex('panel.entries').schema.items.fieldsFor({}), f => f.name)",
        R"(["id","enabled"])");
    row("uniqueBy", "['acts', 'mixed'].map(o => Array.from(sm(o).schema.uniqueBy))",
        R"([["keys","what"],[]])");
    row("format, keys",
        "sm('acts').schema.items.field('keys').format === ValueSchema.KeyCombination", "true");

    row("newValue, an item", "ex('panel.entries').schema.items.newValue()",
        R"({"enabled":true,"id":"spacer"})");
    row("newValue, only fields that count", "sm('acts').schema.items.newValue()",
        R"({"state":"on","what":"float"})");
    row("newValue, no command", "ex('idle.steps').schema.items.newValue()", R"({"enabled":true})");
    row("newValue, a command", "ex('idle.lock_command').schema.newValue()", "undefined");
    row("newValue, a list with commands", "ex('idle.steps').schema.newValue()", "[]");
    row("newValue, an entry", "ex('media.players').schema.entries.newValue()",
        R"({"show_in_panel":true})");
    row("newValue, the first type", "ex('game_mode.options').schema.entries.newValue()", "0");
    row("newValue, the default", "sm('shared').schema.newValue()", R"({"size":2})");
    // `n` has no default, `opt` is not required, and `cmd` and `run` are commands.
    row("newValue, fields", "sm('mixed').schema.items.newValue()",
        R"({"box":{"size":7},"fix":4,"need":3,"sub":{"ok":true}})");
}

void TestBridge::expressions()
{
    QFETCH(const QString, expression);
    QFETCH(const QString, expected);
    const std::unique_ptr<CoreBridge> core = makeCore();
    QQmlEngine engine;
    QCOMPARE(run(engine, expression), expected);
}

// §4.2, in the language of the app. What is in the files is up to tst_installedprograms.
void TestBridge::installedPrograms()
{
    const QTemporaryDir folder;
    QVERIFY(folder.isValid());
    const auto put = [&folder](const char *name, const QByteArray &text) {
        QFile file(folder.filePath(QString::fromLatin1(name)));
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write(text), text.size());
        QVERIFY(file.setPermissions(QFile::ReadOwner | QFile::ExeOwner));
    };
    put("dolphin", "");
    put("x.desktop", "[Desktop Entry]\nType=Application\nName=Files\nName[pt]=Arquivos\n"
                     "Exec=dolphin %u\n");
    const std::filesystem::path path = folder.path().toStdString();
    const CoreBridge core({}, QStringLiteral("pt_BR"),
                          {.entries = {path}, .programs = {path}, .desktops = {}});
    QQmlEngine engine;
    QCOMPARE(run(engine, QStringLiteral("Core.installedPrograms().map(p => [p.name, p.command])")),
             QStringLiteral(R"([["Arquivos","dolphin"]])"));
    // One that is installed later is there the next time.
    put("y.desktop", "[Desktop Entry]\nType=Application\nName=Zoo\nExec=dolphin zoo\n");
    QCOMPARE(run(engine, QStringLiteral("Core.installedPrograms().length")), QStringLiteral("2"));
}

// The installed version hides options that it does not have.
void TestBridge::versions()
{
    const QString state =
        QStringLiteral("['media.visualizer_rate', 'general.legacy_mode'].map(ex)"
                       ".map(o => [o.hidden, o.lockReason === Option.NotAvailable,"
                       " o.target.findOptions(o.title).includes(o)])");
    for (const auto &[minor, expected] : {
             std::pair{1U, "[[true,true,false],[false,false,true]]"},
             std::pair{2U, "[[false,false,true],[false,false,true]]"},
             std::pair{5U, "[[false,false,true],[true,true,false]]"},
         }) {
        const std::unique_ptr<CoreBridge> core = makeCore({.major = 1, .minor = minor});
        QQmlEngine engine;
        QCOMPARE(run(engine, state), QString::fromLatin1(expected));
    }
}

void TestBridge::editing_data()
{
    QTest::addColumn<QString>("expression");
    QTest::addColumn<QString>("expected");
    const auto row = [](const char *name, const char *expression, const char *expected) {
        QTest::newRow(name) << QString::fromUtf8(expression) << QString::fromUtf8(expected);
    };

    // §6.3: what the files set
    row("set in the files",
        "(o => [o.isSet, o.value, o.effectiveValue, o.savedValue, o.isModified, "
        "o.effectiveSource === Option.FromScope])(ex('panel.height'))",
        "[true,40,40,40,false,true]");
    row("nothing is modified",
        "[Core.hasUnsavedChanges, Core.targets[0].hasUnsavedChanges, "
        "Core.targets[0].modifiedOptions.length]",
        "[false,false,0]");
    row("overriddenOn",
        "[Array.from(ex('panel.height').overriddenOn), ex('panel.accent').overriddenOn.length]",
        R"([["DP-1"],0])");
    row("valueIn",
        "(o => [o.valueIn(''), o.valueIn('DP-1'), o.valueIn('DP-2') === undefined, "
        "o.savedValueIn('DP-1'), o.isSetIn('DP-1'), o.isSetIn('DP-2')])(ex('panel.height'))",
        "[40,24,true,24,true,false]");
    row("a color of the files", "ex('panel.accent').value", R"("#abcdefFF")");
    row("unknown fields stay in the core", "ex('panel.entries').value",
        R"([{"id":"clock"},{"enabled":false,"id":"tray"}])");
    row("a deprecated option of the files is shown", "ex('panel.autohide').hidden", "false");
    row("invalid values",
        "(o => [o.invalid, o.value, Array.from(o.problems, p => [p.code === Issue.WrongType, "
        "p.path, p.optionId])])(ex('idle.timeout'))",
        R"([true,"soon",[[true,[],"idle.timeout"]]])");
    row("parts that are invalid",
        "Array.from(ex('panel.hidden_items').problems, p => [p.path, p.code === Issue.BadFormat])",
        "[[[1],true],[[2],false]]");

    // §5.4: the scope
    row("scope of a monitor",
        "[on('DP-1').ok, Core.targets[0].scopeMonitor, ex('panel.height').value, "
        "ex('panel.accent').inScope, ex('panel.accent').lockReason === Option.NotInScope, "
        "ex('workspaces.first').inScope, ex('workspaces.first').editable]",
        R"([true,"DP-1",24,false,true,true,true])");
    row("inherited from the global value",
        "[on('DP-2').ok, (o => [o.isSet, o.value === undefined, o.effectiveValue, "
        "o.effectiveSource === Option.FromGlobal])(ex('panel.height'))]",
        "[true,[false,true,40,true]]");
    row("a condition in the scope",
        "[ex('panel.height').disabled, on('HDMI-A-1').ok, ex('panel.height').disabled, "
        "ex('panel.height').ineffective]",
        "[false,true,true,false]");
    row("back to the global scope", "[on('DP-1').ok, on('').ok, ex('panel.height').value]",
        "[true,true,40]");
    row("a bad monitor name",
        "[no(on('../x'), 'UnsupportedMonitor'), no(on('a\\ud800'), 'UnsupportedMonitor'), "
        "Core.targets[0].scopeMonitor]",
        R"([[],[],""])");
    row("no monitor scope",
        "(t => [no(t.setScopeMonitor('DP-1'), 'NoMonitorScope'), "
        "t.setScopeMonitor('').ok])(Core.targets[1])",
        "[[],true]");

    // §6.7: the edits
    row("set",
        "(o => [o.set(50).ok, o.value, o.effectiveValue, o.savedValue, o.isModified, "
        "Array.from(o.modifiedScopes)])(ex('panel.height'))",
        R"([true,50,50,40,true,[""]])");
    row("set, in a monitor scope",
        "(o => [on('DP-2').ok, o.set(50).ok, o.value, o.valueIn(''), Array.from(o.overriddenOn), "
        "Array.from(o.modifiedScopes), o.isModified, on('').ok, o.isModified, "
        "o.isModifiedInAnyScope])(ex('panel.height'))",
        R"([true,true,50,40,["DP-1","DP-2"],["DP-2"],true,true,false,true])");
    row("an accepted edit has no issues", "ex('panel.height').set(50)",
        R"({"ok":true,"issues":[]})");
    row("refused",
        "(o => [no(o.set(200), 'AboveMaximum'), o.value, o.isModified, "
        "o.set(200).issues[0].optionId])(ex('panel.height'))",
        R"([[],40,false,"panel.height"])");
    row("back to the saved value",
        "(o => [o.set(50).ok, o.set(40).ok, o.isModified, Core.hasUnsavedChanges])"
        "(ex('panel.height'))",
        "[true,true,false,false]");
    row("back to the saved value, in the spelling of the schema",
        "(o => [o.set('Fill').ok, o.set('Fit').ok, o.value, o.isModified])"
        "(ex('wallpaper.fill_mode'))",
        R"([true,true,"fit",false])");
    row("unsaved changes",
        "[ex('panel.height').set(50).ok, sm('mood').set('Loud').ok, "
        "Core.targets.map(t => ids(t.modifiedOptions)), Core.targets.map(t => "
        "t.hasUnsavedChanges), "
        "Core.hasUnsavedChanges]",
        R"([true,true,["panel.height","mood"],[true,true],true])");
    row("a condition follows the edit",
        "[ex('panel.enabled').set(false).ok, ex('panel.height').disabled, "
        "ex('panel.height').ineffective, ex('panel.height').set(50).ok]",
        "[true,true,true,true]");
    row("setAt",
        "(o => [o.setAt([1, 'id'], 'battery').ok, o.value[1], no(o.setAt([5, 'id'], 'clock'), "
        "'BadPath'), no(o.setAt([0, 'id'], 'nope'), 'NotAllowed')])(ex('panel.entries'))",
        R"([true,{"enabled":false,"id":"battery"},[5,"id"],[0,"id"]])");
    row("setAt, a value that is not set",
        "(o => [o.setAt(['top'], 9).ok, o.value])(ex('panel.margins'))",
        R"([true,{"bottom":0,"left":8,"right":8,"top":9}])");
    row("insertAt",
        "(o => [o.insertAt([], 2, {id: 'spacer'}).ok, o.insertAt([], 0, "
        "o.schema.items.newValue()).ok,"
        " o.value.map(i => i.id), no(o.insertAt([], -1, {id: 'clock'}), 'BadPath'), "
        "no(o.insertAt([], 9, {id: 'clock'}), 'BadPath')])(ex('panel.entries'))",
        R"([true,true,["spacer","clock","tray","spacer"],[],[9]])");
    row("removeAt",
        "(o => [o.removeAt([0]).ok, o.value.map(i => i.id), no(o.removeAt([0]), 'TooFewItems')])"
        "(ex('panel.entries'))",
        R"([true,["tray"],[]])");
    row("move",
        "(o => [o.move([], 1, 0).ok, o.value.map(i => i.id), no(o.move([], 0, -1), 'BadPath'), "
        "no(o.move([], -1, 0), 'BadPath')])(ex('panel.entries'))",
        R"([true,["tray","clock"],[],[]])");
    row("a position that is not one",
        "(o => [undefined, null, NaN, Infinity, -1, 1.9, '1', true, [1], {}].map(at => "
        "[no(o.move([], at, 1), 'BadPath'), no(o.move([], 0, at), 'BadPath'), "
        "no(o.insertAt([], at, {id: 'clock'}), 'BadPath')].filter(path => path.length === "
        "0).length)"
        ".concat(o.isModified))(ex('panel.entries'))",
        "[3,3,3,3,3,3,3,3,3,3,false]");
    row("a position after every int",
        "(o => [no(o.move([], 4294967296, 1), 'BadPath'), "
        "no(o.insertAt([], 4294967296, {id: 'clock'}), 'BadPath')])(ex('panel.entries'))",
        "[[4294967296],[4294967296]]");
    row("move, not ordered", "no(ex('panel.hidden_items').move([], 0, 1), 'NotOrdered')", "[]");
    row("addEntry",
        "(o => [o.addEntry([], 'tv', {label: 'TV'}).ok, o.value.tv, "
        "no(o.addEntry([], 'tv', {label: 'TV'}), 'DuplicateKey'), "
        "no(o.addEntry([], '?', {label: 'TV'}), 'BadKey')])(ex('media.players'))",
        R"([true,{"label":"TV"},["tv"],["?"]])");
    row("renameKey",
        "(o => [o.renameKey([], 'music', 'songs').ok, o.value.songs.label, 'music' in o.value, "
        "no(o.renameKey([], 'nope', 'x'), 'BadPath')])(ex('media.players'))",
        R"([true,"Music",false,["nope"]])");
    row("reset",
        "(o => [o.resettable, o.reset().ok, o.isSet, o.effectiveValue, o.savedValue, o.isModified, "
        "o.resettable, o.reset().ok])(ex('panel.height'))",
        "[true,true,false,32,40,true,false,true]");
    row("nothing to reset in the scope",
        "(o => [on('DP-2').ok, o.resettable, o.reset().ok, o.isModifiedInAnyScope])"
        "(ex('panel.height'))",
        "[true,false,true,false]");
    row("reset, an override",
        "(o => [on('DP-1').ok, o.reset().ok, o.effectiveValue, o.overriddenOn.length])"
        "(ex('panel.height'))",
        "[true,true,40,0]");
    row("reset, a value of the wrong type",
        "(o => [o.resettable, o.reset().ok, o.invalid, o.effectiveValue])(ex('idle.timeout'))",
        "[true,true,false,300000]");
    row("revert", "(o => [o.set(50).ok, o.revert().ok, o.value, o.isModified])(ex('panel.height'))",
        "[true,true,40,false]");
    row("revert, only this scope",
        "(o => [o.set(50).ok, on('DP-1').ok, o.set(60).ok, o.revert().ok, o.value, "
        "Array.from(o.modifiedScopes)])(ex('panel.height'))",
        R"([true,true,true,true,24,[""]])");
    row("revertIn, another scope",
        "(o => [o.set(50).ok, on('DP-1').ok, o.set(60).ok, o.revertIn('').ok, o.value, "
        "Array.from(o.modifiedScopes), o.revertIn('DP-1').ok, o.value, o.isModified, "
        "Core.targets[0].scopeMonitor])(ex('panel.height'))",
        R"([true,true,true,true,60,["DP-1"],true,24,false,"DP-1"])");
    row("revertIn, without changes",
        "(o => [o.set(50).ok, o.revertIn('DP-1').ok, o.revertIn('a/b').ok, o.value])"
        "(ex('panel.height'))",
        "[true,true,true,50]");
    row("discardChanges",
        "[ex('panel.height').set(50).ok, on('DP-1').ok, ex('panel.height').reset().ok, "
        "Core.targets[0].discardChanges().ok, ex('panel.height').value, "
        "ex('panel.height').valueIn(''), Core.hasUnsavedChanges]",
        "[true,true,true,true,24,40,false]");

    // §6.6: locked parts
    row("a command",
        "(o => [no(o.set(['x']), 'Command'), no(o.setAt([0], 'x'), 'Command'), "
        "no(o.reset(), 'Command'), o.resettable])(ex('idle.lock_command'))",
        "[[],[],[],false]");
    row("commands inside",
        "(o => [no(o.set([]), 'CommandInside'), no(o.reset(), 'CommandInside'), "
        "no(o.removeAt([0]), 'CommandInside'), no(o.setAt([0, 'action'], 'x'), 'Command'), "
        "o.resettable, o.editable, o.setAt([0, 'seconds'], 10).ok, o.value])(ex('idle.steps'))",
        R"([[],[],[0],[0,"action"],false,true,true,)"
        R"([{"action":["run","me"],"name":"dim","seconds":10}]])");
    row("read only", "(o => [no(o.set(2), 'ReadOnly'), o.isSet])(ex('general.config_version'))",
        "[[],false]");
    row("monitors only", "no(ex('workspaces.first').set('2'), 'NotInScope')", "[]");

    // §3: values from QML
    row("numbers", "[3, 3.5, -0].map(v => (o => o.set(v).ok ? o.value : null)(sm('free')))",
        "[3,3.5,null]");
    row("large numbers",
        "[1e30, -1e30, 9007199254740991].map(v => (o => o.set(v).ok ? o.value === v : null)"
        "(sm('any')))",
        "[true,true,true]");
    row("not a number",
        "[NaN, Infinity, -Infinity].map(v => no(ex('appearance.scale').set(v), 'NotFinite'))",
        "[[],[],[]]");
    row("not whole", "no(ex('panel.height').set(40.5), 'WrongType')", "[]");
    row("beyond the whole numbers",
        "no(sm('shared').setAt(['size'], 9007199254740992), 'AboveMaximum')", R"(["size"])");
    row("no value",
        "[undefined, null, () => 1, new Date(0), Core.toColor('#112233FF'), '3', true, [3], {}]"
        ".map(v => no(ex('panel.height').set(v), 'WrongType'))",
        "[[],[],[],[],[],[],[],[],[]]");
    row("no value, in a list",
        "[undefined, null].map(v => no(ex('panel.hidden_items').set(['a', v]), 'WrongType'))",
        "[[1],[1]]");
    row("half a character",
        "[no(ex('weather.location').set('a\\ud800'), 'BadCharacter'), "
        "no(ex('media.players').addEntry([], 'ab\\ud800', {label: 'x'}), 'BadKey').length, "
        "ex('weather.location').set('\\ud83c\\udf27').ok, ex('weather.location').value]",
        "[[],1,true,\"\U0001F327\"]");
    row("too deep",
        "(() => { let v = 1; for (let i = 0; i < 500; ++i) v = [v]; "
        "return [no(ex('panel.hidden_items').set([v]), 'WrongType'), "
        "no(ex('panel.margins').setAt(['top'], v), 'WrongType')] })()",
        R"([[0],["top"]])");
    row("a list of another option",
        "(o => [o.set(o.defaultValue).ok, o.set(ex('panel.enabled').keywords).ok, o.value])"
        "(ex('panel.hidden_items'))",
        R"([true,true,["bar","taskbar"]])");
    row("a bad step",
        "[[-1], [0.5], [null], [{}]].map(p => no(ex('panel.entries').setAt(p, 1), "
        "'BadPath').length)",
        "[1,1,1,1]");
    row("a text for an index", "no(ex('panel.entries').setAt(['0', 'id'], 'tray'), 'BadPath')",
        R"(["0","id"])");
}

void TestBridge::editing()
{
    QFETCH(const QString, expression);
    QFETCH(const QString, expected);
    const std::unique_ptr<CoreBridge> core = makeCoreWithFiles();
    QQmlEngine engine;
    QCOMPARE(run(engine, expression), expected);
}

void TestBridge::messages_data()
{
    QTest::addColumn<QString>("edit");
    QTest::addColumn<QString>("message");
    const auto row = [](const char *edit, const char *message) {
        QTest::newRow(edit) << QString::fromUtf8(edit) << QString::fromUtf8(message);
    };
    row("ex('panel.height').set('x')", "This value has the wrong type.");
    row("ex('panel.height').set(1)", "This number must be at least 16.");
    row("ex('panel.height').set(97)", "This number must be at most 96.");
    row("ex('appearance.scale').set(0)", "This number must be more than 0.");
    row("sm('free').set(2.5)", "This number must be more than 2.5.");
    row("sm('shared').setAt(['size'], -1e300)", "This number is too small.");
    row("sm('shared').setAt(['size'], 1e300)", "This number is too large.");
    row("ex('appearance.scale').set(NaN)", "This is not a finite number.");
    row("ex('panel.position').set('up')", "This value is not one of the choices.");
    row("ex('panel.accent').set('red')", "This text does not have the expected form.");
    row("ex('weather.location').set('\\u0007')", "This text has a character that is not allowed.");
    row("ex('media.players').setAt(['music', 'label'], '')", "This text can't be empty.");
    row("ex('media.players').setAt(['music', 'label'], 'x'.repeat(65))",
        "This text is too long. The maximum length is 64.");
    row("ex('panel.entries').set([])", "There are too few items. The minimum is 1.");
    row("ex('panel.hidden_items').set(Array(101).fill('a'))",
        "There are too many items. The maximum is 100.");
    row("ex('panel.hidden_items').set(['a', 'a'])", "This item is already in the list.");
    row("ex('panel.entries').set([{}])", "The field \"Item\" is required.");
    row("sm('pair').set({})", "The field \"key\" is required.");
    row("sm('word').set('ab')", "This text is too short. The minimum length is 3.");
    row("ex('panel.entries').setAt([0], {id: 'tray', size: 1})", "This name is not allowed here.");
    row("ex('media.players').addEntry([], 'music', {label: 'x'})",
        "There is already an entry with this name.");
    row("ex('game_mode.options').set({})", "There are too few entries. The minimum is 1.");
    row("ex('game_mode.options').set(Array.from({length: 101}).reduce((all, _, i) => "
        "{ all['a' + i] = 1; return all }, {}))",
        "There are too many entries. The maximum is 100.");
    row("ex('general.config_version').set(2)", "This value can't be changed.");
    row("ex('idle.lock_command').set([])",
        "This is a command. It can only be changed in the program's own file.");
    row("ex('idle.steps').reset()",
        "This holds a command, which can only be changed in the program's own file.");
    row("ex('workspaces.first').set('1')", "This option can't be set here.");
    row("ex('general.legacy_mode').set(true)", "The installed version does not have this option.");
    row("ex('panel.hidden_items').move([], 0, 1)", "The order of this list can't be changed.");
    row("ex('panel.height').setAt(['x'], 1)", "This value has no such part.");
    row("Core.targets[1].confirmUntestedVersion()", "There is no untested version to accept.");
    row("Core.targets[1].setScopeMonitor('DP-1')", "These settings can't be set for one monitor.");
    row("on('..')", "The name of this monitor is not supported.");
    // The value stays out of it, sensitive or not.
    row("ex('weather.token').set('my-secret'.repeat(30))",
        "This text is too long. The maximum length is 256.");
}

void TestBridge::messages()
{
    QFETCH(const QString, edit);
    QFETCH(const QString, message);
    // The bounds in a message are written for the locale of the user.
    QLocale::setDefault(QLocale::c());
    const std::unique_ptr<CoreBridge> core = makeCoreWithFiles(5);
    QQmlEngine engine;
    const QString result =
        run(engine, QStringLiteral("(r => [r.issues.length, r.issues[0].message])(%1)").arg(edit));
    QCOMPARE(result, QString::fromUtf8(
                         QJsonDocument(QJsonArray{1, message}).toJson(QJsonDocument::Compact)));
}

void TestBridge::limitsAreWrittenOut_data()
{
    QTest::addColumn<QLocale>("locale");
    QTest::addColumn<QString>("maximum");
    QTest::addColumn<QString>("minimum");
    QTest::newRow("C") << QLocale::c() << "60000" << "0.0001";
    QTest::newRow("English") << QLocale(QLocale::English, QLocale::UnitedStates) << "60,000"
                             << "0.0001";
    QTest::newRow("Portuguese") << QLocale(QLocale::Portuguese, QLocale::Brazil) << "60.000"
                                << "0,0001";
}

// Not as 6e+04, which Qt writes in every locale but C.
void TestBridge::limitsAreWrittenOut()
{
    QFETCH(const QLocale, locale);
    QFETCH(const QString, maximum);
    QFETCH(const QString, minimum);
    const QLocale before;
    const auto restore = qScopeGuard([&before] { QLocale::setDefault(before); });
    QLocale::setDefault(locale);
    const std::unique_ptr<CoreBridge> core = makeCoreWithFiles();
    OptionBridge *round = core->targets().at(1)->option(QStringLiteral("round"));
    QCOMPARE(round->set(60001).issues.constFirst().message,
             QStringLiteral("This number must be at most %1.").arg(maximum));
    QCOMPARE(round->set(0).issues.constFirst().message,
             QStringLiteral("This number must be at least %1.").arg(minimum));
}

void TestBridge::messagesAreTranslated()
{
    class Translator : public QTranslator
    {
      public:
        [[nodiscard]] bool isEmpty() const override { return false; }
        [[nodiscard]] QString translate(const char *context, const char *sourceText,
                                        const char * /*disambiguation*/, int /*n*/) const override
        {
            const bool known = std::string_view(context) == "Issue" &&
                               std::string_view(sourceText) == "This number must be at least %1.";
            return known ? QStringLiteral("O mínimo é %1.") : QString();
        }
    };
    Translator translator;
    QVERIFY(QCoreApplication::installTranslator(&translator));
    const std::unique_ptr<CoreBridge> core = makeCoreWithFiles();
    OptionBridge *height = core->targets().constFirst()->option(QStringLiteral("panel.height"));
    QCOMPARE(height->set(1).issues.constFirst().message, QStringLiteral("O mínimo é 16."));
    QVERIFY(QCoreApplication::removeTranslator(&translator));
}

// §14: a property's signal is emitted when it changes, once, and only then. Random edits in random
// scopes, some of them refused.
void TestBridge::signalsTellEveryChange()
{
    const std::unique_ptr<CoreBridge> core = makeCoreWithFiles();
    TargetBridge *example = core->targets().at(0);
    const TargetBridge *small = core->targets().at(1);
    const auto option = [example](const char *id) {
        return example->option(QString::fromLatin1(id));
    };
    const std::vector<std::pair<OptionBridge *, QVariantList>> choices{
        {option("panel.enabled"), {true, false}},
        {option("panel.position"), {QStringLiteral("top"), QStringLiteral("left"), 3}},
        {option("panel.height"), {24, 32, 40, 1000}},
        {option("panel.autohide"), {true, false}},
        {option("panel.accent"), {QStringLiteral("#ABCDEFFF"), QStringLiteral("#3366FFFF")}},
        {option("panel.hidden_items"), {QVariantList{}, QStringList{QStringLiteral("a")}}},
        {option("idle.timeout"), {300000, 5000}},
        {option("osd.enabled"), {true, false}},
        {option("wallpaper.directory"), {QStringLiteral("~"), QStringLiteral("/a")}},
        {option("wallpaper.fill_mode"), {QStringLiteral("Fit"), QStringLiteral("Fill")}},
        {option("workspaces.first"), {QStringLiteral("1"), QStringLiteral("2")}},
        {small->option(QStringLiteral("mood")), {QStringLiteral("Calm"), QStringLiteral("Loud")}},
    };
    constexpr std::uint32_t seed = 20261222; // the same run every time
    // NOLINTNEXTLINE(bugprone-random-generator-seed,cert-msc32-c,cert-msc51-cpp)
    std::mt19937 random(seed);
    const auto below = [&random](std::size_t count) {
        return std::uniform_int_distribution<std::size_t>(0, count - 1)(random);
    };
    Watch watch(*core);
    for (int step = 0; step < 600; ++step) {
        const auto &[edited, values] = choices[below(choices.size())];
        const std::size_t action = below(20);
        if (action == 0) {
            example->discardChanges();
        } else if (action <= 3) {
            const QStringList monitors{QString(), QStringLiteral("DP-1"), QStringLiteral("DP-2")};
            example->setScopeMonitor(monitors.at(static_cast<qsizetype>(below(3))));
        } else if (action <= 6) {
            edited->reset();
        } else if (action <= 8) {
            edited->revert();
        } else if (action == 9) {
            option("panel.margins")->setAt({QStringLiteral("top")}, static_cast<int>(below(3)));
        } else {
            edited->set(
                values.at(static_cast<qsizetype>(below(static_cast<std::size_t>(values.size())))));
        }
        const QString wrong = watch.check();
        QVERIFY2(wrong.isEmpty(), qPrintable(wrong));
    }
    // All that can change without a save is among them. `hidden` waits for the files, and what is
    // set outside for the running program.
    QSet<QByteArray> expected{
        "hasUnsavedChangesChanged",
        "modifiedOptionsChanged",
        "monitorsChanged",
        "scopeMonitorChanged",
    };
    const QMetaObject &meta = OptionBridge::staticMetaObject;
    for (int i = meta.propertyOffset(); i < meta.propertyCount(); ++i) {
        if (meta.property(i).hasNotifySignal()) {
            expected << meta.property(i).notifySignal().name();
        }
    }
    expected.remove("hiddenChanged");
    expected.remove("outsideChanged");
    expected.remove("outsideValueChanged");
    expected.remove("itemsOutsideChanged");
    QCOMPARE(watch.seen(), expected);
}

// By the time the first signal is emitted, everything else has its new state too. A handler may
// also edit.
void TestBridge::handlersSeeTheNewState()
{
    const std::unique_ptr<CoreBridge> core = makeCoreWithFiles();
    TargetBridge *target = core->targets().constFirst();
    OptionBridge *enabled = target->option(QStringLiteral("panel.enabled"));
    OptionBridge *height = target->option(QStringLiteral("panel.height"));
    int calls = 0;
    const auto whenEdited = [&] {
        ++calls;
        QCOMPARE(enabled->value(), QVariant(false));
        QCOMPARE(enabled->isModified(), true);
        QCOMPARE(height->disabled(), true);
        QCOMPARE(target->modifiedOptions(), QList<OptionBridge *>{enabled});
        QCOMPARE(target->hasUnsavedChanges(), true);
        QCOMPARE(core->hasUnsavedChanges(), true);
        QVERIFY(height->set(50).ok());
    };
    // Only for the edit: changing the scope changes `isSet` too.
    connect(enabled, &OptionBridge::isSetChanged, this, whenEdited, Qt::SingleShotConnection);
    const QSignalSpy modified(target, &TargetBridge::modifiedOptionsChanged);
    QVERIFY(enabled->set(false).ok());
    QCOMPARE(calls, 1);
    QCOMPARE(height->value(), QVariant(50));
    QCOMPARE(target->modifiedOptions(), (QList<OptionBridge *>{enabled, height}));
    QVERIFY(!modified.isEmpty());

    connect(target, &TargetBridge::scopeMonitorChanged, this, [&] {
        ++calls;
        QCOMPARE(target->scopeMonitor(), QStringLiteral("DP-1"));
        QCOMPARE(height->value(), QVariant(24));
    });
    connect(height, &OptionBridge::valueChanged, this, [&] {
        ++calls;
        QCOMPARE(target->scopeMonitor(), QStringLiteral("DP-1"));
    });
    QVERIFY(target->setScopeMonitor(QStringLiteral("DP-1")).ok());
    QCOMPARE(calls, 3);
}

void TestBridge::handlersMayEdit_data()
{
    QTest::addColumn<bool>("more");
    QTest::newRow("undo the edit") << false;
    QTest::newRow("undo it, and change something else") << true;
}

// Edits that a handler makes are told as if they came after the one it handles.
void TestBridge::handlersMayEdit()
{
    QFETCH(const bool, more);
    const auto height = [](const CoreBridge &core) {
        return core.targets().constFirst()->option(QStringLiteral("panel.height"));
    };
    const auto edit = [&height](const CoreBridge &core) { QVERIFY(height(core)->set(50).ok()); };
    const auto handle = [&height, more](const CoreBridge &core) {
        TargetBridge *target = core.targets().constFirst();
        QCOMPARE(core.hasUnsavedChanges(), true);
        if (more) {
            QVERIFY(target->option(QStringLiteral("panel.enabled"))->set(false).ok());
            QVERIFY(target->setScopeMonitor(QStringLiteral("DP-1")).ok());
            QVERIFY(target->setScopeMonitor({}).ok());
        }
        QVERIFY(height(core)->revert().ok());
        QCOMPARE(core.hasUnsavedChanges(), more); // at once, only the signals wait
    };

    const std::unique_ptr<CoreBridge> after = makeCoreWithFiles();
    const Watch expected(*after);
    edit(*after);
    handle(*after);

    const std::unique_ptr<CoreBridge> inside = makeCoreWithFiles();
    const Watch watch(*inside);
    connect(
        height(*inside), &OptionBridge::valueChanged, this, [&] { handle(*inside); },
        Qt::SingleShotConnection);
    edit(*inside);
    QCOMPARE(watch.counts(), expected.counts());
}

// The signals of one change of scope come before those of the next, also when a handler makes it.
void TestBridge::handlersMayChangeTheScope()
{
    const std::unique_ptr<CoreBridge> core = makeCoreWithFiles();
    TargetBridge *target = core->targets().constFirst();
    const OptionBridge *height = target->option(QStringLiteral("panel.height"));
    QStringList heard;
    connect(target, &TargetBridge::scopeMonitorChanged, this,
            [&heard] { heard << QStringLiteral("scope"); });
    connect(height, &OptionBridge::valueChanged, this,
            [&heard] { heard << QStringLiteral("height"); });
    connect(
        height, &OptionBridge::valueChanged, this,
        [target] { QVERIFY(target->setScopeMonitor(QStringLiteral("DP-2")).ok()); },
        Qt::SingleShotConnection);
    QVERIFY(target->setScopeMonitor(QStringLiteral("DP-1")).ok());
    QCOMPARE(target->scopeMonitor(), QStringLiteral("DP-2"));
    const QStringList once{QStringLiteral("height"), QStringLiteral("scope")};
    QCOMPARE(heard, once + once);
}

void TestBridge::handlersThatNeverAgree_data()
{
    QTest::addColumn<QString>("second");
    QTest::newRow("set") << "set";
    QTest::newRow("reset") << "reset";
    QTest::newRow("revert") << "revert";
    QTest::newRow("discard") << "discard";
    QTest::newRow("scope") << "scope";
}

// Two handlers that undo what the other did would go on forever. After many changes in a row, the
// next ones are refused, so all that happened is told and the app goes on.
void TestBridge::handlersThatNeverAgree()
{
    QFETCH(const QString, second);
    const std::unique_ptr<CoreBridge> core = makeCoreWithFiles();
    TargetBridge *target = core->targets().constFirst();
    OptionBridge *height = target->option(QStringLiteral("panel.height"));
    const auto other = [&] {
        if (second == QStringLiteral("set")) {
            return height->set(50);
        }
        if (second == QStringLiteral("reset")) {
            return height->reset();
        }
        if (second == QStringLiteral("revert")) {
            return height->revert();
        }
        if (second == QStringLiteral("discard")) {
            return target->discardChanges();
        }
        return target->setScopeMonitor(target->scopeMonitor().isEmpty() ? QStringLiteral("DP-1")
                                                                        : QString());
    };
    constexpr std::size_t limit = TargetBridge::kMaxChangesInARow;
    std::size_t calls = 0;
    std::size_t accepted = 0;
    const auto handle = [&](const auto &change) {
        if (++calls > 10 * limit) {
            return; // so that this test ends without a limit too
        }
        const EditResultValue result = change();
        if (result.ok()) {
            ++accepted;
            return;
        }
        QCOMPARE(result.issues.size(), 1);
        QCOMPARE(result.issues.constFirst().code, IssueCodes::Busy);
        QCOMPARE(result.issues.constFirst().message,
                 QStringLiteral("Another change is still running. Try again in a moment."));
    };
    connect(height, &OptionBridge::valueChanged, this, [&] { handle(other); });
    connect(height, &OptionBridge::valueChanged, this, [&] {
        // Each scope has a height of its own, so here both change the scope.
        handle([&] { return second == QStringLiteral("scope") ? other() : height->set(45); });
    });
    QVariant heard;
    connect(height, &OptionBridge::valueChanged, this, [&] { heard = height->value(); });

    QTest::ignoreMessage(QtWarningMsg,
                         "HyprConfig: more than 1000 changes in a row in \"example_shell\". Do two "
                         "signal handlers undo each other's changes?");
    QVERIFY(height->set(60).ok());
    QCOMPARE(accepted, limit - 1); // the first change is not made by a handler
    QVERIFY(calls > accepted);
    QCOMPARE(heard, height->value());

    height->disconnect();
    QVERIFY(height->set(70).ok());
    QCOMPARE(height->value(), QVariant(70));
}

// Only changes that handlers make count as being in a row, and a handler may make many.
void TestBridge::manyChanges()
{
    QTest::failOnWarning();
    constexpr int limit = TargetBridge::kMaxChangesInARow;
    const std::unique_ptr<CoreBridge> core = makeCoreWithFiles();
    const TargetBridge *target = core->targets().constFirst();
    OptionBridge *height = target->option(QStringLiteral("panel.height"));
    const auto change = [height](int count) {
        for (int i = 0; i < count; ++i) {
            QVERIFY(height->set(40 + (i % 2)).ok());
        }
    };
    change(2 * limit);
    connect(
        target->option(QStringLiteral("panel.enabled")), &OptionBridge::valueChanged, this,
        [&] { change(limit - 1); }, Qt::SingleShotConnection);
    QVERIFY(target->option(QStringLiteral("panel.enabled"))->set(false).ok());
    QVERIFY(!QTest::currentTestFailed());
}

void TestBridge::bindingsFollowEdits()
{
    const std::unique_ptr<CoreBridge> core = makeCoreWithFiles();
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(R"(
        import QtQml
        import HyprConfig.Core
        QtObject {
            required property Option option
            readonly property Target target: option.target
            readonly property var top: Core.valueAt(option.effectiveValue, ["top"])
            readonly property string title: target.modifiedOptions.map(o => o.title).join()
            readonly property bool saved: !Core.hasUnsavedChanges && !option.isModified
        })",
                      QUrl(QStringLiteral("test.qml")));
    OptionBridge *margins = core->targets().constFirst()->option(QStringLiteral("panel.margins"));
    const std::unique_ptr<QObject> object(component.createWithInitialProperties(
        {{QStringLiteral("option"), QVariant::fromValue(margins)}}));
    QVERIFY2(object, qPrintable(component.errorString()));
    const auto shown = [&object] {
        return QVariantList{
            object->property("top"),
            object->property("title"),
            object->property("saved"),
        };
    };
    QCOMPARE(shown(), (QVariantList{4.0, QString(), true}));
    QVERIFY(margins->setAt({QStringLiteral("top")}, 9).ok());
    QCOMPARE(shown(), (QVariantList{9.0, QStringLiteral("Margins"), false}));
    QVERIFY(margins->revert().ok());
    QCOMPARE(shown(), (QVariantList{4.0, QString(), true}));
}

// Every number of JavaScript is a double, but a file must get 50 and not 50.0.
void TestBridge::wholeNumbersStayWhole()
{
    const std::unique_ptr<CoreBridge> core = makeCoreWithFiles();
    TargetBridge *target = core->targets().constFirst();
    const core::schema::SchemaFile schema = exampleSchema(); // the same options as in the target
    const auto kindOf = [target, &schema](const char *id, const QVariant &value) {
        const core::schema::Option *found = schema.catalog.find(id);
        const auto index = static_cast<std::size_t>(found - schema.catalog.options.data());
        [&] { QVERIFY(target->option(QString::fromLatin1(id))->set(value).ok()); }();
        return target->values().value(index, {})->kind();
    };
    QCOMPARE(kindOf("panel.height", 50.0), core::json::Kind::Integer);
    QCOMPARE(kindOf("appearance.scale", 2.0), core::json::Kind::Integer);
    QCOMPARE(kindOf("appearance.scale", 1.25), core::json::Kind::Number);
}

// The state of the target `small`, with the names of its enum values.
QString stateOfSmall(QQmlEngine &engine)
{
    return run(engine,
               QStringLiteral(
                   "(named => (t => [named(t.status, 'Detecting Loading Ready Unsupported Failed'),"
                   " named(t.versionState,"
                   "       'VersionUnknown VersionExact VersionUntested VersionUnsupported'),"
                   " named(t.unsupportedReason,"
                   "       'None NotInstalled NotDetected TooOld NoSchema OldConfigFormat'),"
                   " t.detectedVersion, t.reportedVersion, t.schemaMin, t.schemaMax, t.title,"
                   " ids(t.pages), t.problems.map(p => p.message)])(Core.target('small')))"
                   "((value, names) => names.split(' ').find(name => Target[name] === value))"));
}

core::version::Result detected(core::schema::Version version, std::string reported)
{
    return {
        .failure = core::version::Failure::None,
        .version = version,
        .reported = std::move(reported),
        .distributor = {},
    };
}

std::vector<core::schema::SchemaFile> smallSchemas(const std::vector<std::string_view> &ranges)
{
    std::vector<core::schema::SchemaFile> files;
    files.reserve(ranges.size());
    for (const std::string_view range : ranges) {
        files.push_back(smallSchemaFor(range));
    }
    return files;
}

// A Core with one target, `small`, whose version is not known yet.
std::unique_ptr<CoreBridge> makeStartingCore(core::version::ConfirmedVersions *confirmed = nullptr)
{
    std::vector<std::unique_ptr<TargetBridge>> targets;
    targets.push_back(std::make_unique<TargetBridge>(QStringLiteral("small"),
                                                     QStringLiteral("The program"), confirmed));
    return std::make_unique<CoreBridge>(std::move(targets));
}

constexpr std::string_view kOldRange = R"({ "min": "1.0.0", "max": "1.2.0" })";
constexpr std::string_view kNewRange = R"({ "min": "1.4.0", "max": "1.5.0" })";

void TestBridge::detectedVersions_data()
{
    using core::version::Failure;
    QTest::addColumn<int>("failure");
    QTest::addColumn<int>("minor"); // of the version, which is 1.<minor>.0
    QTest::addColumn<QString>("files");
    QTest::addColumn<QString>("expected");
    const auto row = [](const char *name, Failure failure, int minor, const char *files,
                        const char *expected) {
        QTest::newRow(name) << static_cast<int>(failure) << minor << QString::fromLatin1(files)
                            << QString::fromUtf8(expected);
    };
    row("not installed", Failure::NotInstalled, 0, "two",
        R"(["Unsupported","VersionUnsupported","NotInstalled","","","","","The program","",)"
        R"(["The program is not installed."]])");
    row("not installed, and a bad schema", Failure::NotInstalled, 0, "bad",
        R"(["Unsupported","VersionUnsupported","NotInstalled","","","","","The program","",)"
        R"(["The program is not installed."]])");
    row("no version", Failure::NotDetected, 0, "two",
        R"(["Unsupported","VersionUnsupported","NotDetected","","as reported","","",)"
        R"("The program","",["HyprConfig could not find out the version of The program."]])");
    row("no schema", Failure::None, 1, "none",
        R"(["Unsupported","VersionUnsupported","NoSchema","1.1.0","as reported","","",)"
        R"("The program","",["HyprConfig has no options for The program."]])");
    row("too old", Failure::None, 3, "new",
        R"(["Unsupported","VersionUnsupported","TooOld","1.3.0","as reported","","",)"
        R"("The program","",)"
        R"(["The program 1.3.0 is older than the versions that HyprConfig knows."]])");
    row("the old configuration", Failure::None, 4, "old",
        R"(["Unsupported","VersionUnsupported","OldConfigFormat","1.4.0","as reported","","",)"
        R"("The program","",["The program is using the old format of its configuration, )"
        R"(hyprland.conf, and HyprConfig only works with the new one. Move your configuration to )"
        R"(hyprland.lua and log in again. Move all of it: once there is a hyprland.lua, )"
        R"(The program ignores hyprland.conf."]])");
    row("a bad schema", Failure::None, 1, "bad",
        R"(["Failed","VersionUnknown","None","1.1.0","as reported","","","The program","",)"
        R"(["HyprConfig's own file small/1.0.json is not valid."]])");
    row("exact", Failure::None, 4, "two",
        R"(["Loading","VersionExact","None","1.4.0","as reported","1.4.0","1.5.0","Small","",[]])");
    row("in a gap", Failure::None, 3, "two",
        R"(["Loading","VersionUntested","None","1.3.0","as reported","1.0.0","1.2.0","Small","",[]])");
    row("newer than all", Failure::None, 5, "two",
        R"(["Loading","VersionUntested","None","1.5.0","as reported","1.4.0","1.5.0","Small","",[]])");
    row("no upper bound", Failure::None, 9, "open",
        R"(["Loading","VersionExact","None","1.9.0","as reported","1.0.0","","Small","",[]])");
}

// §5.1 and §5.2: what a target says once the core has looked for the program and its schema.
void TestBridge::detectedVersions()
{
    QFETCH(const int, failure);
    QFETCH(const int, minor);
    QFETCH(const QString, files);
    QFETCH(const QString, expected);
    core::version::Result result =
        detected({.major = 1, .minor = static_cast<std::uint32_t>(minor)}, "as reported");
    result.failure = static_cast<core::version::Failure>(failure);
    if (result.failure != core::version::Failure::None) {
        result.version.reset();
    }
    if (result.failure == core::version::Failure::NotInstalled) {
        result.reported.clear();
    }
    result.oldConfigFormat = files == u"old";
    std::variant<std::vector<core::schema::SchemaFile>, core::schema::LoadError> schemas;
    if (files == u"bad") {
        schemas = core::schema::LoadError{.file = "1.0.json", .error = {}};
    } else if (files == u"two" || files == u"old") {
        schemas = smallSchemas({kOldRange, kNewRange});
    } else if (files == u"new") {
        schemas = smallSchemas({kNewRange});
    } else if (files == u"open") {
        schemas = smallSchemas({R"({ "min": "1.0.0", "max": null })"});
    }

    const std::unique_ptr<CoreBridge> core = makeStartingCore();
    QQmlEngine engine;
    QCOMPARE(
        stateOfSmall(engine),
        QStringLiteral(R"(["Detecting","VersionUnknown","None","","","","","The program","",[]])"));
    Watch watch(*core);
    core->targets().constFirst()->setDetected(result, std::move(schemas));
    const QString wrong = watch.check();
    QVERIFY2(wrong.isEmpty(), qPrintable(wrong));
    QCOMPARE(stateOfSmall(engine), expected);
}

// Nothing can be seen or edited until the target is Ready.
void TestBridge::startOfATarget()
{
    const std::unique_ptr<CoreBridge> core = makeStartingCore();
    TargetBridge *target = core->targets().constFirst();
    QQmlEngine engine;
    const QString nothing = QStringLiteral(
        "(t => [ids(t.pages), t.hasMonitorScope, t.option('mood'), t.findOptions('mood').length,"
        " t.hasUnsavedChanges, no(t.setScopeMonitor('DP-1'), 'NoMonitorScope'),"
        " t.setScopeMonitor('').ok, t.discardChanges().ok])(Core.targets[0])");
    const QString none = QStringLiteral(R"(["",false,null,0,false,[],true,true])");
    QCOMPARE(run(engine, nothing), none);
    Watch watch(*core);

    std::vector<core::schema::SchemaFile> files = smallSchemas({kOldRange});
    std::vector<core::schema::SavedValue> saved;
    saved.push_back(savedValue(files.front(), "mood", "", R"("Loud")"));
    target->setDetected(detected({.major = 1}, "1.0.0"), std::move(files));
    QCOMPARE(target->status(), TargetBridge::Loading);
    QCOMPARE(run(engine, nothing), none);
    QCOMPARE(watch.check(), QString());

    target->setSaved(std::move(saved));
    QCOMPARE(watch.check(), QString());
    QVERIFY(watch.seen().contains("pagesChanged"));
    QCOMPARE(stateOfSmall(engine),
             QStringLiteral(R"(["Ready","VersionExact","None","1.0.0","1.0.0","1.0.0","1.2.0",)"
                            R"("Small","page",[]])"));
    QCOMPARE(run(engine, QStringLiteral(
                             "(o => [o.value, o.editable, o.isModified, o.set('Calm').ok, o.value,"
                             " ids(o.target.findOptions('mood')), ids(o.target.modifiedOptions)])"
                             "(sm('mood'))")),
             QStringLiteral(R"(["Loud",true,false,true,"Calm","mood","mood"])"));
}

// §5.1, "A file that becomes unreadable while the user edits".
void TestBridge::unreadableFiles()
{
    const std::unique_ptr<CoreBridge> core = makeCoreWithFiles();
    TargetBridge *target = core->targets().constFirst();
    QVERIFY(target->option(QStringLiteral("panel.height"))->set(50).ok());
    QQmlEngine engine;
    Watch watch(*core);
    target->setUnreadable({
        {.why = core::IssueCode::ParseFailed, .name = QStringLiteral("~/a.json")},
        {.why = core::IssueCode::FileTooLarge, .name = QStringLiteral("~/b.json")},
        {.why = core::IssueCode::ReadFailed, .name = QStringLiteral("~/c.json")},
    });
    QCOMPARE(watch.check(), QString());
    QCOMPARE(run(engine,
                 QStringLiteral("(t => [t.status === Target.Failed, t.problems.map(p => p.message),"
                                " ids(t.pages), ids(t.modifiedOptions)])(Core.targets[0])")),
             QStringLiteral(R"([true,["~/a.json has a mistake, so it can't be read.",)"
                            R"("~/b.json is too large to be read.","~/c.json can't be opened."],)"
                            R"("panel appearance behavior system","panel.height"])"));

    // The options keep their values, and take no edit. Another scope can still be looked at.
    QCOMPARE(run(engine,
                 QStringLiteral("(o => [o.value, o.isModified, o.editable, o.resettable,"
                                " o.lockReason === Option.TargetNotReady,"
                                " ex('idle.lock_command').lockReason === Option.TargetNotReady,"
                                " no(o.set(60), 'TargetNotReady'), no(o.reset(), 'TargetNotReady'),"
                                " no(o.revert(), 'TargetNotReady'),"
                                " no(o.setAt([true], 1), 'TargetNotReady'), o.value,"
                                " on('DP-1').ok, o.value, on('').ok])(ex('panel.height'))")),
             QStringLiteral("[50,true,false,false,true,true,[],[],[],[],50,true,24,true]"));

    // The file can be read again: the changes are put back on top of it.
    std::vector<core::schema::SavedValue> saved;
    const core::schema::SchemaFile example = exampleSchema();
    saved.push_back(savedValue(example, "panel.height", "", "40"));
    saved.push_back(savedValue(example, "panel.autohide", "", "false"));
    target->setSaved(std::move(saved));
    QCOMPARE(run(engine, QStringLiteral("(t => [t.status === Target.Ready, t.problems.length,"
                                        " ids(t.modifiedOptions), ex('panel.height').value,"
                                        " ex('panel.height').editable, ex('panel.autohide').value,"
                                        " ex('idle.lock_command').lockReason === Option.Command])"
                                        "(Core.targets[0])")),
             QStringLiteral(R"([true,0,"panel.height",50,true,false,true])"));

    // The user can drop the changes meanwhile, for example to restore a backup.
    target->setUnreadable({{.why = core::IssueCode::ReadFailed, .name = QStringLiteral("~/a")}});
    QVERIFY(target->discardChanges().ok());
    QVERIFY(!core->hasUnsavedChanges());
    QCOMPARE(target->option(QStringLiteral("panel.height"))->value(), QVariant(40.0));
}

// §5.2: the user is asked once for each version, also after the app is closed.
void TestBridge::untestedVersions()
{
    const QTemporaryDir folder;
    QVERIFY(folder.isValid());
    const std::filesystem::path file =
        std::filesystem::path(folder.path().toStdString()) / "state" / "confirmed.json";
    const QString confirm = QStringLiteral("Core.targets[0].confirmUntestedVersion()");
    const auto start = [&](CoreBridge &core, std::uint32_t minor) {
        core.targets().constFirst()->setDetected(detected({.major = 1, .minor = minor}, "x"),
                                                 smallSchemas({kOldRange}));
        core.targets().constFirst()->setSaved({});
    };
    QQmlEngine engine;
    {
        core::version::ConfirmedVersions confirmed(file);
        const std::unique_ptr<CoreBridge> core = makeStartingCore(&confirmed);
        QCOMPARE(run(engine, QStringLiteral("no(%1, 'NotUntested')").arg(confirm)),
                 QStringLiteral("[]"));
        start(*core, 2);
        QVERIFY(!core->targets().constFirst()->untestedConfirmed());
        Watch watch(*core);
        QCOMPARE(run(engine, confirm + QStringLiteral(".ok")), QStringLiteral("true"));
        QCOMPARE(watch.counts(),
                 QStringList{QStringLiteral("untestedConfirmedChanged of small: 1")});
        QCOMPARE(watch.check(), QString());
        QCOMPARE(run(engine, confirm + QStringLiteral(".ok")), QStringLiteral("true"));
        QCOMPARE(watch.counts(), QStringList());
    }
    for (const auto &[minor, untested, known] : {
             std::tuple{2U, true, true},
             std::tuple{3U, true, false},
             std::tuple{1U, false, false},
         }) {
        core::version::ConfirmedVersions confirmed(file);
        const std::unique_ptr<CoreBridge> core = makeStartingCore(&confirmed);
        start(*core, minor);
        const TargetBridge *target = core->targets().constFirst();
        QCOMPARE(target->versionState() == TargetBridge::VersionUntested, untested);
        QCOMPARE(target->untestedConfirmed(), known);
    }
}

void TestBridge::translated_data()
{
    QTest::addColumn<QString>("expression");
    QTest::addColumn<QString>("expected");
    const auto row = [](const char *name, const char *expression, const char *expected) {
        QTest::newRow(name) << QString::fromUtf8(expression) << QString::fromUtf8(expected);
    };
    row("language", "Core.language", R"("pt_BR")");
    row("target", "Core.targets[0].title", R"j("Shell de exemplo (exemplo de desenvolvimento)")j");
    row("page", "(p => [p.id, p.title, p.description])(Core.targets[0].pages[0])",
        R"(["panel","Painel","A barra na borda da tela."])");
    row("section", "(s => [s.id, s.title, s.description])(Core.targets[0].pages[0].sections[1])",
        R"(["content","Conteúdo","O que o painel mostra, do início ao fim."])");
    row("option", "(o => [o.title, o.description, o.schema.title])(ex('panel.position'))",
        R"(["Posição","Borda da tela onde o painel fica.","Posição"])");
    row("the translated words, then the English ones", "Array.from(ex('panel.enabled').keywords)",
        R"(["barra","barra de tarefas","bar","taskbar"])");
    row("search", "['POSICAO', 'taskbar'].map(text => ids(Core.targets[0].findOptions(text)))",
        R"(["panel.position","panel.enabled"])");
    row("a hint", "ex('panel.height').disabledHint",
        "\"Só vale para um painel em cima ou embaixo.\"");
    row("deprecated", "ex('panel.autohide').deprecationMessage",
        R"("Substituída por Visibilidade. Por enquanto, o shell ainda lê esta opção.")");
    row("enum",
        "(s => [Array.from(s.enumValues), Array.from(s.enumLabels)])(ex('panel.position').schema)",
        R"([["top","bottom","left","right"],["Em cima","Embaixo","À esquerda","À direita"]])");
    row("enum of numbers", "Array.from(ex('pointer.focus_mode').schema.enumDescriptions)[1]",
        R"("Um popup pega o foco quando o ponteiro entra nele.")");
    row("field", "ex('panel.margins').schema.field('left').title", R"("À esquerda")");
    row("field of an item", "ex('idle.steps').schemaAt([0, 'seconds']).title", R"("Depois de")");
    row("value of a map", "ex('game_mode.options').schema.entries.title", R"("Valor")");
    row("$ref",
        "(o => [o.title, o.description, o.schema.field('colors').title])(ex('panel.border'))",
        R"(["Borda","Cores misturadas ao longo de um ângulo.","Cores"])");
}

void TestBridge::translated()
{
    QFETCH(const QString, expression);
    QFETCH(const QString, expected);
    std::vector<std::unique_ptr<TargetBridge>> targets;
    targets.push_back(std::make_unique<TargetBridge>(
        exampleSchema(), core::schema::Version{.major = 1, .minor = 3}, exampleTranslation()));
    const CoreBridge core(std::move(targets), QStringLiteral("pt_BR"));
    QQmlEngine engine;
    QCOMPARE(run(engine, expression), expected);
}

namespace {

// Adds the texts of `node` and of every node below it to `shown`.
// NOLINTNEXTLINE(misc-no-recursion): bounded by the nesting limit of a schema.
void addTexts(const ValueSchemaBridge &node, QSet<QString> &shown)
{
    shown << node.title() << node.description();
    for (const QString &text : node.enumLabels() + node.enumDescriptions()) {
        shown << text;
    }
    if (node.items() != nullptr) {
        addTexts(*node.items(), shown);
    }
    if (node.entries() != nullptr) {
        addTexts(*node.entries(), shown);
    }
    for (const ValueSchemaBridge *field : node.fields()) {
        addTexts(*field, shown);
    }
}

} // namespace

// With each text replaced by its own key, every key of the example's translation is on some object.
// The checker makes sure that each of them matches a text (tools/tests/test_check_schemas.py), so
// the two agree on what the keys are.
void TestBridge::everyTranslationIsShown()
{
    core::schema::Translation translation = exampleTranslation();
    QSet<QString> missing;
    for (auto &[key, text] : translation.texts) {
        text = key;
        missing << QString::fromStdString(key);
    }
    for (auto &[key, words] : translation.searchWords) {
        words = {key};
        missing << QString::fromStdString(key);
    }
    QVERIFY(missing.size() > 100);

    const TargetBridge target(exampleSchema(), {.major = 1, .minor = 3}, std::move(translation));
    QSet<QString> shown{target.title()};
    for (const OptionPageBridge *page : target.pages()) {
        shown << page->title() << page->description();
        for (const OptionSectionBridge *section : page->sections()) {
            shown << section->title() << section->description();
            for (OptionBridge *option : section->options()) {
                shown << option->deprecationMessage() << option->disabledHint();
                for (const QString &word : option->keywords()) {
                    shown << word;
                }
                addTexts(*option->schema(), shown);
            }
        }
    }
    missing.subtract(shown);
    // Migrations are only there with the user's files: see tst_targetoperations.cpp.
    QCOMPARE(missing, QSet<QString>{QStringLiteral("migration/weather_token_moved:note")});
}

// The lists work as models, with their types, and every property can be in a binding.
void TestBridge::binding()
{
    const std::unique_ptr<CoreBridge> core = makeCore();
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(R"(
        import QtQml
        import QtQml.Models
        import HyprConfig.Core
        Instantiator {
            id: root
            readonly property Target target: Core.targets[0]
            property int shown: 0
            model: target.pages
            delegate: Instantiator {
                required property OptionPage modelData
                model: modelData.sections
                delegate: Instantiator {
                    required property OptionSection modelData
                    model: modelData.options
                    delegate: QtObject {
                        required property Option modelData
                        readonly property ValueSchema schema: modelData.schema
                        readonly property var state: Object.keys(modelData).map(key => modelData[key])
                        readonly property var node: Object.keys(schema).map(key => schema[key])
                        Component.onCompleted: if (state.length > 30 && node.length > 30) ++root.shown
                    }
                }
            }
        })",
                      QUrl(QStringLiteral("test.qml")));
    const std::unique_ptr<QObject> object(component.create());
    QVERIFY2(object, qPrintable(component.errorString()));
    QCOMPARE(object->property("shown").toInt(),
             static_cast<int>(exampleSchema().catalog.options.size()));
}

// Qt writes the alpha channel first, HyprConfig last.
void TestBridge::colors()
{
    QCOMPARE(CoreBridge::toColor(QStringLiteral("#11223380")), QColor(0x11, 0x22, 0x33, 0x80));
    for (const char *text : {"", "red", "#112233", "#1122334", "#1122334g", "112233445"}) {
        QVERIFY2(!CoreBridge::toColor(QString::fromLatin1(text)).isValid(), text);
    }
    const QColor color(0xAB, 0xCD, 0xEF, 0x08);
    QCOMPARE(CoreBridge::fromColor(color, true), QStringLiteral("#ABCDEF08"));
    QCOMPARE(CoreBridge::fromColor(color, false), QStringLiteral("#ABCDEFFF"));
    QCOMPARE(CoreBridge::toColor(CoreBridge::fromColor(color, true)), color);
}

// The JavaScript garbage collector leaves the bridge's objects alone.
void TestBridge::objectsBelongToCpp()
{
    const std::unique_ptr<CoreBridge> core = makeCore();
    {
        QQmlEngine engine;
        const QString expression = QStringLiteral(
            "(o => [o.schemaAt([0]), o.schema.items.field('id'), o.target, o.page].every(x => x))"
            "(ex('panel.entries'))");
        QCOMPARE(run(engine, expression), QStringLiteral("true"));
        engine.collectGarbage();
        QCOMPARE(run(engine, expression), QStringLiteral("true"));
    }
    QCOMPARE(core->targets().size(), 2);
    OptionBridge *option = core->targets().constFirst()->option(QStringLiteral("panel.entries"));
    QVERIFY(option != nullptr);
    QCOMPARE(option->schema()->items()->fields().size(), 2);
}

// The codes QML sees are the core's.
void TestBridge::issueCodes()
{
    const auto codes = QMetaEnum::fromType<IssueCodes::Code>();
    QCOMPARE(static_cast<std::size_t>(codes.keyCount()), core::kIssueCodeCount);
    for (int i = 0; i < codes.keyCount(); ++i) {
        QCOMPARE(codes.value(i), i);
        QCOMPARE(std::string_view(codes.key(i)),
                 core::issueCodeName(static_cast<core::IssueCode>(i)));
    }
}

// Compares `node`, at `path`, and every node below it with what the core says about the same path.
// Returns how many nodes it compared, or nothing when one is not the same.
// NOLINTNEXTLINE(misc-no-recursion): bounded by the nesting limit of a schema.
std::optional<int> compareLocks(const core::schema::ValueSchema &root,
                                const ValueSchemaBridge &node,
                                std::vector<core::ValuePathStep> path)
{
    const core::schema::SchemaPart part = core::schema::schemaAt(root, path);
    if (!part || part.readOnly != node.readOnly() || part.executes != node.executes()) {
        return std::nullopt;
    }
    std::vector<std::pair<core::ValuePathStep, const ValueSchemaBridge *>> below;
    if (node.items() != nullptr) {
        below.emplace_back(std::size_t{3}, node.items());
    }
    if (node.entries() != nullptr) {
        below.emplace_back(std::string("any"), node.entries());
    }
    for (const ValueSchemaBridge *field : node.fields()) {
        below.emplace_back(field->name().toStdString(), field);
    }
    int count = 1;
    for (const auto &[step, child] : below) {
        path.push_back(step);
        const std::optional<int> compared = compareLocks(root, *child, path);
        if (!compared) {
            return std::nullopt;
        }
        count += *compared;
        path.pop_back();
    }
    return count;
}

// Which parts of a value are locked is decided by the core (core/valuecheck.h). The nodes QML sees
// must say the same, or the UI would offer an edit that the core refuses.
void TestBridge::locksAsInTheCore()
{
    int nodes = 0;
    const core::schema::Translation english;
    for (const auto &make : {exampleSchema, smallSchema}) {
        const core::schema::SchemaFile file = make();
        for (const core::schema::Option &option : file.catalog.options) {
            const ValueSchemaBridge node(option.value, {}, english, nullptr);
            const std::optional<int> compared = compareLocks(option.value, node, {});
            QVERIFY2(compared.has_value(), option.id.c_str());
            nodes += compared.value_or(0);
        }
    }
    QVERIFY(nodes > 80);
}

} // namespace

QTEST_GUILESS_MAIN(TestBridge)
#include "tst_bridge.moc"
