// Tests for the calls that HyprConfig writes for the lists of Hyprland: the pieces they are made of
// (core/luacall.h), the calls themselves (modules/hyprland/listcalls.h, shortcutcalls.h and
// gesturecalls.h), their place in hyprconfig.lua (configtext.h), and the text that tries them
// (trialrequest.h). No file is written and no program of Hyprland runs.
//
// The values go the way of a save: the shipped schemas check them first. When a Lua interpreter is
// available (HYPRCONFIG_TEST_LUA), real Lua also runs the text, with an `hl` that prints its calls.

#include "core/json.h"
#include "core/luacall.h"
#include "core/luawriter.h"
#include "core/schemaloader.h"
#include "listcallstext.h"
#include "modules/hyprland/configtext.h"
#include "modules/hyprland/hyprland.h"
#include "modules/hyprland/hyprlandmodule.h"
#include "modules/hyprland/listcalls.h"
#include "modules/hyprland/trialrequest.h"

#include <algorithm>
#include <cstddef>
#include <map>
#include <optional>
#include <QByteArray>
#include <QList>
#include <QTest>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

using namespace hyprconfig;
using namespace hyprconfig::modules::hyprland;
using namespace hyprconfig::tests;
using core::LuaFields;
using core::LuaText;

namespace {

StoredValue monitors(std::string_view items)
{
    return stored({kCallsKey, "monitors"}, parsed(items));
}

std::string trialOf(const StoredValue &value)
{
    return trialRequest({&value, 1}).value_or("refused");
}

class ListCallsTest : public QObject
{
    Q_OBJECT

  private slots:
    void piecesOfACall();
    void fieldsTogether();
    void aValueThatLuaCannotHold();
    void everyListOfTheSchemas();
    void otherListsAreRefused();
    void twoMonitors();
    void aMonitorIsOnUnlessItSaysOtherwise();
    void wrongMonitorsAreNotWritten_data();
    void wrongMonitorsAreNotWritten();
    void afterTheOptions();
    void aTrialMakesTheSameCalls();
    void aTrialNeverHasASlash();
    void aTrialIsNeverAFullPiece();
    void textNeverBecomesCode();
    void realLuaRunsTheMonitors();
    void actions_data();
    void actions();
    void everyChoiceOfAShortcut();
    void theOptionsOfAShortcut_data();
    void theOptionsOfAShortcut();
    void shortcutsThatReplaceOthers();
    void shortcutsThatCannotBeWritten();
    void gestures_data();
    void gestures();
    void everyChoiceOfAGesture();
    void gesturesThatCoverOthersComeLast();
    void linesLeadBackToTheirItems();
    void whatHyprlandLists();
    void realLuaRunsEveryAction();
};

void ListCallsTest::piecesOfACall()
{
    QCOMPARE(LuaText().text(), std::optional<std::string>(""));
    QCOMPARE(LuaFields().table().text(), std::optional<std::string>("{}"));
    QVERIFY(LuaFields().isEmpty());

    LuaFields inside;
    inside.add("ok", json::Value::fromBoolean(true)).add("size", parsed("[1, 2.5]"));
    LuaFields fields;
    fields.add("text", json::Value::fromString("a\"}\n--"))
        .add("inside", inside.table())
        .add("call", LuaText().add("f(").add(json::Value::fromInteger(3)).add(")"));
    QVERIFY(!fields.isEmpty());
    QCOMPARE(
        LuaText().add("g(").add(fields.table()).add(")").text().value_or("refused"),
        R"lua(g({ text = "a\"}\n--", inside = { ok = true, size = { 1, 2.5 } }, call = f(3) }))lua");
}

void ListCallsTest::fieldsTogether()
{
    LuaFields some;
    some.add("a", json::Value::fromInteger(1)).add("b", json::Value::fromInteger(2));
    LuaFields fields;
    fields.add(LuaFields());
    QVERIFY(fields.isEmpty());
    fields.add(some);
    QVERIFY(!fields.isEmpty());
    fields.add(LuaFields()).add(some).add("c", json::Value::fromInteger(3));
    QCOMPARE(fields.table().text().value_or("refused"), "{ a = 1, b = 2, a = 1, b = 2, c = 3 }");
}

