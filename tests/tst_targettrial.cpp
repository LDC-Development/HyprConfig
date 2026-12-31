// Tests for trying a change before it is saved (core/bridge/targettrial.cpp,
// docs/contracts/ui-bridge.md §8.4), and for an option in a location that joins on the bridge
// (§6.9). The target and its module are made up. That of Hyprland has its own test
// (tst_hyprlandlists.cpp).
//
// Every test works in a new temporary folder, which is also HOME.

#include "core/bridge/issuebridge.h"
#include "core/bridge/offersbridge.h"
#include "core/bridge/operationbridge.h"
#include "core/bridge/optionbridge.h"
#include "core/bridge/targetbridge.h"
#include "core/issue.h"
#include "core/json.h"
#include "core/module.h"
#include "core/schemabindings.h"
#include "core/schemaloader.h"
#include "core/versiondetect.h"
#include "fakemodule.h"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <QCoreApplication>
#include <QFile>
#include <QList>
#include <QRegularExpression>
#include <QSignalSpy>
#include <QString>
#include <QTemporaryDir>
#include <QtEnvironmentVariables>
#include <QTest>
#include <QVariant>
#include <QVariantList>
#include <QVariantMap>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

using namespace hyprconfig;
using namespace hyprconfig::bridge;
using namespace std::chrono_literals;
using core::IssueCode;
using core::ReloadResult;
namespace fs = std::filesystem;
using Codes = std::vector<IssueCode>;
using Lines = std::vector<std::string>;

namespace {

constexpr std::string_view kSchema = R"j({
  "hyprconfigSchema": 1,
  "target": "test_shell",
  "title": "Test",
  "versions": { "min": "1.0.0", "max": "2.0.0" },
  "groups": [ { "id": "all", "title": "All", "sections": [ { "id": "main", "options": [
    "screens", "gap"
  ] } ] } ],
  "options": {
    "screens": {
      "type": "array", "default": [], "maxItems": 4, "title": "Screens",
      "x-uniqueBy": ["name"], "x-itemKey": "name", "x-tryFirst": true,
      "items": {
        "type": "object", "required": ["name"], "x-order": ["name", "on", "size"],
        "properties": {
          "name": { "type": "string", "format": "monitor", "title": "Name" },
          "on": { "type": "boolean", "default": true, "title": "On" },
          "size": {
            "type": "integer", "minimum": 1, "maximum": 9, "title": "Size",
            "x-when": { "field": "on", "equals": true }
          }
        }
      }
    },
    "gap": { "type": "integer", "default": 1, "maximum": 9, "title": "Gap" }
  },
  "storage": {
    "bindings": {
      "screens": { "global": { "location": "calls", "path": ["calls", "screens"] } },
      "gap": { "global": { "location": "own", "path": ["gap"] } }
    }
  }
})j";

const core::schema::Locations &testLocations()
{
    static const auto locations = core::schema::makeLocations({
        {.id = "own", .format = core::schema::FileFormat::Lua, .pathRoot = "own"},
        {
            .id = "calls",
            .format = core::schema::FileFormat::Lua,
            .pathRoot = "own",
            .joins = true,
        },
    });
    if (!locations.has_value()) {
        qFatal("the test's locations are not valid");
    }
    return *locations;
}

std::vector<core::schema::SchemaFile> testSchemas()
{
    auto read = core::schema::parseSchemaFile(kSchema, "test_shell", testLocations());
    auto *file = std::get_if<core::schema::SchemaFile>(&read);
    if (file == nullptr) {
        qFatal("the test's schema is not valid");
    }
    std::vector<core::schema::SchemaFile> files;
    files.push_back(std::move(*file));
    return files;
}

Codes codesOf(const QList<IssueValue> &issues)
{
    Codes codes;
    for (const IssueValue &issue : issues) {
        codes.push_back(static_cast<IssueCode>(issue.code));
    }
    return codes;
}

Codes codesOf(const EditResultValue &result)
{
    return codesOf(result.issues);
}

