// Tests for the lists of Hyprland on their whole way: the schemas that the app ships, the bridge,
// the files, the module of Hyprland, and the calls of `hyprctl` (docs/contracts/hyprland-lists.md).
// The program is tests/fakes/fake_hyprctl_query.cpp, which never contacts Hyprland.
//
// Every test works in a new temporary folder, which is also HOME.

#include "commandschema.h"
#include "core/bridge/chosencommandbridge.h"
#include "core/bridge/issuebridge.h"
#include "core/bridge/operationbridge.h"
#include "core/bridge/optionbridge.h"
#include "core/bridge/targetbridge.h"
#include "core/chosencommand.h"
#include "core/issue.h"
#include "core/schemaloader.h"
#include "core/versiondetect.h"
#include "modules/hyprland/hyprland.h"
#include "modules/hyprland/hyprlandmodule.h"

#include <array>
#include <chrono>
#include <filesystem>
#include <map>
#include <memory>
#include <QByteArray>
#include <QByteArrayList>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QList>
#include <QObject>
#include <QRegularExpression>
#include <QSignalSpy>
#include <QString>
#include <QStringList>
#include <QTemporaryDir>
#include <QtEnvironmentVariables>
#include <QTest>
#include <QVariant>
#include <string>
#include <utility>
#include <variant>
#include <vector>

using namespace hyprconfig;
using namespace hyprconfig::bridge;
using namespace std::chrono_literals;
using core::IssueCode;
using modules::hyprland::HyprlandModule;
using tests::schemasWithCommands;
namespace fs = std::filesystem;
namespace schema = core::schema;

namespace {

constexpr const char *kTwoMonitors = R"([
  {"monitor": "DP-1", "mode": "2560x1440@144", "position": "0x0", "scale": 1.25},
  {"monitor": "HDMI-A-1", "enabled": false}
])";

constexpr std::array<const char *, 2> kCalls = {
    R"(hl.monitor({ output = "DP-1", disabled = false, mode = "2560x1440@144", )"
    R"(position = "0x0", scale = 1.25 }))",
    R"(hl.monitor({ output = "HDMI-A-1", disabled = true }))",
};

// A command of the user, and what the file has for it.
constexpr const char *kShortcut = R"({"keys": "XF86AudioMute", "action": "run_command", )"
                                  R"("command": "wpctl set-mute @DEFAULT_AUDIO_SINK@ toggle"})";
constexpr const char *kShortcutCall =
    R"(hl.bind("XF86AudioMute", hl.dsp.exec_cmd("wpctl set-mute @DEFAULT_AUDIO_SINK@ toggle")))";

// The shipped schemas, without the lock of the monitors: it is there until the window can try a
// change (docs/contracts/hyprland-lists.md §10).
std::vector<schema::SchemaFile> unlockedSchemas()
{
    std::vector<schema::SchemaFile> schemas;
    for (const char *name : {"0.56.json", "0.57.json"}) {
        QFile file(QStringLiteral(HYPRCONFIG_SCHEMA_DIR "/hyprland/") + QString::fromLatin1(name));
        if (!file.open(QIODevice::ReadOnly)) {
            qFatal("a schema of Hyprland can't be read");
        }
        QByteArray text = file.readAll();
        const QByteArray lock = "      \"readOnly\": true,\n";
        if (text.count(lock) != 1) {
            qFatal("only the monitors are locked");
        }
        text.replace(lock, "");
        auto read =
            schema::parseSchemaFile(text.toStdString(), "hyprland", modules::hyprland::locations());
        auto *parsed = std::get_if<schema::SchemaFile>(&read);
        if (parsed == nullptr) {
            qFatal("a schema of Hyprland is not valid");
        }
        schemas.push_back(std::move(*parsed));
    }
    return schemas;
}

QVariant fromJson(const char *text)
{
    return QJsonDocument::fromJson(text).array().toVariantList();
}

class TestHyprlandLists : public QObject
{
    Q_OBJECT

