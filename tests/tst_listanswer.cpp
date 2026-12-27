// Tests for reading what `hyprctl` lists (modules/hyprland/listanswer.h). The answers are written
// as Hyprland 0.56.2 and 0.57.2 write them (docs/hyprland-module.md §5). No program runs.

#include "core/json.h"
#include "core/jsonwriter.h"
#include "core/module.h"
#include "modules/hyprland/listanswer.h"

#include <optional>
#include <QByteArray>
#include <QTest>
#include <string>
#include <vector>

using namespace hyprconfig;
using namespace hyprconfig::modules::hyprland;
using Refused = core::OutsideAnswer::Refused;
namespace json = core::json;

namespace {

// One of `binds`, as Hyprland writes it. `values` are the JSON of those that count here.
struct Bind
{
    QByteArray modmask = "64";
    QByteArray submap = "\"\"";
    QByteArray key = "\"Q\"";
    QByteArray keycode = "0";
    QByteArray catchAll = "false";
    QByteArray description = "\"\"";
    QByteArray dispatcher = "\"__lua\"";
};

QByteArray textOf(const Bind &bind)
{
    return R"({ "locked": false, "mouse": false, "release": false, "repeat": false,
    "longPress": false, "non_consuming": false, "auto_consuming": false, "has_description": true,
    "modmask": )" +
           bind.modmask + R"(, "submap": )" + bind.submap + R"(, "submap_universal": "false",
    "key": )" +
           bind.key + R"(, "keycode": )" + bind.keycode + R"(, "catch_all": )" + bind.catchAll +
           R"(, "description": )" + bind.description + R"(, "allow_input_capture": false,
    "dispatcher": )" +
           bind.dispatcher + R"(, "arg": "17" })";
}

// The shortcuts in the answer as JSON, or "nothing".
QByteArray shortcutsIn(const QByteArray &output)
{
    const std::optional<json::Value> found = readShortcuts(output.toStdString());
    return found.has_value() ? QByteArray::fromStdString(
                                   json::write(*found, json::schemaFileLimits).value_or("?"))
                                   .simplified()
                             : "nothing";
}

class ListAnswerTest : public QObject
{
    Q_OBJECT

  private slots:
    void shortcuts_data();
    void shortcuts();
    void whatIsNoListOfShortcuts();
    void globalShortcuts();
    void devices();
    void whatIsNoListOfDevices();
    void errorsInOurFile_data();
    void errorsInOurFile();
};

void ListAnswerTest::shortcuts_data()
{
    QTest::addColumn<QByteArray>("bind");
    QTest::addColumn<QByteArray>("expected"); // the keys and the description, empty for no shortcut
    const auto row = [](const char *name, const Bind &bind, const char *expected) {
        QTest::newRow(name) << textOf(bind) << QByteArray(expected);
    };
    row("one modifier", {}, "SUPER + Q|");
    row("no modifier", {.modmask = "0", .key = "\"Print\""}, "Print|");
    row("all four, in our order", {.modmask = "77"}, "SUPER + CTRL + ALT + SHIFT + Q|");
    row("a key by its number", {.key = "\"\"", .keycode = "24"}, "SUPER + code:24|");
    row("the mouse", {.key = "\"mouse:272\""}, "SUPER + mouse:272|");
    row("the wheel", {.key = "\"mouse_down\""}, "SUPER + mouse_down|");
    row("a description", {.description = "\"Close it\""}, "SUPER + Q|Close it");
    row("an odd description", {.description = R"("a \"b\" \\ c")"}, R"(SUPER + Q|a "b" \ c)");
    row("the name of the action", {.dispatcher = "\"HL.Dispatcher(exec_cmd)\""},
        "SUPER + Q|exec_cmd");
    row("both", {.description = "\"Mine\"", .dispatcher = "\"HL.Dispatcher(exec_cmd)\""},
        "SUPER + Q|Mine");
    row("a function", {.dispatcher = "\"function: 0x55d0\""}, "SUPER + Q|");
    // What `key-combination` can't say.
    row("caps lock held", {.modmask = "66"}, "");
    row("a modifier that is none", {.modmask = "-1"}, "");
    row("in a submap", {.submap = "\"resize\""}, "");
    row("any key", {.key = "\"\"", .catchAll = "true"}, "");
    row("no key", {.key = "\"\""}, "");
    row("an odd key", {.key = "\"a b\""}, "");
}

void ListAnswerTest::shortcuts()
{
    QFETCH(const QByteArray, bind);
    QFETCH(const QByteArray, expected);
    const std::optional<json::Value> found = readShortcuts(
        "[" + bind.toStdString() + ",\n" + textOf({.key = "\"last\""}).toStdString() + "]");
    if (!found.has_value()) {
        QFAIL("no list");
    }
    QByteArray all;
    for (const json::Value &shortcut : found->items()) {
        for (const char *field : {"keys", "description"}) {
            const json::Value *value = shortcut.find(field);
            all += value != nullptr ? QByteArray::fromStdString(std::string(value->string())) : "";
            all += field == std::string("keys") ? "|" : ";";
        }
    }
    QCOMPARE(all, (expected.isEmpty() ? QByteArray() : expected + ";") + "SUPER + last|;");
}

void ListAnswerTest::whatIsNoListOfShortcuts()
{
    QCOMPARE(shortcutsIn("[]").replace(" ", ""), QByteArray("[]"));
    for (const QByteArray &output : {
             QByteArray(),
             QByteArray("unknown request"),
             QByteArray("{}"),
             QByteArray("[1]"),
             QByteArray("[{}]"),
             "[" + textOf({}),
             "[" + textOf({.modmask = "\"64\""}) + "]",
             "[" + textOf({.catchAll = "0"}) + "]",
             "[" + textOf({.dispatcher = "null"}) + "]",
             "[" + textOf({}) + "] [" + textOf({}) + "]",
             "[" + textOf({}).replace("\"keycode\"", "\"key\"") + "]", // twice the same name
         }) {
        QCOMPARE(shortcutsIn(output), QByteArray("nothing"));
    }
}

void ListAnswerTest::globalShortcuts()
{
    const auto found = readGlobalShortcuts(
        R"([{"name": "caelestia:launcher", "description": "Toggle launcher"},
            {"name": "obs:", "description": ""}])");
    const std::vector<core::GlobalShortcut> expected = {
        {.name = "caelestia:launcher", .description = "Toggle launcher"},
        {.name = "obs:", .description = ""}, // the core checks the names
    };
    QCOMPARE(found, std::optional(expected));
    QVERIFY(readGlobalShortcuts("[]").has_value());
    QVERIFY(!readGlobalShortcuts("none").has_value());
    QVERIFY(!readGlobalShortcuts(R"([{"name": "a:b"}])").has_value());
    QVERIFY(!readGlobalShortcuts(R"([{"name": 1, "description": ""}])").has_value());
}