QVariantMap screen(const char *name, int size)
{
    return {{QStringLiteral("name"), QString::fromLatin1(name)}, {QStringLiteral("size"), size}};
}

class TestTargetTrial : public QObject
{
    Q_OBJECT

    struct Ended
    {
        bool kept = false;
        QList<IssueValue> issues;
    };

    std::unique_ptr<QTemporaryDir> m_folder;
    fs::path m_own;
    fs::path m_state;
    std::unique_ptr<FakeModule> m_module;
    std::unique_ptr<TargetBridge> m_target;
    std::vector<Ended> m_ended;
    std::vector<OperationResultValue> m_results;

    void make(bool outside = false)
    {
        const core::LocationFile file{
            .path = m_own,
            .fileName = {},
            .owner = core::FileOwner::HyprConfig,
        };
        m_target.reset();
        m_module = std::make_unique<FakeModule>(core::ModuleInfo{
            .id = "test_shell",
            .name = "Test",
            .versionCheck = {},
            .locations = testLocations(),
            .files = {file, file},
            .hasOutsideConfig = outside,
        });
        m_target =
            std::make_unique<TargetBridge>(QStringLiteral("test_shell"), QStringLiteral("Test"));
        m_target->setHasOutsideConfig(outside);
        m_ended.clear();
        m_results.clear();
        connect(m_target.get(), &TargetBridge::tryEnded, this,
                [this](bool kept, const QList<IssueValue> &issues) {
                    m_ended.push_back({.kept = kept, .issues = issues});
                });
        connect(m_target.get(), &TargetBridge::operationFinished, this,
                [this](const OperationResultValue &result) { m_results.push_back(result); });
    }

    void open(bool outside = false, core::schema::Version version = {.major = 1, .minor = 5})
    {
        make(outside);
        m_target->setDetected(
            {
                .failure = core::version::Failure::None,
                .version = version,
                .reported = "1.5.0",
                .distributor = {},
            },
            testSchemas());
        m_target->openFiles(*m_module, m_state);
        QCOMPARE(m_target->status(), TargetBridge::Ready);
    }

    [[nodiscard]] OptionBridge *option(const char *id) const
    {
        return m_target->option(QString::fromLatin1(id));
    }

    [[nodiscard]] bool setScreens(const QVariantList &screens) const
    {
        return option("screens")->set(screens).ok();
    }

    // Starts a trial, and has the module say that the target uses the values.
    void startTrial()
    {
        const std::size_t before = m_module->trials.size();
        QVERIFY(m_target->tryChanges().ok());
        QCoreApplication::processEvents();
        QCOMPARE(m_module->trials.size(), before + 1);
        answerTrial(true);
        QVERIFY(m_target->trySecondsLeft() > 0);
    }

    void answerTrial(bool ok)
    {
        emit m_module->tried(m_module->trials.back().number, ok);
        QCoreApplication::processEvents();
    }

    // Answers the last question: what the target has of `screens`, or null when it can't tell.
    void answerOutside(const char *screens)
    {
        using Value = core::OutsideAnswer::Value;
        core::OutsideAnswer answer;
        answer.number = m_module->questions.back().number;
        answer.known = true;
        answer.values.resize(2);
        if (screens != nullptr) {
            auto parsed = core::json::parse(screens, core::json::schemaFileLimits);
            answer.values[0] = {
                .state = Value::State::Listed,
                .value = std::make_shared<const core::json::Value>(
                    std::move(std::get<core::json::Value>(parsed))),
            };
            answer.globalShortcuts.push_back({.name = "app:it", .description = "Does it"});
            answer.globalShortcuts.push_back({.name = "no name", .description = ""});
            using Kind = core::InputDevice::Kind;
            answer.inputDevices = {
                {.name = "a", .kind = Kind::Mouse},
                {.name = "b", .kind = Kind::Touchpad},
                {.name = "c", .kind = Kind::Keyboard},
            };
        }
        emit m_module->outsideAnswered(answer);
        QCoreApplication::processEvents();
    }

