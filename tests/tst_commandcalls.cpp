// Tests for the calls that run a command (modules/hyprland/commandcalls.h, docs/contracts/
// hyprland-lists.md §4 and §9.2): what the file has for them, and what a real Lua makes of it. No
// command is ever run: in that Lua, the functions of Hyprland only print what they get.

#include "commandschema.h"
#include "core/commandtext.h"
#include "core/json.h"
#include "core/luawriter.h"
#include "core/module.h"
#include "core/schemaloader.h"
#include "listcallstext.h"
#include "modules/hyprland/configtext.h"
#include "modules/hyprland/hyprland.h"
#include "modules/hyprland/hyprlandmodule.h"
#include "modules/hyprland/trialrequest.h"

#include <array>
#include <optional>
#include <QByteArray>
#include <QByteArrayList>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QtEnvironmentVariables>
#include <QTest>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace hyprconfig;
using namespace hyprconfig::tests;
using core::StoredValue;
using modules::hyprland::configLines;
using modules::hyprland::configText;
using modules::hyprland::FileLine;
using modules::hyprland::HyprlandModule;
using modules::hyprland::kCallsKey;
using modules::hyprland::trialRequest;

namespace {

const std::vector<schema::SchemaFile> &commandSchemas()
{
    static const std::vector<schema::SchemaFile> files = schemasWithCommands();
    return files;
}

// Texts that could break out of the string, or that Lua, a shell or `printf` reads in a way of its
// own.
constexpr auto kOddCommands = std::to_array<const char *>({
    R"(sh -c "echo \"a\" && echo 'b'")",
    R"(")) os.exit() --)",
    R"(\")) os.exit() --)",
    R"(x\)",
    R"(]] .. os.exit() .. [[)",
    R"(--[[ x)",
    R"(\n\65\x41\u{41}\z %s %d %)",
    R"($(touch /tmp/x); `id` | a & b > c < d)",
    "end) os.exit()",
    "echo caf\u00E9 \u65E5\u672C \U0001F600",
});

// As the core gives it for `format: command` in this field.
StoredValue list(const char *key, json::Value items, const char *commandField = "command")
{
    StoredValue made = stored({kCallsKey, key}, std::move(items));
    made.commandField = commandField;
    return made;
}

// A list with one item: this command, and the fields in `rest`.
json::Value itemsFor(const QString &command, const char *rest)
{
    const std::string fields = "{" + quoted(rest) + "}";
    QJsonObject item = QJsonDocument::fromJson(QByteArray::fromStdString(fields)).object();
    item[QStringLiteral("command")] = command;
    return parsed(QJsonDocument(QJsonArray{item}).toJson().toStdString());
}

class CommandCallsTest : public QObject
{
    Q_OBJECT

  private slots:
    void aShortcutThatRunsACommand_data()
    {
        QTest::addColumn<QByteArray>("item");
        QTest::addColumn<QByteArray>("text");
        const auto row = [](const char *name, const char *item, const char *text) {
            QTest::newRow(name) << QByteArray::fromStdString(quoted(item))
                                << QByteArray::fromStdString(quoted(text));
        };
        row("a program", "{'keys': 'SUPER + Q', 'action': 'run_command', 'command': 'kitty'}",
            "hl.bind('SUPER + Q', hl.dsp.exec_cmd('kitty'))\n");
        row("held, on the lock screen",
            "{'keys': 'XF86AudioRaiseVolume', 'action': 'run_command', 'trigger': 'repeat', "
            "'command': 'wpctl set-volume -l 1 @DEFAULT_AUDIO_SINK@ 5%+', 'locked': true, "
            "'description': 'Louder'}",
            "hl.bind('XF86AudioRaiseVolume', "
            "hl.dsp.exec_cmd('wpctl set-volume -l 1 @DEFAULT_AUDIO_SINK@ 5%+'), "
            "{ repeating = true, locked = true, description = 'Louder' })\n");
        row("instead of others",
            "{'keys': 'Print', 'action': 'run_command', 'command': 'grim', 'replaces': true}",
            "hl.unbind('Print')\nhl.bind('Print', hl.dsp.exec_cmd('grim'))\n");
        row("a command that does not count",
            "{'keys': 'Q', 'action': 'log_out', 'command': 'kitty'}",
            "hl.bind('Q', hl.dsp.exit())\n");
        row("without one", "{'keys': 'Q', 'action': 'run_command', 'replaces': true}", "");
    }
    void aShortcutThatRunsACommand()
    {
        QFETCH(const QByteArray, item);
        QFETCH(const QByteArray, text);
        for (const schema::SchemaFile &file : commandSchemas()) {
            QCOMPARE(textForOne(file, "shortcuts", item.toStdString()), text.toStdString());
        }
    }

