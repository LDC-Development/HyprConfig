// Tests for the settings of one device (modules/hyprland/devicecalls.h), as calls in
// hyprconfig.lua. No file is written and no program of Hyprland runs. The values go the way of a
// save: the shipped schemas check them first.

#include "core/luawriter.h"
#include "listcallstext.h"
#include "modules/hyprland/hyprland.h"

#include <array>
#include <QByteArray>
#include <QList>
#include <QTest>
#include <set>
#include <span>
#include <string>

using namespace hyprconfig;
using namespace hyprconfig::tests;

namespace {

constexpr auto kPointer = std::to_array<FieldRow>({
    {"sensitivity", "-0.5", "sensitivity = -0.5"},
    {"accel_profile", "'flat'", "accel_profile = 'flat'"},
    {"left_handed", "true", "left_handed = true"},
    {"natural_scroll", "false", "natural_scroll = false"},
    {"scroll_factor", "1.5", "scroll_factor = 1.5"},
});

constexpr auto kTouchpad = std::to_array<FieldRow>({
    {"tap_to_click", "false", "tap_to_click = false"},
    {"tap_and_drag", "false", "tap_and_drag = false"},
    {"disable_while_typing", "false", "disable_while_typing = false"},
    {"clickfinger_behavior", "true", "clickfinger_behavior = true"},
    {"middle_button_emulation", "true", "middle_button_emulation = true"},
});

constexpr auto kKeyboard = std::to_array<FieldRow>({
    {"kb_layout", "'br,us'", "kb_layout = 'br,us'"},
    {"kb_variant", "',intl'", "kb_variant = ',intl'"},
    {"kb_options", "'grp:alt_shift_toggle'", "kb_options = 'grp:alt_shift_toggle'"},
    {"repeat_rate", "50", "repeat_rate = 50"},
    {"repeat_delay", "300", "repeat_delay = 300"},
    {"numlock_by_default", "true", "numlock_by_default = true"},
});

std::string deviceWith(const char *kind, const std::string &fields)
{
    return quoted("{'device': 'a', 'kind': '") + kind + "\"" + fields + "}";
}

class DeviceCallsTest : public QObject
{
    Q_OBJECT