    void answerEnd(bool ok)
    {
        emit m_module->trialEnded(m_module->endedTrials.back(), ok);
        QCoreApplication::processEvents();
    }

    // Lets a save write, and answers it.
    void finishSave()
    {
        QCoreApplication::processEvents();
        QVERIFY(!m_module->reports.empty());
        m_module->answer(m_module->reports.back().number);
        QCoreApplication::processEvents();
        QVERIFY(!m_target->busy());
    }

    // The user kept a change, and the save of it asks something first: the file was changed.
    void keepWithoutSaving()
    {
        open();
        fs::create_directories(m_own.parent_path());
        QFile file(m_own);
        QVERIFY(file.open(QIODevice::WriteOnly));
        QVERIFY(file.write("-- by hand\n") > 0);
        file.close();
        QVERIFY(setScreens({screen("DP-1", 3)}));
        startTrial();
        QVERIFY(m_target->keepTried().ok());
        QCoreApplication::processEvents();
        QCOMPARE(m_results.size(), std::size_t{1});
        QCOMPARE(m_results.back().outcome, Operations::NeedsConfirmation);
        QVERIFY(!m_target->busy());
        QVERIFY(m_module->endedTrials.empty());
    }

    // Whether a file of the target or of the app is there.
    [[nodiscard]] bool wroteSomething() const { return fs::exists(m_own) || fs::exists(m_state); }

  private slots:
    void init()
    {
        QTest::failOnWarning(QRegularExpression(QStringLiteral(".")));
        m_folder = std::make_unique<QTemporaryDir>();
        QVERIFY(m_folder->isValid());
        const fs::path root = m_folder->path().toStdString();
        qputenv("HOME", root.c_str());
        m_own = root / "config" / "hypr" / "hyprconfig.lua";
        m_state = root / "state";
    }

    void cleanup() { m_target.reset(); }

    void whatTheOptionSays()
    {
        open();
        QVERIFY(option("screens")->tryFirst());
        QVERIFY(option("screens")->joins());
        QVERIFY(!option("gap")->tryFirst());
        QVERIFY(!option("gap")->joins());
        QVERIFY(!m_target->trying());
        QCOMPARE(m_target->trySecondsLeft(), 0);
    }

    // Nobody can ask whether it is set outside, so it is never unknown (§6.9).
    void joiningIsNeverSetOutside()
    {
        open(true);
        const auto check = [this] {
            QCOMPARE(option("screens")->outside(), OptionBridge::NotSetOutside);
            QVERIFY(!option("screens")->outsideValue().isValid());
        };
        check();
        QCOMPARE(option("screens")->effectiveSource(), OptionBridge::FromDefault);
        QCOMPARE(option("gap")->outside(), OptionBridge::OutsideUnknown);
        const auto &asked = m_module->questions.back().options;
        QCOMPARE(asked.size(), std::size_t{2});
        QVERIFY(asked[0].joins);
        QVERIFY(!asked[1].joins);

        using Value = core::OutsideAnswer::Value;
        core::OutsideAnswer answer;
        answer.number = m_module->questions.back().number;
        answer.known = true;
        // Also when a module says something else, by mistake.
        const auto list = std::make_shared<const core::json::Value>(
            core::json::Value::fromItems(std::vector<core::json::Value>()));
        answer.values.push_back({.state = Value::State::Set, .value = list});
        answer.values.push_back({.state = Value::State::NotSet, .value = nullptr});
        emit m_module->outsideAnswered(answer);
        QCoreApplication::processEvents();
        check();
        QCOMPARE(option("screens")->effectiveSource(), OptionBridge::FromDefault);
        QCOMPARE(option("gap")->outside(), OptionBridge::NotSetOutside);
        QVERIFY(!option("screens")->itemsOutsideKnown());
    }