void ListCallsTest::aValueThatLuaCannotHold()
{
    LuaText text;
    text.add("f(").add(json::Value()).add(")");
    QVERIFY(!text.text().has_value());
    // And nothing that it is part of.
    QVERIFY(!LuaText().add(text).text().has_value());
    QVERIFY(!text.add(LuaText()).text().has_value());
    LuaFields fields;
    fields.add("a", text).add("b", json::Value::fromInteger(1));
    QVERIFY(!fields.table().text().has_value());
}

// A list that the schemas have and the module does not know could never be saved.
void ListCallsTest::everyListOfTheSchemas()
{
    for (const schema::SchemaFile &file : schemas()) {
        std::size_t lists = 0;
        for (std::size_t i = 0; i < file.bindings.size(); ++i) {
            const std::optional<schema::Place> &place = file.bindings[i].global;
            if (!place.has_value()) {
                QFAIL("Hyprland's options are for all monitors");
            }
            QCOMPARE(place->joins, place->location == kCallsLocation);
            if (place->location != kCallsLocation) {
                QVERIFY(place->path.front() != kCallsKey);
                continue;
            }
            ++lists;
            const json::Value *value =
                schema::annotations(file.catalog.options[i].value).defaultValue;
            QVERIFY2(value != nullptr, file.catalog.options[i].id.c_str());
            const StoredValue one = stored(place->path, value->clone());
            QVERIFY2(listCalls({&one, 1}).has_value(), file.catalog.options[i].id.c_str());
        }
        QVERIFY(lists > 0);
    }
}

void ListCallsTest::otherListsAreRefused()
{
    for (const std::vector<std::string> &path : {
             std::vector<std::string>{kCallsKey, "monitor"},
             std::vector<std::string>{kCallsKey, "monitors", "one"},
             std::vector<std::string>{kCallsKey, "one", "monitors"},
             std::vector<std::string>{kCallsKey},
             std::vector<std::string>{"monitors"},
             std::vector<std::string>{"other", "monitors"},
             std::vector<std::string>{},
         }) {
        const StoredValue value = stored(path, parsed("[]"));
        QVERIFY(!listCalls({&value, 1}).has_value());
        QVERIFY(!configText({&value, 1}).has_value());
        QVERIFY(!trialRequest({&value, 1}).has_value());
    }
}

void ListCallsTest::twoMonitors()
{
    for (const schema::SchemaFile &file : schemas()) {
        QCOMPARE(textFor(file, R"({"calls": {"monitors": [
                     {
                       "bit_depth": 10, "monitor": "DP-1", "mode": "2560x1440@143.97",
                       "position": "-1920x0", "scale": 1.25, "rotation": 1, "vrr": 2
                     },
                     {"monitor": "HDMI-A-1", "enabled": false, "mirror": "DP-1"}
                   ]}})"),
                 R"lua(
hl.monitor({ output = "DP-1", disabled = false, mode = "2560x1440@143.97", position = "-1920x0", scale = 1.25, transform = 1, vrr = 2, bitdepth = 10 })
hl.monitor({ output = "HDMI-A-1", disabled = true, mirror = "DP-1" })
)lua");
        QCOMPARE(textFor(file, R"({"calls": {"monitors": []}})"), "");
    }
}

// Also when the core left the default out, by mistake: a monitor is never turned off by accident.
void ListCallsTest::aMonitorIsOnUnlessItSaysOtherwise()
{
    const StoredValue one = monitors(R"([{"monitor": "DP-1"}])");
    QCOMPARE(textOf([&one] {
                 std::vector<StoredValue> values;
                 values.push_back(stored(one.path, one.value.clone()));
                 return values;
             }()),
             "\nhl.monitor({ output = \"DP-1\", disabled = false })\n");
}

