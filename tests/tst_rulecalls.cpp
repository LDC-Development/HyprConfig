// Tests for the rules of windows and workspaces, and for the environment variables
// (modules/hyprland/rulecalls.h), as calls in hyprconfig.lua. No file is written and no program of
// Hyprland runs.
//
// The values go the way of a save: the shipped schemas check them first. When a Lua interpreter is
// available (HYPRCONFIG_TEST_LUA), real Lua also runs the text, with an `hl` that prints its calls.

#include "core/luawriter.h"
#include "core/valueschema.h"
#include "listcallstext.h"
#include "modules/hyprland/configtext.h"
#include "modules/hyprland/hyprland.h"

#include <array>
#include <cstddef>
#include <initializer_list>
#include <QByteArray>
#include <QList>
#include <QTest>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

using namespace hyprconfig;
using namespace hyprconfig::modules::hyprland;
using namespace hyprconfig::tests;

namespace {

// A field of a rule, its value, and what the call has for it, with ' in place of ".
using FieldRow = std::tuple<const char *, const char *, const char *>;

constexpr auto kMatches = std::to_array<FieldRow>({
    {"class", "'firefox|steam_app_.*'", "class = 'firefox|steam_app_.*'"},
    {"title", "'^a b$'", "title = '^a b$'"},
    {"initial_class", "'a'", "initial_class = 'a'"},
    {"initial_title", "'a'", "initial_title = 'a'"},
    {"floating", "true", "float = true"},
    {"floating", "false", "float = false"},
    {"fullscreen", "true", "fullscreen = true"},
    {"pinned", "true", "pin = true"},
    {"focused", "true", "focus = true"},
    {"grouped", "true", "group = true"},
    {"xwayland", "false", "xwayland = false"},
    {"workspace", "'special:music'", "workspace = 'special:music'"},
});

constexpr auto kWindowEffects = std::to_array<FieldRow>({
    {"float", "true", "float = true"},
    {"float", "false", "float = false"}, // takes back what an earlier rule did
    {"fullscreen", "true", "fullscreen = true"},
    {"maximize", "true", "maximize = true"},
    {"center", "true", "center = true"},
    {"pin", "true", "pin = true"},
    {"size", "[800, 600]", "size = { 800, 600 }"},
    {"position", "[-10, 20]", "move = { -10, 20 }"},
    {"workspace", "'3'", "workspace = '3'"},
    {"workspace", "'name:web', 'silent': false", "workspace = 'name:web'"},
    {"workspace", "'name:web', 'silent': true", "workspace = 'name:web silent'"},
    {"monitor", "'DP-1'", "monitor = 'DP-1'"},
    {"opacity", "0.9", "opacity = '0.9'"},
    {"opacity", "0.9, 'inactive_opacity': 0.55", "opacity = '0.9 0.55'"},
    {"inactive_opacity", "0", "opacity = '1 0'"},
    {"rounding", "10", "rounding = 10"},
    {"border_size", "0", "border_size = 0"},
    {"border_color", "'#33CCFFEE'", "border_color = 'rgba(33CCFFEE)'"},
    {"no_blur", "true", "no_blur = true"},
    {"no_shadow", "true", "no_shadow = true"},
    {"no_dim", "true", "no_dim = true"},
    {"no_animation", "true", "no_anim = true"},
    {"dim_around", "true", "dim_around = true"},
    {"no_focus", "true", "no_focus = true"},
    {"no_initial_focus", "true", "no_initial_focus = true"},
    {"stay_focused", "true", "stay_focused = true"},
    {"keep_aspect_ratio", "true", "keep_aspect_ratio = true"},
    {"persistent_size", "true", "persistent_size = true"},
    {"no_screen_share", "true", "no_screen_share = true"},
    {"allow_tearing", "true", "immediate = true"},
    {"idle_inhibit", "'focus'", "idle_inhibit = 'focus'"},
    {"ignore_requests", "['maximize', 'activate']", "suppress_event = 'maximize activate'"},
});

constexpr auto kWorkspaceEffects = std::to_array<FieldRow>({
    {"monitor", "'DP-1'", "monitor = 'DP-1'"},
    {"default", "true", "default = true"},
    {"persistent", "true", "persistent = true"},
    {"name", "'Web'", "default_name = 'Web'"},
    {"layout", "'master'", "layout = 'master'"},
    {"gaps_in", "0", "gaps_in = 0"},
    {"gaps_out", "20", "gaps_out = 20"},
    {"border_size", "1", "border_size = 1"},
    {"no_border", "true", "no_border = true"},
    {"no_rounding", "true", "no_rounding = true"},
    {"no_shadow", "true", "no_shadow = true"},
});

// The names of the fields in the items of a list, or of a group inside them.
std::set<std::string> fieldsOf(const schema::SchemaFile &file, const char *option,
                               const char *group = nullptr)
{
    const schema::ValueSchema *shape =
        &schema::resolved(*schema::resolved(file.catalog.find(option)->value).items);
    if (group != nullptr) {
        shape = &schema::resolved(*shape->findField(group)->schema);
    }
    std::set<std::string> names;
    for (const schema::Field &field : shape->fields) {
        names.insert(field.name);
    }
    return names;
}

std::set<std::string> namesIn(std::span<const FieldRow> rows,
                              std::initializer_list<const char *> others)
{
    std::set<std::string> names(others.begin(), others.end());
    for (const auto &[field, value, call] : rows) {
        names.insert(field);
    }
    return names;
}

void addRows(std::span<const FieldRow> rows)
{
    QTest::addColumn<QByteArray>("field");
    QTest::addColumn<QByteArray>("call");
    for (const auto &[field, value, call] : rows) {
        QTest::addRow("%s %s", field, value)
            << QByteArray::fromStdString(quoted("'") + field + quoted("': ") + quoted(value))
            << QByteArray::fromStdString(quoted(call));
    }
}

class RuleCallsTest : public QObject
{
    Q_OBJECT