    // What the target lists, without what comes from HyprConfig's file (§6.9).
    void itemsThatAreSetElsewhere()
    {
        open(true);
        const OptionBridge *screens = option("screens");
        const QSignalSpy items(screens, &OptionBridge::itemsOutsideChanged);
        const QSignalSpy offers(m_target.get(), &TargetBridge::globalShortcutsChanged);
        const QSignalSpy devices(m_target.get(), &TargetBridge::inputDevicesChanged);
        QVERIFY(!screens->itemsOutsideKnown());
        QVERIFY(screens->itemsOutside().isEmpty());

        answerOutside(R"([{"name": "DP-9", "size": 4, "other": 1}])");
        QVERIFY(screens->itemsOutsideKnown());
        QCOMPARE(screens->itemsOutside(), QVariantList{screen("DP-9", 4)});
        QVERIFY(!screens->outsideValue().isValid());
        QCOMPARE(items.count(), 1);
        QCOMPARE(offers.count(), 1);
        const QList<GlobalShortcutValue> offered = {
            {.name = QStringLiteral("app:it"), .description = QStringLiteral("Does it")},
        };
        QCOMPARE(m_target->globalShortcuts(), offered);
        QCOMPARE(devices.count(), 1);
        const QList<InputDeviceValue> connected = {
            {.name = QStringLiteral("a"), .kind = QStringLiteral("mouse")},
            {.name = QStringLiteral("b"), .kind = QStringLiteral("touchpad")},
            {.name = QStringLiteral("c"), .kind = QStringLiteral("keyboard")},
        };
        QCOMPARE(m_target->inputDevices(), connected);

        // Unsaved changes do not change what is set elsewhere.
        QVERIFY(setScreens({screen("DP-9", 1)}));
        QCOMPARE(items.count(), 1);
        startTrial();
        QVERIFY(m_target->keepTried().ok());
        finishSave();
        answerOutside(R"([{"name": "DP-9", "size": 4}, {"name": "DP-9"}])");
        QCOMPARE(screens->itemsOutside(),
                 (QVariantList{QVariantMap{{QStringLiteral("name"), "DP-9"}}}));

        m_target->askOutsideAgain();
        answerOutside(nullptr);
        QVERIFY(!screens->itemsOutsideKnown());
        QVERIFY(m_target->globalShortcuts().isEmpty());
        QVERIFY(m_target->inputDevices().isEmpty());
        QCOMPARE(items.count(), 3);
    }

    // The target reported errors for HyprConfig's file (§5.1).
    void whatTheTargetRefuses()
    {
        using Refused = core::OutsideAnswer::Refused;
        open(true);
        QVERIFY(setScreens({screen("DP-1", 1), screen("DP-2", 2)}));
        startTrial();
        QVERIFY(m_target->keepTried().ok());
        finishSave();
        QVERIFY(m_target->notices().isEmpty());

        const auto refuse = [this](std::vector<Refused> refused) {
            core::OutsideAnswer answer;
            answer.number = m_module->questions.back().number;
            answer.refused = std::move(refused);
            emit m_module->outsideAnswered(answer);
            QCoreApplication::processEvents();
        };
        refuse({
            {.why = Refused::Why::SetElsewhere, .line = 2},
            {.why = Refused::Why::Other, .line = 1},
            {.why = Refused::Why::Other, .line = 1}, // the same again
            {.why = Refused::Why::SetElsewhere, .line = 40},
        });
        const QList<IssueValue> notices = m_target->notices();
        QCOMPARE(codesOf(notices), (Codes{IssueCode::SetElsewhere, IssueCode::RefusedByTarget,
                                          IssueCode::RefusedByTarget}));
        QCOMPARE(notices.at(0).optionId, QStringLiteral("screens"));
        QCOMPARE(notices.at(0).path, QVariantList{1});
        QVERIFY(notices.at(0).message.contains(QStringLiteral("Name: DP-2")));
        QVERIFY(notices.at(1).message.contains(QStringLiteral("Name: DP-1")));
        QVERIFY(notices.at(2).optionId.isEmpty()); // a line that is for no item

        // They stay until the next answer, also after a save.
        QVERIFY(option("gap")->set(3).ok());
        QVERIFY(m_target->save().ok());
        finishSave();
        QCOMPARE(m_target->notices(), notices);
        refuse({});
        QVERIFY(m_target->notices().isEmpty());
    }