void ListCallsTest::wrongMonitorsAreNotWritten_data()
{
    QTest::addColumn<QByteArray>("items");
    QTest::newRow("no name") << QByteArray(R"([{"mode": "preferred"}])");
    QTest::newRow("a wrong mode") << QByteArray(R"([{"monitor": "DP-1", "mode": "best"}])");
    QTest::newRow("a wrong place") << QByteArray(R"([{"monitor": "DP-1", "position": "left"}])");
    QTest::newRow("too small") << QByteArray(R"([{"monitor": "DP-1", "scale": 0.4}])");
    QTest::newRow("no such rotation") << QByteArray(R"([{"monitor": "DP-1", "rotation": 8}])");
    QTest::newRow("a name with more in it")
        << QByteArray(R"([{"monitor": "DP-1\" }) os.exit() --"}])");
    QTest::newRow("a field of Hyprland") << QByteArray(R"([{"monitor": "DP-1", "icc": "x"}])");
    QTest::newRow("twice the same")
        << QByteArray(R"([{"monitor": "DP-1"}, {"monitor": "DP-1", "scale": 2}])");
    QTest::newRow("no list") << QByteArray(R"({"monitor": "DP-1"})");
}

// None of the list then, and the state keeps it: the core never writes a part of a wrong value.
void ListCallsTest::wrongMonitorsAreNotWritten()
{
    QFETCH(const QByteArray, items);
    for (const schema::SchemaFile &file : schemas()) {
        QCOMPARE(textFor(file, R"({"calls": {"monitors": )" + items.toStdString() + "}}"), "");
    }
}

void ListCallsTest::afterTheOptions()
{
    QCOMPARE(textFor(schemas().back(), R"({
                 "calls": {"monitors": [{"monitor": "DP-1", "scale": 2}]},
                 "misc": {"vrr": 1}
               })"),
             R"lua(
hl.config({
    misc = {
        vrr = 1,
    },
})

hl.monitor({ output = "DP-1", disabled = false, scale = 2 })
)lua");
}

void ListCallsTest::aTrialMakesTheSameCalls()
{
    QCOMPARE(trialRequest({}), std::optional<std::string>(""));
    QCOMPARE(trialOf(monitors("[]")), "");
    QCOMPARE(trialOf(monitors(R"([{"monitor": "DP-1", "scale": 2}])")),
             R"(hl.monitor({ output = "DP-1", disabled = false, scale = 2 }))");
    QCOMPARE(trialOf(monitors(R"([{"monitor": "DP-1"}, {"monitor": "DP-2", "enabled": false}])")),
             R"(hl.monitor({ output = "DP-1", disabled = false }); )"
             R"(hl.monitor({ output = "DP-2", disabled = true }))");
}

// Hyprland and hyprctl look for one in the whole request, so it could start another one. No valid
// value of these lists has any.
void ListCallsTest::aTrialNeverHasASlash()
{
    QCOMPARE(trialOf(monitors(R"([{"monitor": "x/dispatch"}])")), "refused");
    QCOMPARE(trialOf(monitors(R"([{"monitor": "DP-1", "mode": "/--batch"}])")), "refused");
    QCOMPARE(trialOf(monitors(R"([{"monitor": "a\\b;c"}])")),
             R"(hl.monitor({ output = "a\\b;c", disabled = false }))");
}

// Hyprland 0.56 reads 1023 bytes at a time and waits for more after a full piece.
void ListCallsTest::aTrialIsNeverAFullPiece()
{
    constexpr std::size_t kPiece = 1023;
    const std::size_t before = std::string_view("/eval ").size();
    std::size_t longer = 0;
    for (std::size_t length = 1; length <= (2 * kPiece) + 5; ++length) {
        std::vector<json::Member> monitor;
        monitor.push_back(
            {.key = "monitor", .value = json::Value::fromString(std::string(length, 'x'))});
        std::vector<json::Value> items;
        items.push_back(json::Value::fromMembers(std::move(monitor)).value_or(json::Value()));
        const std::string request =
            trialOf(stored({kCallsKey, "monitors"}, json::Value::fromItems(std::move(items))));
        QVERIFY((before + request.size()) % kPiece != 0);
        longer += request.ends_with(' ') ? 1 : 0;
    }
    QCOMPARE(longer, std::size_t{2});
}