  private slots:
    void everyFieldOfTheSchemas();
    void settings_data();
    void settings();
    void fieldsOfAnotherKind_data();
    void fieldsOfAnotherKind();
    void turnedOnOrOff();
    void whatIsLeftOut();
    void theSameDeviceTwice();
    void theirPlaceInTheFile();
    void realLuaRunsThem();
};

// A field that the module does not know would do nothing, and say nothing.
void DeviceCallsTest::everyFieldOfTheSchemas()
{
    std::set<std::string> known = namesIn(kPointer, {"device", "kind", "enabled"});
    known.merge(namesIn(kTouchpad, {}));
    known.merge(namesIn(kKeyboard, {}));
    for (const schema::SchemaFile &file : schemas()) {
        QCOMPARE(fieldsOf(file, "devices"), known);
    }
}

void DeviceCallsTest::settings_data()
{
    QTest::addColumn<QByteArray>("kind");
    QTest::addColumn<QByteArray>("field");
    QTest::addColumn<QByteArray>("call");
    const auto rows = [](const char *kind, std::span<const FieldRow> all) {
        for (const auto &[field, value, call] : all) {
            QTest::addRow("%s: %s", kind, field)
                << QByteArray(kind)
                << QByteArray::fromStdString(quoted(", '") + field + quoted("': ") + quoted(value))
                << QByteArray::fromStdString(quoted(call));
        }
    };
    rows("mouse", kPointer);
    rows("touchpad", kPointer);
    rows("touchpad", kTouchpad);
    rows("keyboard", kKeyboard);
}

// What the item sets, and that the device is on, and nothing else: the rest follows the options for
// all devices.
void DeviceCallsTest::settings()
{
    QFETCH(const QByteArray, kind);
    QFETCH(const QByteArray, field);
    QFETCH(const QByteArray, call);
    for (const schema::SchemaFile &file : schemas()) {
        QCOMPARE(textForOne(file, "devices", deviceWith(kind, field.toStdString())),
                 quoted("hl.device({ name = 'a', enabled = true, ") + call.toStdString() + " })\n");
    }
}

void DeviceCallsTest::fieldsOfAnotherKind_data()
{
    QTest::addColumn<QByteArray>("kind");
    QTest::addColumn<QByteArray>("field");
    const auto rows = [](const char *kind, std::span<const FieldRow> all) {
        for (const auto &[field, value, call] : all) {
            QTest::addRow("%s: %s", kind, field)
                << QByteArray(kind)
                << QByteArray::fromStdString(quoted(", '") + field + quoted("': ") + quoted(value));
        }
    };
    rows("mouse", kTouchpad);
    rows("mouse", kKeyboard);
    rows("touchpad", kKeyboard);
    rows("keyboard", kPointer);
    rows("keyboard", kTouchpad);
}

// Such as those from before the user picked another kind. The state keeps them.
void DeviceCallsTest::fieldsOfAnotherKind()
{
    QFETCH(const QByteArray, kind);
    QFETCH(const QByteArray, field);
    for (const schema::SchemaFile &file : schemas()) {
        QCOMPARE(textForOne(file, "devices", deviceWith(kind, field.toStdString())),
                 quoted("hl.device({ name = 'a', enabled = true })\n"));
    }
}

// On when the item does not say, like on the screen, also when a file of the user turned it off.
void DeviceCallsTest::turnedOnOrOff()
{
    for (const schema::SchemaFile &file : schemas()) {
        for (const char *kind : {"mouse", "touchpad", "keyboard"}) {
            QCOMPARE(textForOne(file, "devices", deviceWith(kind, "")),
                     quoted("hl.device({ name = 'a', enabled = true })\n"));
            QCOMPARE(textForOne(file, "devices", deviceWith(kind, quoted(", 'enabled': false"))),
                     quoted("hl.device({ name = 'a', enabled = false })\n"));
        }
    }
    // The module writes nothing for an item without any setting, which the core never gives it.
    const StoredValue bare = stored({modules::hyprland::kCallsKey, modules::hyprland::kDevicesKey},
                                    parsed(R"([{"device": "a", "kind": "mouse"}])"));
    QCOMPARE(configText({&bare, 1}), configText({}));
}

void DeviceCallsTest::whatIsLeftOut()
{
    for (const schema::SchemaFile &file : schemas()) {
        QCOMPARE(textForOne(file, "devices", quoted("{'kind': 'mouse', 'left_handed': true}")), "");
        // Hyprland writes all names in lower case, with a `-` for each space.
        QCOMPARE(textForOne(file, "devices",
                            quoted("{'device': 'A Mouse', 'kind': 'mouse', 'left_handed': true}")),
                 "");
    }
}

void DeviceCallsTest::theSameDeviceTwice()
{
    for (const schema::SchemaFile &file : schemas()) {
        QCOMPARE(textForOne(file, "devices",
                            deviceWith("mouse", quoted(", 'left_handed': true")) + ", " +
                                deviceWith("keyboard", quoted(", 'repeat_rate': 3"))),
                 "");
    }
}

void DeviceCallsTest::theirPlaceInTheFile()
{
    for (const schema::SchemaFile &file : schemas()) {
        QCOMPARE(textFor(file, quoted(R"({'calls': {
          'window_rules': [{'name': 'A', 'match': {'class': 'a'}, 'float': true}],
          'devices': [
            {'device': 'synps/2-synaptics-touchpad', 'kind': 'touchpad', 'sensitivity': 0.25,
             'tap_to_click': true, 'kb_layout': 'us'},
            {'device': 'b', 'kind': 'mouse', 'sensitivity': 0}
          ],
          'monitors': [{'monitor': 'DP-1'}]
        }})")),
                 quoted(R"lua(
hl.monitor({ output = 'DP-1', disabled = false })

hl.device({ name = 'synps/2-synaptics-touchpad', enabled = true, sensitivity = 0.25, tap_to_click = true })
hl.device({ name = 'b', enabled = true, sensitivity = 0 })

hl.window_rule({ match = { class = 'a' }, float = true })
)lua"));
    }
}

void DeviceCallsTest::realLuaRunsThem()
{
    if (qEnvironmentVariable("HYPRCONFIG_TEST_LUA").isEmpty()) {
        QSKIP("No Lua interpreter configured (HYPRCONFIG_TEST_LUA is not set)");
    }
    for (const schema::SchemaFile &file : schemas()) {
        QList<QByteArray> calls;
        runInLua(textFor(file, R"json({"calls": {"devices": [
                   {"device": "é\"})os.exit()--\\", "kind": "keyboard", "kb_layout": "br"}
                 ]}})json"),
                 calls);
        if (QTest::currentTestFailed()) {
            return;
        }
        QCOMPARE(calls, QList<QByteArray>{"hl.device({enabled=true kb_layout=" + shown("br") +
                                          " name=" + shown("é\"})os.exit()--\\") + "})"});
    }
}

} // namespace

QTEST_GUILESS_MAIN(DeviceCallsTest)
#include "tst_devicecalls.moc"