    void whatIsRefused()
    {
        make();
        QCOMPARE(codesOf(m_target->tryChanges()), Codes{IssueCode::TargetNotReady});
        open();
        QCOMPARE(codesOf(m_target->tryChanges()), Codes{IssueCode::NothingToTry});
        QCOMPARE(codesOf(m_target->keepTried()), Codes{IssueCode::NothingToTry});
        QCOMPARE(codesOf(m_target->stopTrying()), Codes{IssueCode::NothingToTry});
        QVERIFY(option("gap")->set(3).ok());
        QCOMPARE(codesOf(m_target->tryChanges()), Codes{IssueCode::NothingToTry});
        QVERIFY(m_target->save().ok()); // the others need no trial
        QCOMPARE(codesOf(m_target->tryChanges()), Codes{IssueCode::Busy});
        finishSave();

        QVERIFY(setScreens({screen("DP-1", 3)}));
        QVERIFY(option("gap")->set(4).ok());
        QCOMPARE(codesOf(m_target->save()), Codes{IssueCode::NotTried});
        QVERIFY(!m_target->busy());

        open(false, {.major = 2, .minor = 5});
        QVERIFY(setScreens({screen("DP-1", 3)}));
        QCOMPARE(codesOf(m_target->tryChanges()), Codes{IssueCode::UntestedVersion});
    }

    void aTrialThatIsKept()
    {
        open();
        QVERIFY(setScreens({screen("DP-1", 3), QVariantMap{{QStringLiteral("name"), "DP-2"},
                                                           {QStringLiteral("on"), false},
                                                           {QStringLiteral("size"), 2}}}));
        QVERIFY(option("gap")->set(4).ok());
        const QSignalSpy trying(m_target.get(), &TargetBridge::tryingChanged);
        const QSignalSpy busy(m_target.get(), &TargetBridge::busyChanged);
        const QSignalSpy seconds(m_target.get(), &TargetBridge::trySecondsLeftChanged);
        QVERIFY(m_target->tryChanges().ok());
        QVERIFY(m_target->trying());
        QVERIFY(m_target->busy());
        QCOMPARE(m_target->trySecondsLeft(), 0);
        QCOMPARE(trying.count(), 1);
        QVERIFY(m_module->trials.empty()); // not from inside the call

        QCoreApplication::processEvents();
        QCOMPARE(m_module->trials.size(), std::size_t{1});
        // As the file will have them (schema contract §12, rule 9), and only what is tried.
        QCOMPARE(m_module->trials.back().values,
                 Lines{R"(screens = { { ["name"] = "DP-1", ["on"] = true, ["size"] = 3 }, )"
                       R"({ ["name"] = "DP-2", ["on"] = false } })"});
        QCOMPARE(codesOf(m_target->keepTried()), Codes{IssueCode::Busy}); // nothing to keep yet

        answerTrial(true);
        QCOMPARE(m_target->trySecondsLeft(), 15);
        QCOMPARE(seconds.count(), 1);
        QVERIFY(!wroteSomething());
        // Everything else waits.
        QCOMPARE(codesOf(m_target->tryChanges()), Codes{IssueCode::Busy});
        QCOMPARE(codesOf(m_target->save()), Codes{IssueCode::Busy});
        QCOMPARE(codesOf(m_target->discardChanges()), Codes{IssueCode::Busy});
        QCOMPARE(codesOf(option("gap")->set(5)), Codes{IssueCode::Busy});

        QVERIFY(m_target->keepTried().ok());
        QCOMPARE(m_ended.size(), std::size_t{1});
        QVERIFY(m_ended[0].kept);
        QVERIFY(m_ended[0].issues.isEmpty());
        QVERIFY(!m_target->trying());
        QCOMPARE(m_target->trySecondsLeft(), 0);
        QVERIFY(m_target->busy()); // with the save
        QCOMPARE(busy.count(), 1);
        finishSave();
        QCOMPARE(m_results.size(), std::size_t{1});
        QCOMPARE(m_results[0].operation, Operations::Save);
        QCOMPARE(m_results[0].outcome, Operations::Done);
        QVERIFY(!m_target->hasUnsavedChanges()); // all of them, also `gap`
        QVERIFY(fs::exists(m_own));
        QVERIFY(m_module->endedTrials.empty()); // the reload after the save is enough
        QCOMPARE(m_ended.size(), std::size_t{1});
        QCOMPARE(trying.count(), 2);
    }