void ListCallsTest::textNeverBecomesCode()
{
    const StoredValue one = monitors(R"([{"monitor": "\" }) os.exit() --\n]]", "mode": "\\"}])");
    const auto lists = listCalls({&one, 1});
    if (!lists.has_value()) {
        QFAIL("no calls");
    }
    QCOMPARE(lists->size(), std::size_t{1});
    QCOMPARE(lists->front().calls.size(), std::size_t{1});
    QCOMPARE(lists->front().calls.front().text,
             R"(hl.monitor({ output = "\" }) os.exit() --\n]]", disabled = false, mode = "\\" }))");
}

void ListCallsTest::realLuaRunsTheMonitors()
{
    if (qEnvironmentVariable("HYPRCONFIG_TEST_LUA").isEmpty()) {
        QSKIP("No Lua interpreter configured (HYPRCONFIG_TEST_LUA is not set)");
    }
    const StoredValue odd = monitors(
        R"([{"monitor": "é\" }) os.exit() --\n]]", "mode": "\\", "scale": 1.5}, {"monitor": ""}])");
    QList<QByteArray> calls;
    // The text of the file, and the one that is tried.
    runInLua(configText({&odd, 1}).value_or("refused") + trialOf(odd), calls);
    if (QTest::currentTestFailed()) {
        return;
    }
    const QList<QByteArray> once = {
        "hl.monitor({disabled=false mode=" + shown("\\") +
            " output=" + shown("é\" }) os.exit() --\n]]") + " scale=1.5})",
        "hl.monitor({disabled=false output=''})",
    };
    QCOMPARE(calls, once + once);
}

// ---- shortcuts ---------------------------------------------------------------------------------

void ListCallsTest::actions_data()
{
    QTest::addColumn<QByteArray>("values"); // of the action, after `keys` and `action`
    QTest::addColumn<QByteArray>("call");
    const auto row = [](const char *action, const char *values, const char *call) {
        QTest::addRow("%s %s", action, values)
            << QByteArray::fromStdString(quoted("'action': '") + action + '"' + quoted(values))
            << QByteArray::fromStdString(quoted(call));
    };
    row("close_window", "", "hl.dsp.window.close()");
    row("kill_window", "", "hl.dsp.window.kill()");
    row("float_window", "", "hl.dsp.window.float({ action = 'toggle' })");
    row("float_window", ", 'state': 'off'", "hl.dsp.window.float({ action = 'off' })");
    row("fullscreen", "", "hl.dsp.window.fullscreen({ mode = 'fullscreen' })");
    row("fullscreen", ", 'size': 'maximized'", "hl.dsp.window.fullscreen({ mode = 'maximized' })");
    row("pin_window", ", 'state': 'on'", "hl.dsp.window.pin({ action = 'on' })");
    row("center_window", "", "hl.dsp.window.center()");
    row("raise_window", "", "hl.dsp.window.bring_to_top()");
    row("resize_window", ", 'x': -30", "hl.dsp.window.resize({ x = -30, y = 0, relative = true })");
    row("move_window_by", ", 'x': 10, 'y': 20",
        "hl.dsp.window.move({ x = 10, y = 20, relative = true })");
    row("focus_direction", ", 'direction': 'right'", "hl.dsp.focus({ direction = 'right' })");
    row("move_window", ", 'direction': 'up'", "hl.dsp.window.move({ direction = 'up' })");
    row("swap_window", ", 'direction': 'down'", "hl.dsp.window.swap({ direction = 'down' })");
    row("focus_next_window", "", "hl.dsp.window.cycle_next({ next = true })");
    row("focus_previous_window", "", "hl.dsp.window.cycle_next({ next = false })");
    row("focus_last_window", "", "hl.dsp.focus({ last = true })");
    row("focus_urgent_window", "", "hl.dsp.focus({ urgent_or_last = true })");
    row("go_to_workspace", ", 'workspace': 'e+1'", "hl.dsp.focus({ workspace = 'e+1' })");
    row("move_to_workspace", ", 'workspace': 'name:web', 'follow': false",
        "hl.dsp.window.move({ workspace = 'name:web', follow = false })");
    row("toggle_special_workspace", "", "hl.dsp.workspace.toggle_special()");
    row("toggle_special_workspace", ", 'special': 'music'",
        "hl.dsp.workspace.toggle_special('music')");
    row("move_to_special_workspace", "",
        "hl.dsp.window.move({ workspace = 'special', follow = true })");
    row("move_to_special_workspace", ", 'special': 'music'",
        "hl.dsp.window.move({ workspace = 'special:music', follow = true })");
    row("focus_monitor", "", "hl.dsp.focus({ monitor = '+1' })");
    row("focus_monitor", ", 'to': 'previous'", "hl.dsp.focus({ monitor = '-1' })");
    row("focus_monitor", ", 'to': 'left', 'monitor': 'DP-1'",
        "hl.dsp.focus({ monitor = 'l' })"); // the name only counts with `named`
    row("move_to_monitor", ", 'to': 'named', 'monitor': 'DP-1'",
        "hl.dsp.window.move({ monitor = 'DP-1', follow = true })");
    row("move_workspace_to_monitor", ", 'to': 'down'", "hl.dsp.workspace.move({ monitor = 'd' })");
    row("toggle_group", "", "hl.dsp.group.toggle()");
    row("focus_next_in_group", "", "hl.dsp.group.next()");
    row("focus_previous_in_group", "", "hl.dsp.group.prev()");
    row("move_into_group", "", "hl.dsp.window.move({ into_group = 'left' })");
    row("move_out_of_group", "", "hl.dsp.window.move({ out_of_group = true })");
    row("layout_command", ", 'layout_command': 'splitratio +0.1'",
        "hl.dsp.layout('splitratio +0.1')");
    row("global_shortcut", ", 'app_shortcut': 'caelestia:launcher'",
        "hl.dsp.global('caelestia:launcher')");
    row("screens", ", 'state': 'off'", "hl.dsp.dpms({ action = 'off' })");
    row("log_out", "", "hl.dsp.exit()");
}