    std::unique_ptr<QTemporaryDir> m_home;
    fs::path m_file;
    std::unique_ptr<HyprlandModule> m_module;
    std::unique_ptr<TargetBridge> m_target;

    [[nodiscard]] fs::path at(const char *name) const
    {
        return fs::path(m_home->path().toStdString()) / name;
    }

    static QByteArray contentOf(const fs::path &path)
    {
        QFile file(QString::fromStdString(path.string()));
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray("<none>");
    }

    void answerWith(const char *request, const QByteArray &answer) const
    {
        QFile file(QString::fromStdString((at("query") / request).string()));
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        QCOMPARE(file.write(answer), answer.size());
    }

    // The calls that change something, without the questions.
    [[nodiscard]] QByteArrayList changes() const
    {
        QByteArrayList calls = contentOf(at("query") / "calls").split('\n');
        calls.removeIf([](const QByteArray &call) {
            return call.isEmpty() || call.startsWith("-j --batch ") || call == "<none>";
        });
        return calls;
    }

    // Every file of the user and of the app, with its content.
    [[nodiscard]] std::map<std::string, QByteArray> everything() const
    {
        std::map<std::string, QByteArray> files;
        for (const char *folder : {"config", "state"}) {
            if (!fs::exists(at(folder))) {
                continue;
            }
            for (const auto &entry : fs::recursive_directory_iterator(at(folder))) {
                if (entry.is_regular_file()) {
                    files[entry.path().string()] = contentOf(entry.path());
                }
            }
        }
        return files;
    }

    void open(const char *version = "0.57.2",
              std::vector<schema::SchemaFile> schemas = unlockedSchemas())
    {
        const QString program = qEnvironmentVariable("HYPRCONFIG_TEST_HYPRCTL");
        QVERIFY2(QDir::isAbsolutePath(program), "run this test through ctest");
        m_target.reset();
        m_module = std::make_unique<HyprlandModule>(at("config"), program.toStdString());
        m_target =
            std::make_unique<TargetBridge>(QStringLiteral("hyprland"), QStringLiteral("Hyprland"));
        m_target->setHasOutsideConfig(true);
        m_target->setDetected(
            {
                .failure = core::version::Failure::None,
                .version = schema::parseVersion(version),
                .reported = version,
                .distributor = {},
            },
            std::move(schemas));
        m_target->openFiles(*m_module, at("state"));
        QCOMPARE(m_target->status(), TargetBridge::Ready);
    }

    [[nodiscard]] OptionBridge *monitors() const
    {
        return m_target->option(QStringLiteral("monitors"));
    }

    // Such as `kitty in shortcuts 0`.
    [[nodiscard]] QStringList commandsToConfirm() const
    {
        QStringList all;
        for (const ChosenCommandValue &one : m_target->commandsToConfirm()) {
            all.append(QStringLiteral("%1 in %2 %3%4")
                           .arg(one.command, one.option->id())
                           .arg(one.item)
                           .arg(one.onLockScreen ? QStringLiteral(", locked") : QString()));
        }
        return all;
    }
    [[nodiscard]] bool setList(const char *option, const std::string &items) const
    {
        return m_target->option(QString::fromLatin1(option))->set(fromJson(items.c_str())).ok();
    }

    void saveAll() const
    {
        QSignalSpy finished(m_target.get(), &TargetBridge::operationFinished);
        QVERIFY(m_target->save().ok());
        QVERIFY(finished.wait());
        const auto result = finished.at(0).at(0).value<OperationResultValue>();
        QCOMPARE(result.outcome, Operations::Done);
        QCOMPARE(result.reload, Operations::ReloadDone);
    }
    void confirmAndSave() const
    {
        QVariantList shown;
        for (const ChosenCommandValue &one : m_target->commandsToConfirm()) {
            shown.append(QVariant::fromValue(one));
        }
        QVERIFY(m_target->confirmCommands(shown).ok());
        saveAll();
    }
    // The file, without the comment at its top.
    [[nodiscard]] QByteArray written() const
    {
        const QByteArray text = contentOf(m_file);
        return text.mid(text.indexOf("\n\n") + 2);
    }