    // What the file already has of the other options is no part of a trial.
    void onlyWhatIsTriedIsSent()
    {
        open();
        QVERIFY(option("gap")->set(4).ok());
        QVERIFY(m_target->save().ok());
        finishSave();
        QVERIFY(setScreens({screen("DP-1", 3)}));
        startTrial();
        QCOMPARE(m_module->trials.back().values,
                 Lines{R"(screens = { { ["name"] = "DP-1", ["on"] = true, ["size"] = 3 } })"});
        QVERIFY(m_target->keepTried().ok());
        finishSave();
        QFile file(m_own);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), QByteArray("return 2\n")); // the fake module writes how many
    }

    void aTrialThatIsStopped()
    {
        open();
        QVERIFY(setScreens({screen("DP-1", 3)}));
        startTrial();
        QVERIFY(m_target->stopTrying().ok());
        QCOMPARE(m_module->endedTrials, std::vector{m_module->trials.back().number});
        // The target still uses them, until it says that it does not.
        QVERIFY(m_target->trying());
        QCOMPARE(m_target->trySecondsLeft(), 0);
        QVERIFY(m_target->stopTrying().ok()); // again, which changes nothing
        QCOMPARE(m_module->endedTrials.size(), std::size_t{1});
        QCOMPARE(codesOf(m_target->keepTried()), Codes{IssueCode::Busy});
        QVERIFY(m_ended.empty());

        answerEnd(true);
        QCOMPARE(m_ended.size(), std::size_t{1});
        QVERIFY(!m_ended[0].kept);
        QVERIFY(m_ended[0].issues.isEmpty());
        QVERIFY(!m_target->trying());
        QVERIFY(!m_target->busy());
        // The change is still there, and was not kept.
        QVERIFY(m_target->hasUnsavedChanges());
        QCOMPARE(codesOf(m_target->save()), Codes{IssueCode::NotTried});
        QVERIFY(m_results.empty());
        QVERIFY(!wroteSomething());
        startTrial(); // and it can be tried again
        QCOMPARE(m_module->endedTrials.size(), std::size_t{1});
    }

    void withoutAnAnswerItGoesBack()
    {
        open();
        m_target->setTryTime(20ms);
        QVERIFY(setScreens({screen("DP-1", 3)}));
        startTrial();
        QTRY_COMPARE(m_module->endedTrials.size(), std::size_t{1});
        answerEnd(true);
        QCOMPARE(m_ended.size(), std::size_t{1});
        QVERIFY(!m_ended[0].kept);
        QVERIFY(m_ended[0].issues.isEmpty());
        QVERIFY(m_target->hasUnsavedChanges());
        QVERIFY(!wroteSomething());
    }

    void theSecondsThatAreLeft()
    {
        QCOMPARE(TargetBridge::kTryTime, 15s);
        open();
        m_target->setTryTime(1900ms);
        QVERIFY(setScreens({screen("DP-1", 3)}));
        startTrial();
        QCOMPARE(m_target->trySecondsLeft(), 2);
        QTRY_COMPARE(m_target->trySecondsLeft(), 1);
        QVERIFY(m_module->endedTrials.empty());
        QTRY_COMPARE(m_target->trySecondsLeft(), 0);
        QCOMPARE(m_module->endedTrials.size(), std::size_t{1});
    }

    void aTargetThatDoesNotTakeThem()
    {
        open();
        QVERIFY(setScreens({screen("DP-1", 3)}));
        QVERIFY(m_target->tryChanges().ok());
        QCoreApplication::processEvents();
        answerTrial(false);
        // It may have taken some of them.
        QCOMPARE(m_module->endedTrials.size(), std::size_t{1});
        QVERIFY(m_ended.empty());
        answerEnd(true);
        QCOMPARE(m_ended.size(), std::size_t{1});
        QVERIFY(!m_ended[0].kept);
        QCOMPARE(codesOf(m_ended[0].issues), Codes{IssueCode::TryFailed});
        QVERIFY(!m_target->busy());
        const QString message = m_ended[0].issues.constFirst().message;

        // A change that stays in use is another message.
        startTrial();
        QVERIFY(m_target->stopTrying().ok());
        answerEnd(false);
        QCOMPARE(codesOf(m_ended.at(1).issues), Codes{IssueCode::TryFailed});
        QVERIFY(m_ended.at(1).issues.constFirst().message != message);
    }

    void stoppingBeforeTheTargetHasThem()
    {
        open();
        QVERIFY(setScreens({screen("DP-1", 3)}));
        QVERIFY(m_target->tryChanges().ok());
        QVERIFY(m_target->stopTrying().ok());
        QCoreApplication::processEvents();
        QVERIFY(m_module->endedTrials.empty());
        answerTrial(true);
        QCOMPARE(m_module->endedTrials.size(), std::size_t{1});
        QCOMPARE(m_target->trySecondsLeft(), 0);
        answerEnd(true);
        QCOMPARE(m_ended.size(), std::size_t{1});
        QVERIFY(m_ended[0].issues.isEmpty());
        QVERIFY(!m_target->busy());
    }

    // It counts until it changes, so the question of a save does not need another trial.
    void aKeptChangeIsSavedLater()
    {
        keepWithoutSaving();
        QVERIFY(m_target->acceptChangedOwnFile().ok());
        QVERIFY(m_target->save().ok());
        finishSave();
        QCOMPARE(m_results.back().outcome, Operations::Done);
        QVERIFY(m_module->endedTrials.empty());

        // From then on, it is as any other saved value.
        QVERIFY(option("screens")->reset().ok());
        QVERIFY(option("screens")->revert().ok());
        QVERIFY(m_module->endedTrials.empty());
        QVERIFY(!m_target->busy());
        QVERIFY(setScreens({screen("DP-1", 4)}));
        QCOMPARE(codesOf(m_target->save()), Codes{IssueCode::NotTried});
    }

    void droppingAKeptChange()
    {
        keepWithoutSaving();
        QVERIFY(option("gap")->set(2).ok()); // something else is no reason to go back
        QVERIFY(m_module->endedTrials.empty());
        QVERIFY(option("screens")->revert().ok());
        QCOMPARE(m_module->endedTrials.size(), std::size_t{1});
        QVERIFY(m_target->busy());
        QVERIFY(!m_target->trying());
        answerEnd(true);
        QVERIFY(!m_target->busy());
        QVERIFY(m_target->notices().isEmpty());
        QCOMPARE(m_ended.size(), std::size_t{1}); // the trial was over long ago

        keepWithoutSaving();
        QVERIFY(m_target->discardChanges().ok());
        QCOMPARE(m_module->endedTrials.size(), std::size_t{1});
        answerEnd(false);
        QVERIFY(!m_target->busy());
        QCOMPARE(codesOf(m_target->notices()), Codes{IssueCode::TryFailed});
    }

    void changingAKeptChange()
    {
        keepWithoutSaving();
        QVERIFY(setScreens({screen("DP-1", 5)}));
        QVERIFY(m_module->endedTrials.empty());
        QCOMPARE(codesOf(m_target->save()), Codes{IssueCode::NotTried});
        // Back to what was kept.
        QVERIFY(setScreens({screen("DP-1", 3)}));
        QVERIFY(m_target->acceptChangedOwnFile().ok());
        QVERIFY(setScreens({screen("DP-2", 5)}));

        // The target forgets what was kept before it gets something else.
        QVERIFY(m_target->tryChanges().ok());
        QCoreApplication::processEvents();
        QCOMPARE(m_module->endedTrials.size(), std::size_t{1});
        QCOMPARE(m_module->trials.size(), std::size_t{1});
        answerEnd(true);
        QCOMPARE(m_module->trials.size(), std::size_t{2});
        QCOMPARE(m_module->trials.back().values,
                 Lines{R"(screens = { { ["name"] = "DP-2", ["on"] = true, ["size"] = 5 } })"});
        answerTrial(true);
        QVERIFY(m_target->keepTried().ok());
        finishSave();
        QCOMPARE(m_results.back().outcome, Operations::Done);
    }

    // A value that a save would refuse is not sent either.
    void aWrongPartIsNotTried()
    {
        open();
        QVERIFY(setScreens({screen("DP-1", 3)}));
        startTrial();
        QVERIFY(m_target->keepTried().ok());
        finishSave();
        // As from an older version, with other limits.
        const fs::path state = m_state / "values" / "test_shell" / "own.json";
        QFile file(QString::fromStdString(state.string()));
        QVERIFY(file.open(QIODevice::ReadWrite));
        QByteArray content = file.readAll();
        QVERIFY(content.contains("\"size\": 3"));
        content.replace("\"size\": 3", "\"size\": 10");
        QVERIFY(file.resize(0) && file.seek(0));
        QCOMPARE(file.write(content), content.size());
        file.close();

        open();
        QVERIFY(option("screens")->insertAt({}, 1, screen("DP-2", 2)).ok());
        QVERIFY(m_target->tryChanges().ok());
        QCoreApplication::processEvents();
        QVERIFY(m_module->trials.empty());
        QVERIFY(m_module->endedTrials.empty());
        QCOMPARE(m_ended.size(), std::size_t{1});
        QVERIFY(!m_ended[0].kept);
        QCOMPARE(codesOf(m_ended[0].issues), Codes{IssueCode::AboveMaximum});
        QCOMPARE(m_ended[0].issues.constFirst().optionId, QStringLiteral("screens"));
        QVERIFY(!m_target->busy());
    }

    // An item that is gone can't be tried: the values are those that are left.
    void takingTheListAway()
    {
        open();
        QVERIFY(setScreens({screen("DP-1", 3)}));
        startTrial();
        QVERIFY(m_target->keepTried().ok());
        finishSave();
        QVERIFY(option("screens")->reset().ok());
        QCOMPARE(codesOf(m_target->save()), Codes{IssueCode::NotTried});
        startTrial();
        QVERIFY(m_module->trials.back().values.empty());
        QVERIFY(m_target->keepTried().ok());
        finishSave();
        QVERIFY(!option("screens")->isSet());
    }

    // The core asks nothing while a trial runs, and again when it is over (module contract §5.4).
    void theQuestionsWait()
    {
        open(true);
        QCOMPARE(m_module->questions.size(), std::size_t{1});
        QVERIFY(setScreens({screen("DP-1", 3)}));
        startTrial();
        m_target->askOutsideAgain();
        QCOMPARE(m_module->questions.size(), std::size_t{1});
        QVERIFY(m_target->stopTrying().ok());
        QCOMPARE(m_module->questions.size(), std::size_t{1});
        answerEnd(true);
        QCOMPARE(m_module->questions.size(), std::size_t{2});
    }

    // A handler of the last signal can start the next thing.
    void aHandlerThatTriesAgain()
    {
        open();
        QVERIFY(setScreens({screen("DP-1", 3)}));
        startTrial();
        bool again = false;
        connect(m_target.get(), &TargetBridge::tryEnded, this,
                [this, &again](bool kept) { again = !kept && m_target->tryChanges().ok(); });
        QVERIFY(m_target->stopTrying().ok());
        answerEnd(true);
        QVERIFY(again);
        QVERIFY(m_target->trying());
        QTRY_COMPARE(m_module->trials.size(), std::size_t{2});
    }
};

} // namespace

QTEST_GUILESS_MAIN(TestTargetTrial)
#include "tst_targettrial.moc"