void ListCallsTest::actions()
{
    QFETCH(const QByteArray, values);
    QFETCH(const QByteArray, call);
    const std::string item = quoted("{'keys': 'SUPER + Q', ") + values.toStdString() + "}";
    const std::string expected = quoted("hl.bind('SUPER + Q', ") + call.toStdString() + ")\n";
    for (const schema::SchemaFile &file : schemas()) {
        QCOMPARE(textForOne(file, "shortcuts", item), expected);
    }
}

// What the schema offers and the module does not know would be left out without a word.
void ListCallsTest::everyChoiceOfAShortcut()
{
    for (const schema::SchemaFile &file : schemas()) {
        const std::vector<std::string> actions = choicesOf(file, "shortcuts", "action");
        QCOMPARE(actions.size(), std::size_t{35});
        for (const std::string &action : actions) {
            const std::string text = textForOne(
                file, "shortcuts",
                quoted("{'keys': 'Q', 'app_shortcut': 'a:b', 'action': '") + action + "\"}");
            QVERIFY2(text.starts_with(action == "nothing" ? "hl.unbind(" : "hl.bind("),
                     action.c_str());
        }
        for (const char *field : {"to", "direction", "state", "size", "trigger"}) {
            for (const std::string &choice : choicesOf(file, "shortcuts", field)) {
                for (const char *action :
                     {"focus_monitor", "move_window", "float_window", "fullscreen"}) {
                    const std::string text =
                        textForOne(file, "shortcuts",
                                   quoted("{'keys': 'Q', 'monitor': 'DP-1', 'action': '") + action +
                                       quoted("', '") + field + quoted("': '") + choice + "\"}");
                    QVERIFY2(text.starts_with("hl.bind("), choice.c_str());
                }
            }
        }
    }
}