// As Hyprland prints it, but for the fields that nobody reads.
void ListAnswerTest::devices()
{
    using Kind = core::InputDevice::Kind;
    const std::vector<core::InputDevice> found = readDevices(R"({
"mice": [
    {
        "address": "0x5581", "name": "logitech-g502-1",
        "defaultSpeed": 0.00000, "scrollFactor": -1.00
    },    {
        "address": "0x5582", "name": "elan1200:00-04f3:3022-touchpad",
        "defaultSpeed": 0.00000, "scrollFactor": -1.00
    },    {"address": "0x5583", "name": "apple-inc.-magic-trackpad-2"}
],
"keyboards": [
    {"address": "0x5584", "name": "at-translated-set-2-keyboard", "main": true},
    {"address": "0x5585", "name": "keyboard-with-a-touchpad"}
],
"tablets": [
    {"address": "0x5586", "type": "tabletPad", "belongsTo": {"address": "0x0", "name": "wacom"}}
],
"touch": [

],
"switches": [
    {"address": "0x5587", "name": "Lid Switch"}
]
}
)");
    const std::vector<core::InputDevice> expected = {
        {.name = "logitech-g502-1", .kind = Kind::Mouse},
        {.name = "elan1200:00-04f3:3022-touchpad", .kind = Kind::Touchpad},
        {.name = "apple-inc.-magic-trackpad-2", .kind = Kind::Touchpad},
        {.name = "at-translated-set-2-keyboard", .kind = Kind::Keyboard},
        {.name = "keyboard-with-a-touchpad", .kind = Kind::Keyboard},
    };
    QCOMPARE(found, expected);
}

void ListAnswerTest::whatIsNoListOfDevices()
{
    QCOMPARE(readDevices(R"({"mice": [{"name": "a"}], "keyboards": []})").size(), std::size_t{1});
    for (
        const char *output : {
            "",
            "unknown request",
            "[]",
            R"({"mice": [{"name": "a"}]})",
            R"({"mice": {"name": "a"}, "keyboards": []})",
            R"({"mice": [{"name": "a"}], "keyboards": [{"name": 5}]})",
            R"({"mice": [{"name": "a"}], "keyboards": ["b"]})",
            R"({"mice": [{"name": "a"}], "keyboards": [{"name": "b", "active_layout_index": none}]})",
        }) {
        QVERIFY2(readDevices(output).empty(), output);
    }
}

void ListAnswerTest::errorsInOurFile_data()
{
    QTest::addColumn<QByteArray>("errors");
    QTest::addColumn<QByteArray>("found"); // `=` for one that is set elsewhere, `!` for another
    const QByteArray ours = "/home/x/.config/hypr/hyprconfig.lua:";
    const auto row = [](const char *name, const QByteArray &errors, const char *found) {
        QTest::newRow(name) << errors << QByteArray(found);
    };
    row("none", R"([""])", "");
    row("a gesture",
        "[\"" + ours +
            R"(12: hl.gesture: Gesture will be overshadowed by a previous gesture. )"
            R"(Previous SWIPE shadows new LEFT"])",
        "=12");
    row("something else", "[\"" + ours + R"(7: hl.monitor: error applying field 'mode'", ""])",
        "!7");
    row("two", "[\"" + ours + "3: hl.bind: a\", \"" + ours + "4: hl.bind: b\"]", "!3 !4");
    row("another file", R"(["/home/x/.config/hypr/hyprland.lua:12: hl.bind: a"])", "");
    row("one that only ends the same", R"(["/home/x/my-hyprconfig.lua:12: hl.bind: a"])", "");
    row("named by another file",
        "[\"/home/x/.config/hypr/hyprland.lua:2: error in " + ours + "9: a\"]", "");
    row("no line", "[\"" + ours + " a\", \"" + ours + "0: a\", \"" + ours + "-3: a\"]", "");
    row("no list", ours + "12: a", "");
    row("no texts", "[12]", "");
}

void ListAnswerTest::errorsInOurFile()
{
    QFETCH(const QByteArray, errors);
    QFETCH(const QByteArray, found);
    QByteArray all;
    for (const Refused &refused : readRefused(errors.toStdString())) {
        all += all.isEmpty() ? "" : " ";
        all += refused.why == Refused::Why::SetElsewhere ? "=" : "!";
        all += QByteArray::number(static_cast<qulonglong>(refused.line));
    }
    QCOMPARE(all, found);
}

} // namespace

QTEST_GUILESS_MAIN(ListAnswerTest)
#include "tst_listanswer.moc"
