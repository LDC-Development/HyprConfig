// Tests for the bridge (core/bridge/, docs/contracts/ui-bridge.md), as QML sees it: each row runs a
// line of QML and compares the result, written as JSON.
//
// The example schema (tests/data/schemas/README.md) covers most of the contract; a small schema
// written here covers what it does not have.

#include "core/bridge/corebridge.h"
#include "core/bridge/issuebridge.h"
#include "core/bridge/optionbridge.h"
#include "core/bridge/targetbridge.h"
#include "core/bridge/valueschemabridge.h"
#include "core/issue.h"
#include "core/schemabindings.h"
#include "core/schemaloader.h"
#include "core/valuecheck.h"

#include <cstddef>
#include <memory>
#include <optional>
#include <QColor>
#include <QMetaEnum>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QRegularExpression>
#include <QString>
#include <QTest>
#include <QtQml/qqmlextensionplugin.h>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

Q_IMPORT_QML_PLUGIN(HyprConfig_CorePlugin)

using namespace hyprconfig;
using namespace hyprconfig::bridge;
using core::schema::FileFormat;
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
        { "id": "main", "options": ["shared", "own", "mood", "mode", "tint", "free", "mixed", "cmd"] }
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
      "cmd": { "global": { "location": "main", "path": ["cmd"] } }
    },
    "migrations": []
  }
})";

core::schema::SchemaFile smallSchema()
{
    auto read = core::schema::parseSchemaFile(kSmallSchema, "small", locations());
    auto *file = std::get_if<core::schema::SchemaFile>(&read);
    if (file == nullptr) {
        const auto *error =
            std::get_if<core::schema::DocumentError>(&std::get<core::schema::FileError>(read));
        qFatal("the small schema is not valid at %s",
               error != nullptr ? error->where.c_str() : "?");
    }
    return std::move(*file);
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
        QStringLiteral("import QtQml\n"
                       "import HyprConfig.Core\n"
                       "QtObject {\n"
                       "  function ex(id) { return Core.target('example_shell').option(id) }\n"
                       "  function sm(id) { return Core.target('small').option(id) }\n"
                       "  function ids(list) { return Array.from(list, o => o.id).join(' ') }\n"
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
    void binding();
    void colors();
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

    row("newValue, an item", "ex('panel.entries').schema.items.newValue()",
        R"({"enabled":true,"id":"spacer"})");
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

// The installed version hides options that it does not have.
void TestBridge::versions()
{
    const QString state =
        QStringLiteral("['media.visualizer_rate', 'general.legacy_mode'].map(ex)"
                       ".map(o => [o.hidden, o.lockReason === Option.NotAvailable])");
    for (const auto &[minor, expected] : {
             std::pair{1U, "[[true,true],[false,false]]"},
             std::pair{2U, "[[false,false],[false,false]]"},
             std::pair{5U, "[[false,false],[true,true]]"},
         }) {
        const std::unique_ptr<CoreBridge> core = makeCore({.major = 1, .minor = minor});
        QQmlEngine engine;
        QCOMPARE(run(engine, state), QString::fromLatin1(expected));
    }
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
    for (const auto &make : {exampleSchema, smallSchema}) {
        const core::schema::SchemaFile file = make();
        for (const core::schema::Option &option : file.catalog.options) {
            const ValueSchemaBridge node(option.value, {}, nullptr);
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