void ListCallsTest::theOptionsOfAShortcut_data()
{
    QTest::addColumn<QByteArray>("values");
    QTest::addColumn<QByteArray>("options"); // empty without any
    const auto row = [](const char *values, const char *options) {
        QTest::newRow(values) << QByteArray::fromStdString(quoted(values))
                              << QByteArray::fromStdString(quoted(options));
    };
    row("'action': 'log_out'", "");
    row("'action': 'log_out', 'trigger': 'press', 'locked': false", "");
    row("'action': 'log_out', 'trigger': 'repeat', 'locked': true",
        "{ repeating = true, locked = true }");
    row("'action': 'log_out', 'trigger': 'release'", "{ release = true }");
    row("'action': 'log_out', 'trigger': 'hold', 'description': 'Bye'",
        "{ long_press = true, description = 'Bye' }");
    // Hyprland takes neither of the two next to `mouse`.
    row("'action': 'drag_window', 'trigger': 'release', 'locked': true", "{ mouse = true }");
    row("'action': 'drag_window_edge', 'description': 'Edge'",
        "{ mouse = true, description = 'Edge' }");
}

void ListCallsTest::theOptionsOfAShortcut()
{
    QFETCH(const QByteArray, values);
    QFETCH(const QByteArray, options);
    const std::string text =
        textForOne(schemas().back(), "shortcuts",
                   quoted("{'keys': 'SUPER + mouse:272', ") + values.toStdString() + "}");
    const std::string end = options.isEmpty() ? "())\n" : "(), " + options.toStdString() + ")\n";
    QVERIFY2(text.ends_with(end), text.c_str());
}

void ListCallsTest::shortcutsThatReplaceOthers()
{
    const schema::SchemaFile &file = schemas().back();
    QCOMPARE(textForOne(file, "shortcuts",
                        quoted("{'keys': 'XF86AudioMute', 'action': 'log_out', 'replaces': true}")),
             quoted("hl.unbind('XF86AudioMute')\nhl.bind('XF86AudioMute', hl.dsp.exit())\n"));
    // Hyprland compares the text, and the user may have written the modifiers in any order.
    QCOMPARE(
        textForOne(file, "shortcuts", quoted("{'keys': 'SUPER + SHIFT + Q', 'action': 'nothing'}")),
        quoted("hl.unbind('SHIFT + SUPER + Q')\nhl.unbind('SUPER + SHIFT + Q')\n"));
    const std::string all = textForOne(
        file, "shortcuts",
        quoted(
            "{'keys': 'SUPER + CTRL + ALT + SHIFT + Q', 'action': 'log_out', 'replaces': true}"));
    std::set<std::string> lines;
    std::istringstream text(all);
    for (std::string line; std::getline(text, line);) {
        QVERIFY(line.ends_with(quoted(" + Q')")) || line.starts_with("hl.bind("));
        lines.insert(line);
    }
    QCOMPARE(lines.size(), std::size_t{24 + 1});
}

// None of it then: only the `hl.unbind` would take a shortcut of the user away for nothing.
void ListCallsTest::shortcutsThatCannotBeWritten()
{
    for (const schema::SchemaFile &file : schemas()) {
        QCOMPARE(textForOne(file, "shortcuts",
                            quoted("{'keys': 'Q', 'action': 'global_shortcut', 'replaces': true}")),
                 "");
        QCOMPARE(textForOne(file, "shortcuts",
                            quoted("{'keys': 'Q', 'action': 'focus_monitor', 'to': 'named'}")),
                 "");
    }
    // Neither is an action that the schema does not have, whatever it is called.
    const StoredValue odd =
        stored({kCallsKey, "shortcuts"},
               parsed(quoted("[{'keys': 'Q', 'action': 'exec_cmd', 'command': 'x'}]")));
    QCOMPARE(configText({&odd, 1}), configText({}));
}

// ---- gestures ----------------------------------------------------------------------------------