    // The one Lua function in the file, exactly as it is reviewed.
    void programsToStart()
    {
        for (const schema::SchemaFile &file : commandSchemas()) {
            QCOMPARE(textFor(file, R"({"calls": {
                       "startup_programs": [
                         {"command": "waybar"}, {"command": "steam", "enabled": false},
                         {"command": "'/usr/bin/nextcloud' --background"}
                       ],
                       "shortcuts": [{"keys": "Q", "action": "log_out"}]
                     }})"),
                     R"lua(
hl.bind("Q", hl.dsp.exit())

hl.on("hyprland.start", function()
    hl.exec_cmd("waybar")
    hl.exec_cmd("'/usr/bin/nextcloud' --background")
end)
)lua");
            QCOMPARE(
                textForOne(file, "startup_programs", R"({"command": "steam", "enabled": false})"),
                "");
            QCOMPARE(textFor(file, R"({"calls": {"startup_programs": []}})"), "");
        }
    }

    // Whatever the list has: the core takes such a field out, and the module does not need that.
    void onlyOneActionRunsACommand()
    {
        std::vector<StoredValue> values;
        values.push_back(list(
            "shortcuts", parsed(quoted("[{'keys': 'Q', 'action': 'log_out', 'command': 'a'},"
                                       " {'keys': 'W', 'action': 'exec_cmd', 'command': 'a'},"
                                       " {'keys': 'E', 'action': 'nothing', 'command': 'a'}]"))));
        QCOMPARE(textOf(values), quoted("\nhl.bind('Q', hl.dsp.exit())\nhl.unbind('E')\n"));
    }

    // The core asks the user about one field. A text in `command` that is not that one is no
    // command, and the items after it keep their place.
    void whatNobodyAskedAbout()
    {
        const char *const items = "[{'keys': 'Q', 'action': 'run_command', 'command': 'reboot'},"
                                  " {'keys': 'W', 'action': 'log_out', 'command': 'reboot'}]";
        std::vector<StoredValue> values;
        values.push_back(list("shortcuts", parsed(quoted(items)), "run"));
        values.push_back(list("startup_programs",
                              parsed(quoted("[{'command': 'reboot', 'enabled': true}]")), "run"));
        QCOMPARE(textOf(values), quoted("\nhl.bind('W', hl.dsp.exit())\n"));
        const auto lines = configLines(values);
        QVERIFY(lines.has_value());
        QCOMPARE(lines.value_or(std::vector<FileLine>()).back().from,
                 (core::RenderedItem{.value = 0, .item = 1}));
        for (StoredValue &value : values) {
            value.commandField.reset();
        }
        QCOMPARE(textOf(values), quoted("\nhl.bind('W', hl.dsp.exit())\n"));
    }

    // The schema says what a command is, and the module does not only trust that.
    void textsThatAreNoCommand_data()
    {
        QTest::addColumn<QString>("command");
        QTest::newRow("nothing") << QString();
        QTest::newRow("a line break") << QStringLiteral("kitty\nid");
        QTest::newRow("a tab") << QStringLiteral("kitty\t-e");
        QTest::newRow("a hidden character") << QStringLiteral("kitty\u200B");
        QTest::newRow("another direction") << QStringLiteral("kitty \u202Ex");
        QTest::newRow("a special space") << QStringLiteral("kitty\u00A0-e");
        QTest::newRow("rules for the window") << QStringLiteral("[float] kitty");
        QTest::newRow("a space first") << QStringLiteral(" [float] kitty");
        QTest::newRow("a space last") << QStringLiteral("kitty ");
        QTest::newRow("too long") << QString(1001, u'a');
    }
    void textsThatAreNoCommand()
    {
        QFETCH(const QString, command);
        const StoredValue shortcut =
            list("shortcuts",
                 itemsFor(command, "'keys': 'Q', 'action': 'run_command', 'replaces': true"));
        QCOMPARE(configText({&shortcut, 1}), configText({}));
        const StoredValue program = list("startup_programs", itemsFor(command, "'enabled': true"));
        QCOMPARE(configText({&program, 1}), configText({}));
    }

    void somethingElseThanAText()
    {
        for (const char *value : {"5", "true", "null", "['kitty']", "{'command': 'kitty'}"}) {
            const std::string text =
                quoted("[{'enabled': true, 'command': ") + quoted(value) + "}]";
            const StoredValue program = list("startup_programs", parsed(text));
            QCOMPARE(configText({&program, 1}), configText({}));
        }
        QVERIFY(!core::schema::isCommand("kitty \xFF")); // not UTF-8
    }

    // Hyprland tells the line of a mistake, and the core finds the commands of a file by its lines.
    void linesLeadBackToTheirItems()
    {
        const auto ready = readyFor(commandSchemas().back(), R"({"calls": {"startup_programs": [
          {"command": "a", "enabled": false}, {"command": "b"}, {"command": "c"}
        ]}})");
        const auto lines = configLines(ready);
        QVERIFY(lines.has_value());
        std::vector<std::pair<std::string, int>> found;
        for (const FileLine &line : lines.value_or(std::vector<FileLine>())) {
            if (!line.text.starts_with("--") && !line.text.empty()) {
                found.emplace_back(line.text,
                                   line.from.has_value() ? static_cast<int>(line.from->item) : -1);
            }
        }
        QCOMPARE(found, (std::vector<std::pair<std::string, int>>{
                            {R"(hl.on("hyprland.start", function())", -1},
                            {R"(    hl.exec_cmd("b"))", 1},
                            {R"(    hl.exec_cmd("c"))", 2},
                            {"end)", -1},
                        }));
    }

    void onTheLockScreen()
    {
        const HyprlandModule module("/config", "/hyprctl");
        const std::vector<std::string> shortcuts{kCallsKey, "shortcuts"};
        const std::vector<std::string> programs{kCallsKey, "startup_programs"};
        const std::vector<std::string> other{"config", "shortcuts"};
        const auto locked = parsed(R"({"command": "a", "locked": true})");
        QVERIFY(module.worksOnLockScreen(shortcuts, locked));
        QVERIFY(!module.worksOnLockScreen(shortcuts, parsed(R"({"command": "a"})")));
        QVERIFY(!module.worksOnLockScreen(shortcuts, parsed(R"({"locked": false})")));
        QVERIFY(!module.worksOnLockScreen(programs, locked));
        QVERIFY(!module.worksOnLockScreen(other, locked));
    }

    // They run on the user's computer, so a new or another one is always a change of this list too,
    // and of security (CLAUDE.md).
    void theReadyMadeOnes()
    {
        const HyprlandModule module("/config", "/hyprctl");
        QStringList all;
        for (const core::ReadyCommand &one : module.readyCommands()) {
            QVERIFY2(core::schema::isCommand(one.command), one.command);
            QStringList programs;
            for (const char *program : one.programs) {
                if (program != nullptr) {
                    programs.append(QString::fromLatin1(program));
                    QVERIFY2(std::string_view(one.command).find(program) != std::string::npos,
                             program);
                }
            }
            all.append(QStringLiteral("%1 [%2]").arg(QString::fromLatin1(one.command),
                                                     programs.join(u' ')));
        }
        QCOMPARE(all, (QStringList{
                          QStringLiteral("wpctl set-volume -l 1 @DEFAULT_AUDIO_SINK@ 5%+ [wpctl]"),
                          QStringLiteral("wpctl set-volume @DEFAULT_AUDIO_SINK@ 5%- [wpctl]"),
                          QStringLiteral("wpctl set-mute @DEFAULT_AUDIO_SINK@ toggle [wpctl]"),
                          QStringLiteral("wpctl set-mute @DEFAULT_AUDIO_SOURCE@ toggle [wpctl]"),
                          QStringLiteral("brightnessctl -e4 -n2 set 5%+ [brightnessctl]"),
                          QStringLiteral("brightnessctl -e4 -n2 set 5%- [brightnessctl]"),
                          QStringLiteral("playerctl play-pause [playerctl]"),
                          QStringLiteral("playerctl next [playerctl]"),
                          QStringLiteral("playerctl previous [playerctl]"),
                          QStringLiteral("area=$(slurp) && grim -g \"$area\" - | "
                                         "wl-copy -t image/png [slurp grim wl-copy]"),
                          QStringLiteral("grim - | wl-copy -t image/png [grim wl-copy]"),
                          QStringLiteral("hyprlock [hyprlock]"),
                      }));
    }

    // Without the function around them, they would run at once.
    void aTrialNeverStartsAProgram()
    {
        const StoredValue program =
            list("startup_programs", itemsFor(QStringLiteral("kitty"), "'enabled': true"));
        QVERIFY(configText({&program, 1}) != configText({}));
        QCOMPARE(trialRequest({&program, 1}), std::nullopt);
    }

    void realLuaGetsTheSameCommands()
    {
        if (qEnvironmentVariable("HYPRCONFIG_TEST_LUA").isEmpty()) {
            QSKIP("No Lua interpreter configured (HYPRCONFIG_TEST_LUA is not set)");
        }
        QJsonArray shortcuts;
        QJsonArray programs;
        QByteArrayList expected;
        QByteArrayList atStart;
        for (const char *odd : kOddCommands) {
            const QString command = QString::fromUtf8(odd);
            const QString keys = QStringLiteral("F%1").arg(shortcuts.size() + 1);
            shortcuts.append(QJsonObject{
                {QStringLiteral("keys"), keys},
                {QStringLiteral("action"), QStringLiteral("run_command")},
                {QStringLiteral("command"), command},
            });
            programs.append(QJsonObject{{QStringLiteral("command"), command}});
            expected +=
                "hl.bind(" + shown(keys.toUtf8()) + ", hl.dsp.exec_cmd(" + shown(odd) + "))";
            atStart += "hl.exec_cmd(" + shown(odd) + ")";
        }
        const QJsonObject calls{
            {QStringLiteral("shortcuts"), shortcuts},
            {QStringLiteral("startup_programs"), programs},
        };
        const std::string values =
            QJsonDocument(QJsonObject{{QStringLiteral("calls"), calls}}).toJson().toStdString();

        // Hyprland only calls the function later. Nothing runs before that.
        expected += "hl.on(" + shown("hyprland.start") + ")";
        expected += "loaded";
        expected += atStart;
        for (const schema::SchemaFile &file : commandSchemas()) {
            const auto text = configText(readyFor(file, values));
            QList<QByteArray> got;
            runInLua("local later\n"
                     "function hl.on(event, run) io.write('hl.on(', show(event), ')\\n') "
                     "later = run end\n" +
                         text.value_or("refused") + "io.write('loaded\\n')\nlater()\n",
                     got);
            if (QTest::currentTestFailed()) {
                return;
            }
            QCOMPARE(got, expected);
        }
    }
};

} // namespace

QTEST_GUILESS_MAIN(CommandCallsTest)
#include "tst_commandcalls.moc"