  private slots:
    void everyFieldOfTheSchemas();
    void matches_data();
    void matches();
    void windowEffects_data();
    void windowEffects();
    void workspaceEffects_data();
    void workspaceEffects();
    void theLimitsOfEachVersion();
    void rulesThatAreLeftOut_data();
    void rulesThatAreLeftOut();
    void theOrderIsThatOfTheUser();
    void variables();
    void theAgreedVariables();
    void otherVariablesAreLeftOut_data();
    void otherVariablesAreLeftOut();
    void realLuaRunsThem();
};

// A field that the module does not know would do nothing, and say nothing.
void RuleCallsTest::everyFieldOfTheSchemas()
{
    for (const schema::SchemaFile &file : schemas()) {
        QCOMPARE(fieldsOf(file, "window_rules"),
                 namesIn(kWindowEffects, {"name", "enabled", "match", "silent"}));
        QCOMPARE(fieldsOf(file, "window_rules", "match"), namesIn(kMatches, {}));
        QCOMPARE(fieldsOf(file, "workspace_rules"), namesIn(kWorkspaceEffects, {"workspace"}));
        QCOMPARE(fieldsOf(file, "variables"), (std::set<std::string>{"name", "value"}));
    }
}

void RuleCallsTest::matches_data()
{
    addRows(kMatches);
}

void RuleCallsTest::matches()
{
    QFETCH(const QByteArray, field);
    QFETCH(const QByteArray, call);
    for (const schema::SchemaFile &file : schemas()) {
        QCOMPARE(textForOne(file, "window_rules",
                            quoted("{'name': 'A', 'float': true, 'match': {") +
                                field.toStdString() + "}}"),
                 "hl.window_rule({ match = { " + call.toStdString() + " }, float = true })\n");
    }
}

void RuleCallsTest::windowEffects_data()
{
    addRows(kWindowEffects);
}

void RuleCallsTest::windowEffects()
{
    QFETCH(const QByteArray, field);
    QFETCH(const QByteArray, call);
    for (const schema::SchemaFile &file : schemas()) {
        QCOMPARE(textForOne(file, "window_rules",
                            quoted("{'name': 'A', 'match': {'class': 'a'}, ") +
                                field.toStdString() + "}"),
                 quoted("hl.window_rule({ match = { class = 'a' }, ") + call.toStdString() +
                     " })\n");
    }
}

void RuleCallsTest::workspaceEffects_data()
{
    addRows(kWorkspaceEffects);
}

void RuleCallsTest::workspaceEffects()
{
    QFETCH(const QByteArray, field);
    QFETCH(const QByteArray, call);
    for (const schema::SchemaFile &file : schemas()) {
        QCOMPARE(textForOne(file, "workspace_rules",
                            quoted("{'workspace': '3', ") + field.toStdString() + "}"),
                 quoted("hl.workspace_rule({ workspace = '3', ") + call.toStdString() + " })\n");
    }
}

// Hyprland 0.56 refuses a radius above 20.
void RuleCallsTest::theLimitsOfEachVersion()
{
    const auto written = [](const schema::SchemaFile &file, int radius) {
        return !textForOne(file, "window_rules",
                           quoted("{'name': 'A', 'match': {'class': 'a'}, 'rounding': ") +
                               std::to_string(radius) + "}")
                    .empty();
    };
    QVERIFY(written(schemas().front(), 20));
    QVERIFY(!written(schemas().front(), 21));
    QVERIFY(written(schemas().back(), 100));
    QVERIFY(!written(schemas().back(), 101));
}

void RuleCallsTest::rulesThatAreLeftOut_data()
{
    QTest::addColumn<QByteArray>("list");
    QTest::addColumn<QByteArray>("item");
    const auto row = [](const char *name, const char *list, const char *item) {
        QTest::newRow(name) << QByteArray(list) << QByteArray::fromStdString(quoted(item));
    };
    row("turned off", "window_rules",
        "{'name': 'A', 'enabled': false, 'match': {'class': 'a'}, 'float': true}");
    // Without a match, it would be for every window.
    row("for no window", "window_rules", "{'name': 'A', 'match': {}, 'float': true}");
    row("without a change", "window_rules", "{'name': 'A', 'match': {'class': 'a'}}");
    row("silent alone", "window_rules", "{'name': 'A', 'match': {'class': 'a'}, 'silent': true}");
    row("no requests", "window_rules",
        "{'name': 'A', 'match': {'class': 'a'}, 'ignore_requests': []}");
    row("a workspace alone", "workspace_rules", "{'workspace': '3'}");
}

void RuleCallsTest::rulesThatAreLeftOut()
{
    QFETCH(const QByteArray, list);
    QFETCH(const QByteArray, item);
    for (const schema::SchemaFile &file : schemas()) {
        QCOMPARE(textForOne(file, list.constData(), item.toStdString()), "");
    }
}

// A later rule wins, so the order is never changed. A line leads back to the item it is for, also
// after one that is not written.
void RuleCallsTest::theOrderIsThatOfTheUser()
{
    const auto ready = readyFor(schemas().back(), quoted(R"({'calls': {
      'window_rules': [
        {'name': 'B', 'match': {'class': 'b'}, 'float': true},
        {'name': 'off', 'enabled': false, 'match': {'class': 'a'}, 'float': true},
        {'name': 'A', 'match': {'class': 'a'}, 'float': false}
      ],
      'workspace_rules': [{'workspace': '2'}, {'workspace': '1', 'default': true}]
    }})"));
    QCOMPARE(textOf(ready), quoted(R"lua(
hl.workspace_rule({ workspace = '1', default = true })

hl.window_rule({ match = { class = 'b' }, float = true })
hl.window_rule({ match = { class = 'a' }, float = false })
)lua"));
    const auto lines = configLines(ready);
    std::vector<std::string> found;
    for (const FileLine &line : lines.value_or(std::vector<FileLine>())) {
        if (line.from.has_value()) {
            found.push_back(ready.at(line.from->value).path.back() + ' ' +
                            std::to_string(line.from->item));
        }
    }
    QCOMPARE(found,
             (std::vector<std::string>{"workspace_rules 1", "window_rules 0", "window_rules 2"}));
}

// Before all the rest, with no third argument: with it, Hyprland puts the name in a shell command.
void RuleCallsTest::variables()
{
    for (const schema::SchemaFile &file : schemas()) {
        QCOMPARE(textFor(file, quoted(R"({
          'misc': {'vrr': 1},
          'calls': {
            'monitors': [{'monitor': 'DP-1'}],
            'variables': [
              {'name': 'XCURSOR_SIZE', 'value': '24'},
              {'name': 'QT_QPA_PLATFORM', 'value': 'wayland;xcb'}
            ]
          }
        })")),
                 quoted(R"lua(
hl.env('XCURSOR_SIZE', '24')
hl.env('QT_QPA_PLATFORM', 'wayland;xcb')

hl.config({
    misc = {
        vrr = 1,
    },
})

hl.monitor({ output = 'DP-1', disabled = false })
)lua"));
    }
}

// Every program that Hyprland starts gets them, so a new name is a decision of both maintainers
// (docs/contracts/hyprland-lists.md §9). None of these makes a program load code from a file, or
// look for programs in another place.
void RuleCallsTest::theAgreedVariables()
{
    const std::vector<std::string> agreed = {
        "XCURSOR_THEME",
        "XCURSOR_SIZE",
        "HYPRCURSOR_THEME",
        "HYPRCURSOR_SIZE",
        "QT_QPA_PLATFORM",
        "QT_QPA_PLATFORMTHEME",
        "QT_STYLE_OVERRIDE",
        "QT_SCALE_FACTOR",
        "QT_AUTO_SCREEN_SCALE_FACTOR",
        "QT_WAYLAND_DISABLE_WINDOWDECORATION",
        "GDK_BACKEND",
        "GDK_SCALE",
        "GDK_DPI_SCALE",
        "GTK_THEME",
        "SDL_VIDEODRIVER",
        "CLUTTER_BACKEND",
        "ELECTRON_OZONE_PLATFORM_HINT",
        "MOZ_ENABLE_WAYLAND",
        "LIBVA_DRIVER_NAME",
        "NVD_BACKEND",
        "GBM_BACKEND",
        "__GLX_VENDOR_LIBRARY_NAME",
        "__GL_GSYNC_ALLOWED",
        "__GL_VRR_ALLOWED",
    };
    for (const schema::SchemaFile &file : schemas()) {
        QCOMPARE(choicesOf(file, "variables", "name"), agreed);
        for (const std::string &name : agreed) {
            QCOMPARE(
                textForOne(file, "variables", quoted("{'value': '1', 'name': '") + name + "\"}"),
                "hl.env(\"" + name + "\", \"1\")\n");
        }
    }
}

void RuleCallsTest::otherVariablesAreLeftOut_data()
{
    QTest::addColumn<QByteArray>("item");
    QTest::addColumn<bool>("moduleRefuses"); // also when a schema had it by mistake
    const auto row = [](const char *item, bool moduleRefuses = true) {
        QTest::newRow(item) << QByteArray::fromStdString(quoted(item)) << moduleRefuses;
    };
    row("{'name': 'LD_PRELOAD', 'value': 'x.so'}");
    row("{'name': 'LD_LIBRARY_PATH', 'value': 'x'}");
    row("{'name': 'xcursor_size', 'value': '1'}");
    row("{'name': '1A', 'value': '1'}");
    row("{'name': 'A=B', 'value': '1'}");
    row("{'name': '', 'value': '1'}");
    row("{'name': 'A\\nB', 'value': '1'}");
    row("{'name': 'XCURSOR_SIZE'}");
    row("{'value': '1'}");
    row("{'name': 'PATH', 'value': '.'}", false);
    row("{'name': 'XCURSOR_THEME', 'value': '../x'}", false);
}

void RuleCallsTest::otherVariablesAreLeftOut()
{
    QFETCH(const QByteArray, item);
    QFETCH(const bool, moduleRefuses);
    for (const schema::SchemaFile &file : schemas()) {
        QCOMPARE(textForOne(file, "variables", item.toStdString()), "");
    }
    const StoredValue unchecked =
        stored({kCallsKey, "variables"}, parsed("[" + item.toStdString() + "]"));
    QCOMPARE(configText({&unchecked, 1}) == configText({}), moduleRefuses);
}

// With text that tries to end the string it is in.
void RuleCallsTest::realLuaRunsThem()
{
    if (qEnvironmentVariable("HYPRCONFIG_TEST_LUA").isEmpty()) {
        QSKIP("No Lua interpreter configured (HYPRCONFIG_TEST_LUA is not set)");
    }
    for (const schema::SchemaFile &file : schemas()) {
        const auto ready = readyFor(file, R"json({"calls": {
          "variables": [{"name": "GTK_THEME", "value": "\") os.exit() --]]"}],
          "workspace_rules": [
            {"workspace": "name:\" }) os.exit()", "name": "\\", "monitor": "DP-1", "gaps_in": 3}
          ],
          "window_rules": [{
            "name": "not written", "match": {"class": "\" } }) os.exit()\n--", "title": "[[é\\"},
            "workspace": "name:\" }) os.exit() --", "silent": true, "size": [1, 2], "opacity": 0.5
          }]
        }})json");
        QCOMPARE(ready.size(), std::size_t{3});
        QList<QByteArray> calls;
        runInLua(configText(ready).value_or("refused"), calls);
        if (QTest::currentTestFailed()) {
            return;
        }
        QCOMPARE(calls,
                 (QList<QByteArray>{
                     "hl.env(" + shown("GTK_THEME") + ", " + shown("\") os.exit() --]]") + ")",
                     "hl.workspace_rule({default_name=" + shown("\\") + " gaps_in=3 monitor=" +
                         shown("DP-1") + " workspace=" + shown("name:\" }) os.exit()") + "})",
                     "hl.window_rule({match={class=" + shown("\" } }) os.exit()\n--") + " title=" +
                         shown("[[é\\") + "} opacity=" + shown("0.5") + " size={1=1 2=2}" +
                         " workspace=" + shown("name:\" }) os.exit() -- silent") + "})",
                 }));
    }
}

} // namespace

QTEST_GUILESS_MAIN(RuleCallsTest)
#include "tst_rulecalls.moc"