    // Tries the changes, until Hyprland has them.
    void startTrial() const
    {
        QVERIFY(m_target->tryChanges().ok());
        QTRY_VERIFY(m_target->trySecondsLeft() > 0);
    }

    // Tries and saves the changes.
    void trySaving() const
    {
        startTrial();
        QSignalSpy finished(m_target.get(), &TargetBridge::operationFinished);
        QVERIFY(m_target->keepTried().ok());
        QVERIFY(finished.wait());
        const auto result = finished.at(0).at(0).value<OperationResultValue>();
        QCOMPARE(result.outcome, Operations::Done);
        QCOMPARE(result.reload, Operations::ReloadDone);
    }

  private slots:
    void init()
    {
        // Qt says that one when it stops hyprctl, which the next question or a save can do.
        QTest::failOnWarning(
            QRegularExpression(QStringLiteral("^(?!QProcess: Destroyed while process)")));
        m_home = std::make_unique<QTemporaryDir>();
        QVERIFY(m_home->isValid());
        qputenv("HOME", QFile::encodeName(m_home->path()));
        QVERIFY(QDir().mkpath(m_home->filePath(QStringLiteral("query"))));
        answerWith("configerrors", "[\"\"]");
        m_file = at("config") / "hypr" / "hyprconfig.lua";
    }

    // The module last: it stops the programs that still run, which write to the test's folder.
    void cleanup()
    {
        m_target.reset();
        m_module.reset();
    }

    void twoMonitors_data()
    {
        QTest::addColumn<QByteArray>("version");
        QTest::newRow("0.56") << QByteArray("0.56.2");
        QTest::newRow("0.57") << QByteArray("0.57.2");
    }

    void twoMonitors()
    {
        QFETCH(const QByteArray, version);
        open(version);
        QVERIFY(monitors()->set(fromJson(kTwoMonitors)).ok());
        QCOMPARE(static_cast<IssueCode>(m_target->save().issues.constFirst().code),
                 IssueCode::NotTried);
        startTrial();
        const QByteArray tried = QByteArray("eval ") + kCalls[0] + "; " + kCalls[1];
        QCOMPARE(changes(), QByteArrayList{tried});
        QVERIFY(everything().empty()); // trying a change writes nothing

        QSignalSpy finished(m_target.get(), &TargetBridge::operationFinished);
        QVERIFY(m_target->keepTried().ok());
        QVERIFY(finished.wait());
        const QByteArray text = contentOf(m_file);
        QVERIFY(text.startsWith("-- Written by HyprConfig."));
        QCOMPARE(text.mid(text.indexOf("\n\n") + 2),
                 QByteArray(kCalls[0]) + "\n" + kCalls[1] + "\n");
        QCOMPARE(changes(), (QByteArrayList{tried, "reload"}));
    }

    void aWrongValueIsRefused_data()
    {
        QTest::addColumn<QByteArray>("monitors");
        QTest::addColumn<IssueCode>("code");
        QTest::newRow("mode") << QByteArray(R"([{"monitor": "DP-1", "mode": "1080p"}])")
                              << IssueCode::BadFormat;
        QTest::newRow("name") << QByteArray(R"([{"monitor": "/dispatch exit"}])")
                              << IssueCode::BadFormat;
        QTest::newRow("scale") << QByteArray(R"([{"monitor": "DP-1", "scale": 40}])")
                               << IssueCode::AboveMaximum;
        QTest::newRow("no name") << QByteArray(R"([{"scale": 2}])") << IssueCode::MissingField;
        QTest::newRow("not ours") << QByteArray(R"([{"monitor": "DP-1", "icc": "a.icc"}])")
                                  << IssueCode::BadKey;
        QTest::newRow("twice") << QByteArray(R"([{"monitor": "DP-1"}, {"monitor": "DP-1"}])")
                               << IssueCode::DuplicateItem;
    }