void ListCallsTest::gestures_data()
{
    QTest::addColumn<QByteArray>("item");
    QTest::addColumn<QByteArray>("fields");
    const auto row = [](const char *item, const char *fields) {
        QTest::newRow(item) << QByteArray::fromStdString(quoted(item))
                            << QByteArray::fromStdString(quoted(fields));
    };
    row("'fingers': 3, 'direction': 'horizontal', 'action': 'workspace'",
        "fingers = 3, direction = 'horizontal', action = 'workspace', scale = 1");
    row("'fingers': 4, 'direction': 'pinch_in', 'modifier': 'super', 'action': 'fullscreen'",
        "fingers = 4, direction = 'pinchin', mods = 'SUPER', action = 'fullscreen', "
        "mode = 'fullscreen', scale = 1");
    row("'fingers': 4, 'direction': 'up', 'modifier': 'ctrl', 'action': 'fullscreen', "
        "'size': 'maximized', 'speed': 2.5",
        "fingers = 4, direction = 'up', mods = 'CTRL', action = 'fullscreen', mode = 'maximize', "
        "scale = 2.5");
    row("'fingers': 3, 'direction': 'up', 'action': 'special_workspace'",
        "fingers = 3, direction = 'up', action = 'special', scale = 1");
    row("'fingers': 3, 'direction': 'up', 'action': 'special_workspace', 'special': 'music'",
        "fingers = 3, direction = 'up', action = 'special', workspace_name = 'music', scale = 1");
    row("'fingers': 3, 'direction': 'swipe', 'action': 'float_window'",
        "fingers = 3, direction = 'swipe', action = 'float', scale = 1");
    row("'fingers': 3, 'direction': 'swipe', 'action': 'float_window', 'state': 'off'",
        "fingers = 3, direction = 'swipe', action = 'float', mode = 'tile', scale = 1");
    row("'fingers': 2, 'direction': 'pinch', 'action': 'zoom', 'zoom': 3",
        "fingers = 2, direction = 'pinch', action = 'cursor_zoom', zoom_level = 3, scale = 1");
}

void ListCallsTest::gestures()
{
    QFETCH(const QByteArray, item);
    QFETCH(const QByteArray, fields);
    for (const schema::SchemaFile &file : schemas()) {
        QCOMPARE(textForOne(file, "gestures", "{" + item.toStdString() + "}"),
                 "hl.gesture({ " + fields.toStdString() + " })\n");
    }
}

void ListCallsTest::everyChoiceOfAGesture()
{
    for (const schema::SchemaFile &file : schemas()) {
        for (const char *field : {"action", "direction", "modifier"}) {
            for (const std::string &choice : choicesOf(file, "touchpad_gestures", field)) {
                std::map<std::string, std::string> item = {
                    {"direction", "up"},
                    {"action", "scroll"},
                    {"modifier", "none"},
                };
                item[field] = choice;
                std::string text = quoted("{'fingers': 3");
                for (const auto &[name, value] : item) {
                    text.append(quoted(", '")).append(name).append(quoted("': '"));
                    text.append(value).append("\"");
                }
                QVERIFY2(textForOne(file, "gestures", text + "}").starts_with("hl.gesture("),
                         choice.c_str());
            }
        }
    }
}

// Hyprland refuses a gesture that an earlier one covers.
void ListCallsTest::gesturesThatCoverOthersComeLast()
{
    std::string items;
    for (const char *direction :
         {"swipe", "horizontal", "pinch", "left", "vertical", "pinch_in", "down"}) {
        items += (items.empty() ? "" : ", ") +
                 quoted("{'fingers': 3, 'action': 'workspace', 'direction': '") + direction + "\"}";
    }
    const auto ready = readyFor(schemas().back(), R"({"calls": {"gestures": [)" + items + "]}}");
    const auto lines = configLines(ready);
    QVERIFY(lines.has_value());
    std::vector<std::size_t> order;
    for (const FileLine &line : lines.value_or(std::vector<FileLine>())) {
        if (line.from.has_value()) {
            order.push_back(line.from->item);
        }
    }
    QCOMPARE(order, (std::vector<std::size_t>{3, 5, 6, 1, 2, 4, 0}));
}

// ---- the lines of the file ---------------------------------------------------------------------