    void aWrongValueIsRefused()
    {
        QFETCH(const QByteArray, monitors);
        QFETCH(const IssueCode, code);
        open();
        const EditResultValue result = this->monitors()->set(fromJson(monitors));
        QCOMPARE(result.issues.size(), 1);
        QCOMPARE(static_cast<IssueCode>(result.issues.constFirst().code), code);
        QVERIFY(!m_target->hasUnsavedChanges());
    }

    void undoBringsTheOldFileBack()
    {
        open();
        QVERIFY(monitors()->set(fromJson(kTwoMonitors)).ok());
        trySaving();
        const auto before = contentOf(m_file);
        QVERIFY(monitors()->setAt({0, QStringLiteral("scale")}, 2).ok());
        trySaving();
        QVERIFY(contentOf(m_file) != before);
        QVERIFY(contentOf(m_file).contains("scale = 2 }"));

        QSignalSpy finished(m_target.get(), &TargetBridge::operationFinished);
        QVERIFY(m_target->undoLastSave().ok());
        QVERIFY(finished.wait());
        QCOMPARE(contentOf(m_file), before);
        QCOMPARE(monitors()->value(), fromJson(kTwoMonitors));
        QCOMPARE(changes().constLast(), "reload");
    }

    void aTrialThatIsNotKept()
    {
        open();
        QVERIFY(monitors()->set(fromJson(kTwoMonitors)).ok());
        startTrial();
        QSignalSpy ended(m_target.get(), &TargetBridge::tryEnded);
        QVERIFY(m_target->stopTrying().ok());
        QVERIFY(ended.wait());
        QCOMPARE(ended.at(0).at(0).toBool(), false);
        QVERIFY(ended.at(0).at(1).value<QList<IssueValue>>().isEmpty());
        QCOMPARE(changes().size(), 2);
        QCOMPARE(changes().constLast(), "reload");
        QVERIFY(everything().empty());
        QVERIFY(m_target->hasUnsavedChanges());
    }

    void whatHyprlandDoesNotTake_data()
    {
        QTest::addColumn<QByteArray>("answer");
        QTest::newRow("an error") << QByteArray("error: hl.monitor: error applying field 'mode'\n");
        QTest::newRow("not there") << QByteArray("Couldn't connect to it. (4)\n");
        QTest::newRow("no answer") << QByteArray();
    }

    void whatHyprlandDoesNotTake()
    {
        QFETCH(const QByteArray, answer);
        open();
        m_module->setReloadTimeout(500ms);
        answerWith("eval", answer);
        QVERIFY(monitors()->set(fromJson(kTwoMonitors)).ok());
        QSignalSpy ended(m_target.get(), &TargetBridge::tryEnded);
        QVERIFY(m_target->tryChanges().ok());
        QVERIFY(ended.wait());
        QCOMPARE(ended.at(0).at(0).toBool(), false);
        const auto issues = ended.at(0).at(1).value<QList<IssueValue>>();
        QCOMPARE(issues.size(), 1);
        QCOMPARE(static_cast<IssueCode>(issues.constFirst().code), IssueCode::TryFailed);
        // Hyprland may have taken a part of it.
        QCOMPARE(changes().constLast(), "reload");
        QVERIFY(everything().empty());
    }

    // There is nothing to send, so nothing can go wrong.
    void aTrialWithoutMonitors()
    {
        open();
        QVERIFY(monitors()->set(fromJson(kTwoMonitors)).ok());
        trySaving();
        QVERIFY(monitors()->reset().ok());
        const qsizetype before = changes().size();
        startTrial();
        QCOMPARE(changes().size(), before);
    }

    void aCommandOfTheUser_data() { twoMonitors_data(); }
    void aCommandOfTheUser()
    {
        QFETCH(const QByteArray, version);
        open(version, schemasWithCommands());
        QVERIFY(setList("shortcuts", "[" + std::string(kShortcut) + "]"));
        QCOMPARE(static_cast<IssueCode>(m_target->save().issues.constFirst().code),
                 IssueCode::CommandNotConfirmed);
        QVERIFY(everything().empty());
        QCOMPARE(commandsToConfirm(),
                 QStringList{
                     QStringLiteral("wpctl set-mute @DEFAULT_AUDIO_SINK@ toggle in shortcuts 0")});
        confirmAndSave();
        QCOMPARE(written(), QByteArray(kShortcutCall) + "\n");
        // The app never runs it, and never gives it to hyprctl.
        QCOMPARE(changes(), QByteArrayList{"reload"});

        // After a new start: other keys are no other command, but the lock screen is.
        open(version, schemasWithCommands());
        const auto changed = [](const char *before, const char *after) {
            const QString text = QString::fromLatin1(kShortcut).replace(QString::fromLatin1(before),
                                                                        QString::fromLatin1(after));
            return "[" + text.toStdString() + "]";
        };
        QVERIFY(setList("shortcuts", changed("XF86AudioMute", "SUPER + M")));
        QCOMPARE(commandsToConfirm(), QStringList());
        QVERIFY(setList("shortcuts", changed("}", R"(, "locked": true})")));
        QCOMPARE(commandsToConfirm(),
                 QStringList{QStringLiteral(
                     "wpctl set-mute @DEFAULT_AUDIO_SINK@ toggle in shortcuts 0, locked")});
    }

    void programsToStart_data() { twoMonitors_data(); }
    void programsToStart()
    {
        QFETCH(const QByteArray, version);
        open(version, schemasWithCommands());
        QVERIFY(setList("shortcuts", "[" + std::string(kShortcut) + "]"));
        confirmAndSave();
        const QByteArray before = contentOf(m_file);
        QVERIFY(setList("startup_programs", R"([{"command": "waybar"}, {"command": "steam"}])"));
        // The one of the shortcut is in the file already.
        QCOMPARE(commandsToConfirm(), (QStringList{QStringLiteral("waybar in startup_programs 0"),
                                                   QStringLiteral("steam in startup_programs 1")}));
        confirmAndSave();
        QCOMPARE(written(), QByteArray(kShortcutCall) + R"lua(

hl.on("hyprland.start", function()
    hl.exec_cmd("waybar")
    hl.exec_cmd("steam")
end)
)lua");
        QCOMPARE(m_target->restartOptions().size(), 1); // Hyprland starts them when it starts
        QCOMPARE(m_target->restartOptions().constFirst()->id(), QStringLiteral("startup_programs"));

        QSignalSpy finished(m_target.get(), &TargetBridge::operationFinished);
        QVERIFY(m_target->undoLastSave().ok());
        QVERIFY(finished.wait());
        QCOMPARE(contentOf(m_file), before);
        QCOMPARE(changes(), (QByteArrayList{"reload", "reload", "reload"}));
    }

    // A schema is only data. One that is wrong, by mistake or on purpose, never brings a command
    // into the file: the module only takes one from the field that the core asks about.
    void aSchemaNeverBringsACommand_data()
    {
        QTest::addColumn<QByteArrayList>("changes");
        QTest::addColumn<QByteArray>("option");
        QTest::addColumn<QByteArray>("items");
        const QByteArray program =
            R"("command": {"type": "string", "format": "command", "title": "Command"},)";
        const QByteArray other =
            R"("command": {"type": "string", "default": "reboot", "title": "C"},)";
        QTest::newRow("a program that is only a text")
            << QByteArrayList{program, R"("command": {"type": "string", "title": "Command"},)"}
            << QByteArray("startup_programs") << QByteArray(R"([{"command": "reboot"}])");
        QTest::newRow("a program of the schema")
            << QByteArrayList{program, other} << QByteArray("startup_programs")
            << QByteArray(R"([{"command": "reboot"}, {"command": "kitty"}])");
        QTest::newRow("a shortcut of the schema")
            << QByteArrayList{"            \"format\": \"command\",\n",
                              "            \"default\": \"reboot\",\n",}
            << QByteArray("shortcuts")
            << QByteArray(R"([{"keys": "Print", "action": "run_command", "replaces": true}])");
        QTest::newRow("a yes for another field")
            << QByteArrayList{program,
                              R"("run": {"type": "string", "format": "command", "title": "R"},)" +
                                  other,
                              R"("x-order": ["command", "enabled"])",
                              R"("x-order": ["run", "command", "enabled"])",}
            << QByteArray("startup_programs")
            << QByteArray(R"([{"run": "kitty", "command": "reboot"}])");
    }
    void aSchemaNeverBringsACommand()
    {
        QFETCH(const QByteArrayList, changes);
        QFETCH(const QByteArray, option);
        QFETCH(const QByteArray, items);
        open("0.57.2", schemasWithCommands(changes));
        QVERIFY(setList(option.constData(), items.toStdString()));
        confirmAndSave();
        const QByteArray text = contentOf(m_file);
        QVERIFY(text.startsWith("-- Written by HyprConfig."));
        QVERIFY2(!text.contains("hl."), text.constData());
    }