// Hyprland tells the line of a mistake, and the core has to find the item.
void ListCallsTest::linesLeadBackToTheirItems()
{
    const auto ready = readyFor(schemas().back(), R"({
      "misc": {"vrr": 1},
      "calls": {
        "shortcuts": [
          {"keys": "SUPER + SHIFT + Q", "action": "nothing"}, {"keys": "Q", "action": "log_out"}
        ],
        "monitors": [{"monitor": "DP-1"}]
      }
    })");
    const auto lines = configLines(ready);
    const std::optional<std::string> text = configText(ready);
    if (!lines.has_value() || !text.has_value()) {
        QFAIL("no text");
    }
    std::string joined;
    std::vector<std::string> found;
    for (const FileLine &line : *lines) {
        joined += line.text + '\n';
        if (line.from.has_value()) {
            found.push_back(ready.at(line.from->value).path.back() + ' ' +
                            std::to_string(line.from->item) + ' ' +
                            line.text.substr(0, line.text.find('(')));
        }
    }
    QCOMPARE(joined, *text);
    QCOMPARE(found, (std::vector<std::string>{
                        "monitors 0 hl.monitor",
                        "shortcuts 0 hl.unbind",
                        "shortcuts 0 hl.unbind",
                        "shortcuts 1 hl.bind",
                    }));

    const HyprlandModule module("/config", "/hyprctl");
    // Every line, from the last one to the first, and one that is not there on each side.
    std::vector<std::size_t> asked{lines->size() + 1};
    std::vector<std::optional<core::RenderedItem>> expected{std::nullopt};
    for (std::size_t i = lines->size(); i > 0; --i) {
        asked.push_back(i);
        expected.push_back((*lines)[i - 1].from);
    }
    asked.push_back(0);
    expected.emplace_back();
    QCOMPARE(module.itemsAt("/config/hypr/hyprconfig.lua", ready, asked), expected);
    QCOMPARE(module.itemsAt("/config/hypr/hyprland.lua", ready, asked),
             std::vector<std::optional<core::RenderedItem>>(asked.size()));
    QVERIFY(module.itemsAt("/config/hypr/hyprconfig.lua", ready, {}).empty());
}

void ListCallsTest::whatHyprlandLists()
{
    const HyprlandModule module("/config", "/hyprctl");
    const std::vector<std::string> shortcuts = {kCallsKey, "shortcuts"};
    const std::vector<std::string> monitors = {kCallsKey, "monitors"};
    QVERIFY(module.isListed(shortcuts, parsed(R"({"keys": "Q", "action": "log_out"})")));
    // It only turns off what the user's own files have.
    QVERIFY(!module.isListed(shortcuts, parsed(R"({"keys": "Q", "action": "nothing"})")));
    QVERIFY(module.isListed(monitors, parsed(R"({"monitor": "nothing"})")));
}

void ListCallsTest::realLuaRunsEveryAction()
{
    if (qEnvironmentVariable("HYPRCONFIG_TEST_LUA").isEmpty()) {
        QSKIP("No Lua interpreter configured (HYPRCONFIG_TEST_LUA is not set)");
    }
    for (const schema::SchemaFile &file : schemas()) {
        std::string items;
        int count = 0;
        for (const std::string &action : choicesOf(file, "shortcuts", "action")) {
            items += (items.empty() ? "" : ", ") + quoted("{'keys': 'F") + std::to_string(++count) +
                     quoted("', 'app_shortcut': 'a:b', 'description': '\\') os.exit() --', "
                            "'action': '") +
                     action + "\"}";
        }
        QList<QByteArray> calls;
        runInLua(configText(readyFor(file, R"({"calls": {"shortcuts": [)" + items + "]}}"))
                     .value_or("refused"),
                 calls);
        if (QTest::currentTestFailed()) {
            return;
        }
        QCOMPARE(calls.size(), count);
        const QByteArray note = "description=" + shown("\") os.exit() --");
        QCOMPARE(calls.count("hl.unbind(" + shown("F35") + ")"), 1);
        QCOMPARE(std::ranges::count_if(calls,
                                       [&note](const QByteArray &call) {
                                           return call.startsWith("hl.bind('") &&
                                                  call.contains("', hl.dsp.") &&
                                                  call.contains(note);
                                       }),
                 count - 1);
    }
}

} // namespace

QTEST_GUILESS_MAIN(ListCallsTest)
#include "tst_listcalls.moc"