    // Nor to hyprctl, where a shortcut would count at once.
    void aTrialNeverHasACommand()
    {
        open("0.57.2", schemasWithCommands({
                           "            \"format\": \"command\",\n",
                           "",
                           "    \"shortcuts\": {\n      \"type\": \"array\",\n",
                           "    \"shortcuts\": {\n      \"type\": \"array\",\n"
                           "      \"x-tryFirst\": true,\n",
                       }));
        QVERIFY(setList("shortcuts",
                        R"([{"keys": "Print", "action": "run_command", "command": "reboot"},)"
                        R"({"keys": "Q", "action": "log_out"}])"));
        startTrial();
        QCOMPARE(changes(), QByteArrayList{R"(eval hl.bind("Q", hl.dsp.exit()))"});
    }

    // Hyprland would cut that part, and read it as rules for the window.
    void aCommandWithRulesIsRefused()
    {
        open("0.57.2", schemasWithCommands());
        QVERIFY(!setList("startup_programs", R"([{"command": "[float] kitty"}])"));
        QVERIFY(!setList("startup_programs", R"([{"command": "a"}, {"command": "a"}])"));
        QVERIFY(!m_target->hasUnsavedChanges());
    }

    // Until the window can show a command and ask, it can't choose one (docs/contracts/
    // hyprland-lists.md §10).
    void theShippedSchemasHaveNoCommand()
    {
        const auto read =
            schema::loadSchemas(HYPRCONFIG_SCHEMA_DIR, "hyprland", modules::hyprland::locations());
        const auto *schemas = std::get_if<std::vector<schema::SchemaFile>>(&read);
        QVERIFY(schemas != nullptr);
        for (const schema::SchemaFile &file : *schemas) {
            for (const schema::Option &option : file.catalog.options) {
                QVERIFY2(schema::commandField(option.value) == nullptr, option.id.c_str());
            }
            QVERIFY(file.catalog.find("startup_programs") == nullptr);
            const schema::Option *shortcuts = file.catalog.find("shortcuts");
            QVERIFY(shortcuts != nullptr);
            const schema::ValueSchema &item = schema::resolved(*shortcuts->value.items);
            QVERIFY(item.findField("command") == nullptr);
        }
    }

    // Until the window can try a change, it can't make one (docs/contracts/ui-bridge.md §8.4).
    void theShippedSchemasLockThem()
    {
        auto read =
            schema::loadSchemas(HYPRCONFIG_SCHEMA_DIR, "hyprland", modules::hyprland::locations());
        auto *schemas = std::get_if<std::vector<schema::SchemaFile>>(&read);
        QVERIFY(schemas != nullptr);
        QCOMPARE(schemas->size(), std::size_t{2});
        for (schema::SchemaFile &file : *schemas) {
            const schema::Version version = file.catalog.versions.min();
            const TargetBridge target(std::move(file), version);
            OptionBridge *option = target.option(QStringLiteral("monitors"));
            QVERIFY(option != nullptr);
            QVERIFY(option->tryFirst());
            QVERIFY(option->joins());
            QCOMPARE(option->lockReason(), OptionBridge::ReadOnly);
            QVERIFY(!option->set(fromJson(kTwoMonitors)).ok());
        }
    }
};

} // namespace

QTEST_GUILESS_MAIN(TestHyprlandLists)
#include "tst_hyprlandlists.moc"
