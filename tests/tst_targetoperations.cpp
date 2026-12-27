// Tests for the operations of a target on the bridge (core/bridge/targetoperations.cpp,
// docs/contracts/ui-bridge.md §8, §9.3 and §10): saving, applying, undo, and files that another
// program changes.
//
// Every test works in a new temporary folder, which is also HOME. The target and its module are
// made up. What the store does with the files has its own tests (tst_targetstore.cpp).

#include "core/backupstore.h"
#include "core/bridge/conflictbridge.h"
#include "core/bridge/corebridge.h"
#include "core/bridge/issuebridge.h"
#include "core/bridge/operationbridge.h"
#include "core/bridge/optionbridge.h"
#include "core/bridge/targetbridge.h"
#include "core/confirmedversions.h"
#include "core/filewatch.h"
#include "core/issue.h"
#include "core/json.h"
#include "core/module.h"
#include "core/schemabindings.h"
#include "core/schemaloader.h"
#include "core/schemasyntax.h"
#include "core/targetstore.h"
#include "core/versiondetect.h"
#include "fakemodule.h"
#include "largewrites.h"
#include "watch.h"

#include <chrono>
#include <cstddef>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <QCoreApplication>
#include <QDateTime>
#include <QEvent>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QRegularExpression>
#include <QSignalSpy>
#include <QString>
#include <QStringList>
#include <QTemporaryDir>
#include <QtEnvironmentVariables>
#include <QTest>
#include <QtQml/qqmlextensionplugin.h>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

Q_IMPORT_QML_PLUGIN(HyprConfig_CorePlugin)

using namespace hyprconfig;
using namespace hyprconfig::bridge;
using core::IssueCode;
using core::ReloadResult;
namespace fs = std::filesystem;

namespace {

constexpr std::string_view kSchema = R"j({
  "hyprconfigSchema": 1,
  "target": "test_shell",
  "title": "Test",
  "versions": { "min": "1.0.0", "max": "2.0.0" },
  "groups": [ { "id": "all", "title": "All", "sections": [ { "id": "main", "options": [
    "size", "slow", "slower", "old", "gap", "tint"
  ] } ] } ],
  "options": {
    "size": {
      "type": "integer", "default": 1, "maximum": 9, "title": "Size",
      "x-scopes": ["global", "monitor"]
    },
    "slow": { "type": "boolean", "default": false, "title": "Slow", "x-apply": "restart" },
    "slower": { "type": "boolean", "default": false, "title": "Slower", "x-apply": "restart" },
    "old": { "type": "boolean", "default": false, "title": "Old", "x-apply": "reload" },
    "gap": { "type": "integer", "default": 1, "maximum": 9, "title": "Gap" },
    "tint": { "type": "string", "format": "color", "default": "#000000FF", "title": "Tint" }
  },
  "storage": {
    "bindings": {
      "size": {
        "global": { "location": "main", "path": ["panel", "size"] },
        "monitor": { "location": "main_monitor", "path": ["panel", "size"] }
      },
      "slow": { "global": { "location": "main", "path": ["slow"] } },
      "slower": { "global": { "location": "main", "path": ["slower"] } },
      "old": { "global": { "location": "main", "path": ["old"] } },
      "gap": { "global": { "location": "own", "path": ["gap"] } },
      "tint": { "global": { "location": "own", "path": ["tint"] }, "colorEncoding": "hypr_rgba" }
    }
  }
})j";

const core::schema::Locations &testLocations()
{
    static const auto locations = core::schema::makeLocations({
        {.id = "main", .pathRoot = "main"},
        {
            .id = "main_monitor",
            .scope = core::schema::Scope::Monitor,
            .pathRoot = "main_monitor",
            .monitorsIn = core::schema::MonitorsIn::Files,
        },
        {.id = "own", .format = core::schema::FileFormat::Lua, .pathRoot = "own"},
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

// Its text can be made longer.
class TestModule : public FakeModule
{
  public:
    using FakeModule::FakeModule;

    [[nodiscard]] std::optional<std::string>
    render(const fs::path &path, std::span<const core::StoredValue> values) const override
    {
        return FakeModule::render(path, values).value_or("") + std::string(padding, '\n');
    }

    void apply(const core::SaveReport &report) override
    {
        FakeModule::apply(report);
        if (whenApplied) {
            whenApplied();
        }
    }

    // Answers the last report, and waits until the target has the answer.
    void answerLast(ReloadResult reload, std::vector<IssueCode> notices = {})
    {
        emit applied({
            .number = reports.back().number,
            .reload = reload,
            .needRestart = {},
            .notices = std::move(notices),
        });
        QCoreApplication::processEvents();
    }

    // Answers the last question. `values` has the JSON of each option of the schema, in its order:
    // nullptr when nobody sets it, and "?" when it is unknown.
    void answerOutside(const std::vector<const char *> &values, bool known = true,
                       core::OutsideAnswer::UserConfig userConfig = {})
    {
        using Value = core::OutsideAnswer::Value;
        core::OutsideAnswer answer;
        answer.number = questions.back().number;
        answer.known = known;
        answer.userConfig = userConfig;
        for (const char *text : values) {
            Value value{.state = Value::State::NotSet, .value = {}};
            if (text != nullptr) {
                value.state = Value::State::Unknown;
                auto parsed = core::json::parse(text, core::json::schemaFileLimits);
                if (auto *json = std::get_if<core::json::Value>(&parsed)) {
                    value.state = Value::State::Set;
                    value.value = std::make_shared<const core::json::Value>(std::move(*json));
                }
            }
            answer.values.push_back(std::move(value));
        }
        emit outsideAnswered(answer);
        QCoreApplication::processEvents();
    }

    std::size_t padding = 0;
    std::function<void()> whenApplied;
};

QString contentOf(const fs::path &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll())
                                          : QStringLiteral("<none>");
}

void put(const fs::path &path, const char *text)
{
    fs::create_directories(path.parent_path());
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    QCOMPARE(file.write(text), qstrlen(text));
}

std::vector<IssueCode> codesOf(const QList<IssueValue> &issues)
{
    std::vector<IssueCode> codes;
    codes.reserve(static_cast<std::size_t>(issues.size()));
    for (const IssueValue &issue : issues) {
        codes.push_back(static_cast<IssueCode>(issue.code));
    }
    return codes;
}

using Codes = std::vector<IssueCode>;

class TestTargetOperations : public QObject
{
    Q_OBJECT

    std::unique_ptr<QTemporaryDir> m_folder;
    fs::path m_main;    // the target's file
    fs::path m_monitor; // its file for DP-1
    fs::path m_own;     // the file HyprConfig writes
    fs::path m_state;
    std::unique_ptr<TestModule> m_module;
    std::unique_ptr<core::version::ConfirmedVersions> m_confirmed;
    std::unique_ptr<CoreBridge> m_core;
    TargetBridge *m_target = nullptr;
    std::unique_ptr<QSignalSpy> m_finished;
    std::vector<OperationResultValue> m_results;
    QStringList m_reloaded; // the files of each reloadedFromDisk()

    // A new start of the app, with the files as they are.
    void open(core::schema::Version version = {.major = 1, .minor = 5}, bool outside = false)
    {
        m_core.reset();
        m_module = std::make_unique<TestModule>(core::ModuleInfo{
            .id = "test_shell",
            .name = "Test",
            .versionCheck = {},
            .locations = testLocations(),
            .files =
                {
                    {.path = m_main, .fileName = {}, .owner = core::FileOwner::Target},
                    {
                        .path = m_main.parent_path() / "monitors",
                        .fileName = "shell.json",
                        .owner = core::FileOwner::Target,
                    },
                    {.path = m_own, .fileName = {}, .owner = core::FileOwner::HyprConfig},
                },
            .hasOutsideConfig = outside,
        });
        auto target = std::make_unique<TargetBridge>(QStringLiteral("test_shell"),
                                                     QStringLiteral("Test"), m_confirmed.get());
        m_target = target.get();
        target->setHasOutsideConfig(outside);
        target->setDetected(
            {
                .failure = core::version::Failure::None,
                .version = version,
                .reported = "1.5.0",
                .distributor = {},
            },
            testSchemas());
        // One second later each time, from a time that is easy to read.
        target->openFiles(*m_module, m_state,
                          [this] { return std::chrono::system_clock::time_point(++m_seconds); });
        std::vector<std::unique_ptr<TargetBridge>> targets;
        targets.push_back(std::move(target));
        m_core = std::make_unique<CoreBridge>(std::move(targets));
        m_results.clear();
        m_reloaded.clear();
        connect(m_target, &TargetBridge::operationFinished, this,
                [this](const OperationResultValue &result) { m_results.push_back(result); });
        connect(m_target, &TargetBridge::reloadedFromDisk, this,
                [this](const QStringList &files) { m_reloaded.append(files.join(u',')); });
    }
    std::chrono::seconds m_seconds{0};

    [[nodiscard]] OptionBridge *option(const char *id) const
    {
        return m_target->option(QString::fromLatin1(id));
    }

    // Starts a save and lets it write. The module has the report, but gave no answer.
    void saveAndWrite()
    {
        QVERIFY(m_target->save().ok());
        QCoreApplication::processEvents();
    }

    // A whole save that works.
    void save()
    {
        saveAndWrite();
        m_module->answerLast(ReloadResult::NotNeeded);
        QCOMPARE(m_results.back().outcome, Operations::Done);
        QVERIFY(!m_target->busy());
    }

    // The same, for a target with a config outside HyprConfig.
    void openOutside() { open({.major = 1, .minor = 5}, true); }

    // Long enough for the target to look at the files, when it has nothing to tell.
    static void wait() { QTest::qWait(4 * static_cast<int>(core::FileWatch::kSettleTime.count())); }

    // A conflict of `size`: 5 here, and 4 in the file, which had 3.
    void openWithConflict()
    {
        put(m_main, R"({"panel": {"size": 3}})");
        open();
        QVERIFY(option("size")->set(5).ok());
        put(m_main, R"({"panel": {"size": 4}})");
        saveAndWrite();
        QCOMPARE(m_target->conflicts().size(), 1);
    }

  private slots:
    void init()
    {
        QTest::failOnWarning(QRegularExpression(QStringLiteral(".")));
        m_folder = std::make_unique<QTemporaryDir>();
        QVERIFY(m_folder->isValid());
        const fs::path root = m_folder->path().toStdString();
        qputenv("HOME", root.c_str());
        m_main = root / "config" / "app" / "shell.json";
        m_monitor = root / "config" / "app" / "monitors" / "DP-1" / "shell.json";
        m_own = root / "config" / "hypr" / "hyprconfig.lua";
        m_state = root / "state";
        m_confirmed =
            std::make_unique<core::version::ConfirmedVersions>(m_state / "confirmed.json");
        m_seconds = {};
    }

    void cleanup() { m_core.reset(); }

    // The codes QML sees are the core's.
    void enumsAreThoseOfTheCore()
    {
        using core::BackupReason;
        using core::StoreOutcome;
        const auto same = [](auto ours, auto theirs) {
            return static_cast<int>(ours) == static_cast<int>(theirs);
        };
        QVERIFY(same(Operations::Save, BackupReason::Save));
        QVERIFY(same(Operations::Restore, BackupReason::Restore));
        QVERIFY(same(Operations::Migrate, BackupReason::Migrate));
        QVERIFY(same(BackupBridge::Save, BackupReason::Save));
        QVERIFY(same(BackupBridge::Restore, BackupReason::Restore));
        QVERIFY(same(BackupBridge::Migrate, BackupReason::Migrate));
        QVERIFY(same(Operations::Done, StoreOutcome::Done));
        QVERIFY(same(Operations::NeedsConfirmation, StoreOutcome::NeedsConfirmation));
        QVERIFY(same(Operations::ChangedOnDisk, StoreOutcome::ChangedOnDisk));
        QVERIFY(same(Operations::Failed, StoreOutcome::Failed));
        QVERIFY(same(Operations::ReloadNotNeeded, ReloadResult::NotNeeded));
        QVERIFY(same(Operations::ReloadDone, ReloadResult::Done));
        QVERIFY(same(Operations::ReloadFailed, ReloadResult::Failed));
    }

    // ---- saving --------------------------------------------------------------------------------

    void theFilesAreRead()
    {
        put(m_main, R"({"panel": {"size": 3}, "slow": "yes"})");
        put(m_monitor, R"({"panel": {"size": 4}})");
        open();
        QCOMPARE(m_target->status(), TargetBridge::Ready);
        QCOMPARE(option("size")->savedValue(), QVariant(3));
        QCOMPARE(option("size")->overriddenOn(), QStringList{QStringLiteral("DP-1")});
        QVERIFY(option("slow")->invalid());
        QVERIFY(m_target->backups().isEmpty());
        QVERIFY(!m_target->canUndo());
        QVERIFY(!m_target->busy());
        QCOMPARE(contentOf(m_own), QStringLiteral("<none>"));
    }

    // Each phase of a save, and everything that QML is told in it.
    void aSave()
    {
        put(m_main, R"({"other": 1, "panel": {"size": 3}})");
        open();
        QVERIFY(option("size")->set(5).ok());
        QVERIFY(m_target->setScopeMonitor(QStringLiteral("DP-1")).ok());
        QVERIFY(option("size")->set(6).ok());
        QVERIFY(m_target->setScopeMonitor({}).ok());
        QVERIFY(option("old")->set(true).ok());
        Watch watch(*m_core);

        // It starts, and nothing is written before the call returns.
        QVERIFY(m_target->save().ok());
        QCOMPARE(watch.counts(), (QStringList{QStringLiteral("busyChanged of : 1"),
                                              QStringLiteral("busyChanged of test_shell: 1")}));
        QCOMPARE(watch.check(), QString());
        QVERIFY(m_target->busy());
        QVERIFY(m_core->busy());
        QVERIFY(m_target->hasUnsavedChanges());
        QVERIFY(!fs::exists(m_monitor));

        // Then it writes. The changes are saved, whatever the module says about the reload.
        QCoreApplication::processEvents();
        QCOMPARE(watch.check(), QString());
        QCOMPARE(QJsonDocument::fromJson(contentOf(m_main).toUtf8()),
                 QJsonDocument::fromJson(R"({"other": 1, "panel": {"size": 5}, "old": true})"));
        QCOMPARE(QJsonDocument::fromJson(contentOf(m_monitor).toUtf8()),
                 QJsonDocument::fromJson(R"({"panel": {"size": 6}})"));
        QVERIFY(m_target->busy());
        QVERIFY(!m_target->hasUnsavedChanges());
        QVERIFY(!m_target->canUndo());
        QCOMPARE(option("size")->savedValue(), QVariant(5));
        QCOMPARE(option("size")->overriddenOn(), QStringList{QStringLiteral("DP-1")});
        QCOMPARE(m_target->backups().size(), 1);
        QVERIFY(m_results.empty());
        QCOMPARE(m_module->reports.size(), std::size_t{1});
        QVERIFY(m_module->reports.front().needsReload);
        QCOMPARE(m_module->reports.front().files.size(), std::size_t{2});

        // And it ends with the answer.
        m_module->answerLast(ReloadResult::Done);
        QCOMPARE(watch.check(), QString());
        QVERIFY(!m_target->busy());
        QVERIFY(!m_core->busy());
        QVERIFY(m_target->canUndo());
        QCOMPARE(m_results.size(), std::size_t{1});
        const OperationResultValue &result = m_results.front();
        QCOMPARE(result.operation, Operations::Save);
        QCOMPARE(result.outcome, Operations::Done);
        QCOMPARE(result.reload, Operations::ReloadDone);
        QCOMPARE(result.backupId, m_target->backups().constFirst()->id());
        QVERIFY(result.issues.isEmpty());
        QVERIFY(!result.restartNeeded);
        QVERIFY(m_target->notices().isEmpty());

        // The next start has the same.
        open();
        QCOMPARE(option("size")->savedValue(), QVariant(5));
        QCOMPARE(m_target->backups().size(), 1);
        QVERIFY(m_target->canUndo());
    }

    void aBusyTargetTakesNoChange()
    {
        open();
        QVERIFY(option("size")->set(5).ok());
        saveAndWrite();
        const Codes busy{IssueCode::Busy};
        QCOMPARE(codesOf(m_target->save().issues), busy);
        QCOMPARE(codesOf(m_target->undoLastSave().issues), busy);
        QCOMPARE(codesOf(m_target->discardChanges().issues), busy);
        QCOMPARE(codesOf(m_target->acceptChangedOwnFile().issues), busy);
        QCOMPARE(codesOf(option("size")->set(6).issues), busy);
        QCOMPARE(codesOf(option("size")->reset().issues), busy);
        QCOMPARE(codesOf(option("size")->revert().issues), busy);
        // Looking at another scope changes nothing.
        QVERIFY(m_target->setScopeMonitor(QStringLiteral("DP-1")).ok());
        QVERIFY(m_target->setScopeMonitor({}).ok());
        m_module->answerLast(ReloadResult::NotNeeded);
        QCOMPARE(m_results.size(), std::size_t{1});
        QVERIFY(option("size")->set(6).ok());
    }

    void whatASaveIsRefusedFor()
    {
        open({.major = 2, .minor = 1});
        QCOMPARE(m_target->versionState(), TargetBridge::VersionUntested);
        QCOMPARE(codesOf(m_target->save().issues), Codes{IssueCode::NothingToSave});
        QVERIFY(option("size")->set(5).ok());
        QCOMPARE(codesOf(m_target->save().issues), Codes{IssueCode::UntestedVersion});
        QVERIFY(!m_target->busy());
        QVERIFY(m_target->confirmUntestedVersion().ok());
        save();

        // Without files there is nothing to write to.
        TargetBridge other(std::move(testSchemas().front()), {.major = 1});
        QVERIFY(other.option(QStringLiteral("size"))->set(5).ok());
        const Codes notReady{IssueCode::TargetNotReady};
        QCOMPARE(codesOf(other.save().issues), notReady);
        QCOMPARE(codesOf(other.acceptChangedOwnFile().issues), notReady);
        QVERIFY(other.discardChanges().ok());
        QCOMPARE(codesOf(other.undoLastSave().issues), notReady);
        QCOMPARE(codesOf(other.restoreBackup(QStringLiteral("x")).issues), notReady);
    }

    // The file has it in another form, and that is no change of another program.
    void aValueInAnotherForm()
    {
        open();
        QVERIFY(option("tint")->set(QStringLiteral("#aabbcc")).ok());
        save();
        QVERIFY(!m_target->hasUnsavedChanges());
        QCOMPARE(option("tint")->savedValue(), QVariant(QStringLiteral("#aabbccFF")));
        QVERIFY(option("tint")->set(QStringLiteral("#11223344")).ok());
        save();
        QCOMPARE(option("tint")->savedValue(), QVariant(QStringLiteral("#11223344")));
    }

    void aSecondSaveFromTheSignal()
    {
        open();
        QVERIFY(option("size")->set(5).ok());
        QStringList told;
        connect(m_target, &TargetBridge::busyChanged, this, [this, &told] {
            told.append(m_target->busy() ? QStringLiteral("busy") : QStringLiteral("not busy"));
        });
        connect(m_target, &TargetBridge::operationFinished, this, [this, &told] {
            told.append(QStringLiteral("finished"));
            if (told.count(QStringLiteral("finished")) == 1) {
                QVERIFY(!m_target->busy());
                QVERIFY(option("size")->set(6).ok());
                QVERIFY(m_target->save().ok());
            }
        });
        saveAndWrite();
        m_module->answerLast(ReloadResult::NotNeeded);
        QCoreApplication::processEvents();
        m_module->answerLast(ReloadResult::NotNeeded);
        const QStringList once{
            QStringLiteral("busy"),
            QStringLiteral("not busy"),
            QStringLiteral("finished"),
        };
        QCOMPARE(told, once + once);
        QCOMPARE(option("size")->savedValue(), QVariant(6));
        QCOMPARE(m_target->backups().size(), 2);
    }

    // ---- when another program changes a file ---------------------------------------------------

    void theChangesStayOnTop()
    {
        put(m_main, R"({"panel": {"size": 3}})");
        open();
        QVERIFY(option("size")->set(5).ok());
        put(m_main, R"({"panel": {"size": 3}, "slow": true})");
        Watch watch(*m_core);
        QVERIFY(m_target->save().ok());
        QCOMPARE(watch.check(), QString());
        QCoreApplication::processEvents();
        QCOMPARE(watch.check(), QString());
        QVERIFY(!m_target->busy());
        QCOMPARE(m_results.size(), std::size_t{1});
        QCOMPARE(m_results.back().outcome, Operations::ChangedOnDisk);
        QCOMPARE(codesOf(m_results.back().issues), Codes{IssueCode::ChangedOnDisk});
        QVERIFY(m_results.back().issues.constFirst().message.contains(
            QStringLiteral("~/config/app/shell.json")));
        QVERIFY(m_results.back().backupId.isEmpty());
        QVERIFY(m_module->reports.empty());
        QVERIFY(m_target->backups().isEmpty());
        QCOMPARE(option("slow")->savedValue(), QVariant(true));
        QCOMPARE(option("size")->value(), QVariant(5));
        QVERIFY(option("size")->isModified());

        save();
        QCOMPARE(QJsonDocument::fromJson(contentOf(m_main).toUtf8()),
                 QJsonDocument::fromJson(R"({"panel": {"size": 5}, "slow": true})"));
    }

    // One file changed, and another one can't be read any more. The second is worse.
    void aFileThatBreaksNextToTheOneToSave()
    {
        put(m_main, "{}");
        put(m_monitor, "{}");
        open();
        QVERIFY(option("size")->set(5).ok());
        put(m_main, R"({"slow": true})");
        put(m_monitor, "[");
        saveAndWrite();
        QCOMPARE(m_target->status(), TargetBridge::Failed);
        QCOMPARE(m_results.back().outcome, Operations::Failed);
        QCOMPARE(codesOf(m_results.back().issues), Codes{IssueCode::ParseFailed});
        QCOMPARE(m_results.back().issues, m_target->problems());
        QVERIFY(option("size")->isModified());
    }

    void aConflictStopsTheNextSave()
    {
        put(m_main, R"({"panel": {"size": 3}})");
        open();
        QVERIFY(option("size")->set(5).ok());
        put(m_main, R"({"panel": {"size": 4}})");
        saveAndWrite();
        QCOMPARE(m_results.back().outcome, Operations::ChangedOnDisk);
        QCOMPARE(codesOf(m_target->save().issues), Codes{IssueCode::UnresolvedConflicts});
        QCOMPARE(contentOf(m_main), QStringLiteral(R"({"panel": {"size": 4}})"));
        // Dropping the change is a way out.
        QVERIFY(option("size")->revert().ok());
        QCOMPARE(option("size")->value(), QVariant(4));
        QVERIFY(option("size")->set(5).ok());
        save();
    }

    void aFileThatBreaksDuringTheEdits()
    {
        put(m_main, R"({"panel": {"size": 3}})");
        open();
        QVERIFY(option("size")->set(5).ok());
        save();
        QVERIFY(option("size")->set(6).ok());
        put(m_main, "{");
        Watch watch(*m_core);
        QVERIFY(m_target->save().ok());
        QCOMPARE(watch.check(), QString());
        QCoreApplication::processEvents();
        QCOMPARE(watch.check(), QString());
        QCOMPARE(m_results.back().outcome, Operations::Failed);
        QCOMPARE(codesOf(m_results.back().issues), Codes{IssueCode::ParseFailed});
        QCOMPARE(m_target->status(), TargetBridge::Failed);
        QCOMPARE(m_target->problems(), m_results.back().issues);
        QCOMPARE(m_target->problems().constFirst().message,
                 QStringLiteral("~/config/app/shell.json has a mistake, so it can't be read."));

        // The change stays, and the backups are there. One has to go for the other.
        QCOMPARE(option("size")->value(), QVariant(6));
        QCOMPARE(codesOf(m_target->save().issues), Codes{IssueCode::TargetNotReady});
        QCOMPARE(codesOf(m_target->undoLastSave().issues), Codes{IssueCode::UnsavedChanges});
        QVERIFY(!m_target->canUndo());
        QVERIFY(m_target->discardChanges().ok());
        QVERIFY(m_target->canUndo());
        QVERIFY(m_target->undoLastSave().ok());
        QCoreApplication::processEvents();
        m_module->answerLast(ReloadResult::NotNeeded);
        QCOMPARE(m_results.back().outcome, Operations::Done);
        QCOMPARE(m_target->status(), TargetBridge::Ready);
        QVERIFY(m_target->problems().isEmpty());
        QCOMPARE(option("size")->value(), QVariant(3));

        // The file as it was before the undo is in a backup too.
        QVERIFY(m_target->undoLastSave().ok());
        QCoreApplication::processEvents();
        m_module->answerLast(ReloadResult::NotNeeded);
        QCOMPARE(m_results.back().outcome, Operations::Done);
        QCOMPARE(contentOf(m_main), QStringLiteral("{"));
        QCOMPARE(m_target->status(), TargetBridge::Failed);
        QCOMPARE(codesOf(m_target->problems()), Codes{IssueCode::ParseFailed});
    }

    void aFileThatIsBrokenFromTheStart()
    {
        put(m_monitor, "[]");
        open();
        QCOMPARE(m_target->status(), TargetBridge::Failed);
        QCOMPARE(codesOf(m_target->problems()), Codes{IssueCode::ParseFailed});
        QCOMPARE(codesOf(m_target->save().issues), Codes{IssueCode::TargetNotReady});
        QCOMPARE(codesOf(m_target->undoLastSave().issues), Codes{IssueCode::NoSuchBackup});
        QVERIFY(m_target->pages().isEmpty());
    }

    void aChangedFileOfHyprConfig()
    {
        open();
        QVERIFY(option("gap")->set(2).ok());
        save();
        QCOMPARE(contentOf(m_own), QStringLiteral("return 1\n"));
        put(m_own, "-- mine");
        QVERIFY(option("gap")->set(3).ok());
        saveAndWrite();
        QCOMPARE(m_results.back().outcome, Operations::NeedsConfirmation);
        QCOMPARE(codesOf(m_results.back().issues), Codes{IssueCode::OwnFileChanged});
        QCOMPARE(m_results.back().issues.constFirst().message,
                 QStringLiteral(
                     "~/config/hypr/hyprconfig.lua was changed outside HyprConfig, and saving "
                     "replaces it."));
        QCOMPARE(contentOf(m_own), QStringLiteral("-- mine"));
        QVERIFY(option("gap")->isModified());
        QCOMPARE(m_target->status(), TargetBridge::Ready);

        QVERIFY(m_target->acceptChangedOwnFile().ok());
        save();
        QCOMPARE(contentOf(m_own), QStringLiteral("return 1\n"));
        QCOMPARE(option("gap")->savedValue(), QVariant(3));
    }

    // ---- when something fails ------------------------------------------------------------------

    void aValueThatDoesNotFitTheFile()
    {
        put(m_main, R"({"panel": 5})");
        open();
        QVERIFY(option("size")->set(5).ok());
        saveAndWrite();
        QCOMPARE(m_results.back().outcome, Operations::Failed);
        QCOMPARE(codesOf(m_results.back().issues), Codes{IssueCode::BadPath});
        QCOMPARE(m_results.back().issues.constFirst().optionId, QStringLiteral("size"));
        QCOMPARE(contentOf(m_main), QStringLiteral(R"({"panel": 5})"));
        QVERIFY(option("size")->isModified());
        QCOMPARE(m_target->status(), TargetBridge::Ready);
        QVERIFY(m_target->backups().isEmpty());
    }

    void aBackupThatFails()
    {
        open();
        put(m_state / "backups", "a file in place of the folder");
        QVERIFY(option("size")->set(5).ok());
        saveAndWrite();
        QCOMPARE(m_results.back().outcome, Operations::Failed);
        QCOMPARE(codesOf(m_results.back().issues), Codes{IssueCode::BackupFailed});
        QVERIFY(option("size")->isModified());
        QVERIFY(m_module->reports.empty());
    }

    void aWriteThatFails()
    {
        open();
        QVERIFY(option("size")->set(4).ok());
        save();
        const QString before = contentOf(m_main);
        put(m_own.parent_path(), "a file in place of the folder");
        QVERIFY(option("size")->set(5).ok());
        QVERIFY(option("gap")->set(2).ok());
        const Watch watch(*m_core);
        saveAndWrite();
        QCOMPARE(m_results.back().outcome, Operations::Failed);
        QCOMPARE(codesOf(m_results.back().issues), Codes{IssueCode::WriteFailed});
        QCOMPARE(m_results.back().issues.constFirst().message,
                 QStringLiteral("~/config/hypr/hyprconfig.lua can't be written, so nothing was "
                                "changed."));
        QVERIFY(m_results.back().backupId.isEmpty());
        // It was busy and is not any more: nothing else changed.
        QCOMPARE(watch.counts(), (QStringList{QStringLiteral("busyChanged of : 2"),
                                              QStringLiteral("busyChanged of test_shell: 2")}));
        QCOMPARE(m_target->modifiedOptions().size(), 2);
        QCOMPARE(contentOf(m_main), before);
        QCOMPARE(m_target->backups().size(), 1);
    }

    void filesThatAreHalfWritten()
    {
        put(m_main, "{}");
        open();
        QVERIFY(option("size")->set(5).ok());
        QVERIFY(option("gap")->set(2).ok());
        m_module->padding = std::size_t{128} * 1024;
        {
            const fs::path backups = m_state / "backups" / "test_shell";
            const LargeWrites large(std::size_t{64} * 1024, backups / "19700101T000001.000Z",
                                    backups / "gone");
            saveAndWrite();
        }
        QCOMPARE(m_results.back().outcome, Operations::Failed);
        QCOMPARE(
            m_results.back().issues.constFirst().message,
            QStringLiteral("~/config/hypr/hyprconfig.lua can't be written, and the files written "
                           "before it could not be put back. The newest backup has them all."));
        // What is on screen is what the files have now.
        QCOMPARE(option("size")->savedValue(), QVariant(5));
        QVERIFY(!option("size")->isModified());
        QVERIFY(option("gap")->isModified() || option("gap")->savedValue() == QVariant(2));
    }

    // ---- reload and restart --------------------------------------------------------------------

    void aReloadThatFails()
    {
        open();
        QVERIFY(option("old")->set(true).ok());
        saveAndWrite();
        Watch watch(*m_core);
        m_module->answerLast(ReloadResult::Failed, {IssueCode::OwnFileNotLoaded});
        QCOMPARE(watch.check(), QString());
        QCOMPARE(m_results.back().outcome, Operations::Done);
        QCOMPARE(m_results.back().reload, Operations::ReloadFailed);
        QCOMPARE(codesOf(m_results.back().issues), Codes{IssueCode::ReloadFailed});
        QCOMPARE(codesOf(m_target->notices()),
                 (Codes{IssueCode::ReloadFailed, IssueCode::OwnFileNotLoaded}));
        QCOMPARE(m_target->status(), TargetBridge::Ready);

        // They stay until the next answer. A save that writes nothing has none.
        QVERIFY(option("size")->set(5).ok());
        put(m_main, R"({"slow": true})");
        saveAndWrite();
        QCOMPARE(m_results.back().outcome, Operations::ChangedOnDisk);
        QCOMPARE(m_target->notices().size(), 2);
        save();
        QVERIFY(m_target->notices().isEmpty());
    }

    // ---- what is set outside HyprConfig (§6.8) -------------------------------------------------

    void withoutAnOutsideConfig()
    {
        open();
        QVERIFY(!m_target->hasOutsideConfig());
        QVERIFY(m_target->outsideConfigKnown());
        QVERIFY(m_module->questions.empty());
        QCOMPARE(option("size")->outside(), OptionBridge::NotSetOutside);
        QCOMPARE(option("size")->effectiveSource(), OptionBridge::FromDefault);
        QVERIFY(option("size")->set(5).ok());
        save();
        QVERIFY(m_module->questions.empty());
    }

    void whatIsSetOutside()
    {
        put(m_main, R"({"panel": {"size": 3}})");
        openOutside();
        QVERIFY(m_target->hasOutsideConfig());
        QVERIFY(!m_target->outsideConfigKnown());
        QCOMPARE(m_module->questions.size(), std::size_t{1});
        QStringList asked;
        for (const core::OutsideQuestion::Option &asking : m_module->questions.back().options) {
            QVERIFY(asking.schema != nullptr);
            QVERIFY(!asking.joins);
            asked.append(QString::fromStdString(asking.path.back()));
        }
        QCOMPARE(asked.join(u' '), QStringLiteral("size slow slower old gap tint"));
        QCOMPARE(option("gap")->outside(), OptionBridge::OutsideUnknown);
        QCOMPARE(option("gap")->effectiveSource(), OptionBridge::NotSetHere);
        QVERIFY(!option("gap")->outsideValue().isValid());

        // The limits of the schema hold for these too.
        Watch watch(*m_core);
        m_module->answerOutside({"3", nullptr, "?", "1", "7", "\"#11223344\""});
        QCOMPARE(watch.check(), QString());
        QVERIFY(m_target->outsideConfigKnown());
        QCOMPARE(option("size")->outside(), OptionBridge::OutsideUnknown); // the file sets it
        QCOMPARE(option("size")->effectiveSource(), OptionBridge::FromScope);
        QCOMPARE(option("slow")->outside(), OptionBridge::NotSetOutside);
        QCOMPARE(option("slow")->effectiveSource(), OptionBridge::FromDefault);
        QCOMPARE(option("slower")->effectiveSource(), OptionBridge::NotSetHere);
        QCOMPARE(option("old")->effectiveSource(), OptionBridge::NotSetHere); // 1 is no boolean
        QCOMPARE(option("gap")->outside(), OptionBridge::SetOutside);
        QCOMPARE(option("gap")->outsideValue(), QVariant(7));
        QCOMPARE(option("gap")->effectiveValue(), QVariant(7));
        QCOMPARE(option("gap")->effectiveSource(), OptionBridge::FromOutside);
        QCOMPARE(option("tint")->effectiveSource(), OptionBridge::FromOutside);
        QVERIFY(!m_target->hasUnsavedChanges());
        QVERIFY(m_target->notices().isEmpty());

        // It is still outside while there is a change here.
        QVERIFY(option("gap")->set(5).ok());
        QCOMPARE(option("gap")->effectiveSource(), OptionBridge::FromScope);
        QCOMPARE(option("gap")->outsideValue(), QVariant(7));
        QVERIFY(option("gap")->revert().ok());
        QCOMPARE(option("gap")->effectiveSource(), OptionBridge::FromOutside);
        QCOMPARE(m_module->questions.size(), std::size_t{1});
    }

    void unknownOutside()
    {
        openOutside();
        m_module->answerOutside({nullptr, nullptr, nullptr, nullptr, "7", nullptr});
        QCOMPARE(option("gap")->effectiveSource(), OptionBridge::FromOutside);
        QVERIFY(option("size")->set(5).ok());
        save();
        Watch watch(*m_core);
        m_module->answerOutside({}, false);
        QCOMPARE(watch.check(), QString());
        QVERIFY(!m_target->outsideConfigKnown());
        QCOMPARE(option("gap")->effectiveSource(), OptionBridge::NotSetHere);
        QVERIFY(m_target->notices().isEmpty());
    }

    // After each operation, and never while one runs.
    void asksAgain()
    {
        openOutside();
        const core::OutsideQuestion first = m_module->questions.back();
        QVERIFY(option("size")->set(5).ok());
        QVERIFY(m_target->save().ok());
        // The answer of before the save comes too late.
        m_module->answerOutside({nullptr, nullptr, nullptr, nullptr, "7", nullptr});
        QVERIFY(m_target->busy());
        QVERIFY(!m_target->outsideConfigKnown());
        QCOMPARE(m_module->questions.size(), std::size_t{1});
        m_module->answerLast(ReloadResult::Done);
        QCOMPARE(m_module->questions.size(), std::size_t{2});
        QVERIFY(m_module->questions.back().number != first.number);
        m_module->answerOutside({"5", nullptr, nullptr, nullptr, "6", nullptr});
        QCOMPARE(option("gap")->outsideValue(), QVariant(6));

        QVERIFY(m_target->undoLastSave().ok());
        QCoreApplication::processEvents();
        m_module->answerLast(ReloadResult::Done);
        QCOMPARE(m_module->questions.size(), std::size_t{3});
    }

    // Something that hears of the end of a save can start the next one at once.
    void asksOnlyAfterTheLastOperation()
    {
        openOutside();
        QVERIFY(option("size")->set(5).ok());
        connect(m_target, &TargetBridge::operationFinished, this, [this] {
            if (m_results.size() == 1) {
                QVERIFY(option("size")->set(6).ok());
                QVERIFY(m_target->save().ok());
            }
        });
        saveAndWrite();
        m_module->answerLast(ReloadResult::Done);
        QCOMPARE(m_results.size(), std::size_t{1});
        QVERIFY(m_target->busy());
        QCOMPARE(m_module->questions.size(), std::size_t{1});
        QTRY_COMPARE(m_module->reports.size(), std::size_t{2});
        m_module->answerLast(ReloadResult::Done);
        QCOMPARE(m_results.size(), std::size_t{2});
        QVERIFY(!m_target->busy());
        QCOMPARE(m_module->questions.size(), std::size_t{2});
    }

    // The user can change their own files in another window.
    void asksWhenTheUserComesBack()
    {
        const int longer = 2 * static_cast<int>(CoreBridge::kComeBackTime.count());
        openOutside();
        m_module->answerOutside({nullptr, nullptr, nullptr, nullptr, "7", nullptr});
        m_core->setWindowActive(true); // the window opens
        QTest::qWait(longer);
        QCOMPARE(m_module->questions.size(), std::size_t{1});
        m_core->setWindowActive(false);
        QTest::qWait(longer);
        QCOMPARE(m_module->questions.size(), std::size_t{1});
        m_core->setWindowActive(true);
        QTRY_COMPARE(m_module->questions.size(), std::size_t{2});
        // Until the answer comes, nothing changes.
        QVERIFY(m_target->outsideConfigKnown());
        QCOMPARE(option("gap")->outsideValue(), QVariant(7));
        m_module->answerOutside({nullptr, nullptr, nullptr, nullptr, "8", nullptr});
        QCOMPARE(option("gap")->outsideValue(), QVariant(8));

        // The focus can follow the pointer, and that one just passes by.
        for (int i = 0; i < 5; ++i) {
            m_core->setWindowActive(false);
            m_core->setWindowActive(true);
        }
        m_core->setWindowActive(false);
        QTest::qWait(longer);
        QCOMPARE(m_module->questions.size(), std::size_t{2});

        // A save asks at its end.
        QVERIFY(option("size")->set(5).ok());
        saveAndWrite();
        m_core->setWindowActive(true);
        QTest::qWait(longer);
        QCOMPARE(m_module->questions.size(), std::size_t{2});
        m_module->answerLast(ReloadResult::Done);
        QCOMPARE(m_module->questions.size(), std::size_t{3});
    }

    // Nothing is asked while a file is broken.
    void asksOnceTheFileIsRepaired()
    {
        put(m_main, "{");
        openOutside();
        QCOMPARE(m_target->status(), TargetBridge::Failed);
        QVERIFY(m_module->questions.empty());
        put(m_main, "{}");
        QTRY_COMPARE(m_target->status(), TargetBridge::Ready);
        QCOMPARE(m_module->questions.size(), std::size_t{1});
    }

    // Hyprland still has what it had before the save.
    void outsideAfterAReloadThatFails()
    {
        openOutside();
        m_module->answerOutside({nullptr, nullptr, nullptr, nullptr, "7", nullptr});
        QVERIFY(option("size")->set(5).ok());
        saveAndWrite();
        m_module->answerLast(ReloadResult::Failed);
        QCOMPARE(m_module->questions.size(), std::size_t{1});
        QVERIFY(!m_target->outsideConfigKnown());
        QCOMPARE(option("gap")->effectiveSource(), OptionBridge::NotSetHere);
        QCOMPARE(codesOf(m_target->notices()), Codes{IssueCode::ReloadFailed});

        QVERIFY(option("size")->set(6).ok());
        save();
        QCOMPARE(m_module->questions.size(), std::size_t{2});
    }

    void theOwnFileIsNotLoaded()
    {
        using UserConfig = core::OutsideAnswer::UserConfig;
        const std::vector<const char *> none(6, nullptr);
        openOutside();
        m_module->answerOutside(none);
        QVERIFY(m_target->notices().isEmpty()); // nothing is saved

        QVERIFY(option("size")->set(5).ok());
        QVERIFY(option("gap")->set(5).ok());
        save();
        QVERIFY(m_target->notices().isEmpty());
        Watch watch(*m_core);
        m_module->answerOutside(none);
        QCOMPARE(watch.check(), QString());
        QCOMPARE(codesOf(m_target->notices()), Codes{IssueCode::OwnFileNotLoaded});
        const QString own = m_target->notices().constFirst().message;
        QVERIFY(own.contains(QStringLiteral("hyprland.lua: require(\"hyprconfig\")")));
        QVERIFY(!own.contains(QStringLiteral("hypr-user")));

        // It stays until the next answer, and does not count as a problem of the save.
        QVERIFY(option("size")->set(6).ok());
        save();
        QCOMPARE(codesOf(m_target->notices()), Codes{IssueCode::OwnFileNotLoaded});
        QVERIFY(m_results.back().issues.isEmpty());
        m_module->answerOutside(none, true, UserConfig::CaelestiaDotfiles);
        QCOMPARE(m_target->notices().size(), 1);
        const QString dotfiles = m_target->notices().constFirst().message;
        for (const char *part : {"hypr-user.lua", "require(\"hyprconfig\")", "hypr-vars.lua"}) {
            QVERIFY2(dotfiles.contains(QString::fromLatin1(part)), part);
        }

        // One that Hyprland has is enough: the file is loaded.
        QVERIFY(option("size")->set(7).ok());
        save();
        m_module->answerOutside({nullptr, nullptr, nullptr, nullptr, "5", nullptr});
        QVERIFY(m_target->notices().isEmpty());

        QVERIFY(option("size")->set(8).ok());
        save();
        m_module->answerOutside({"?", nullptr, nullptr, nullptr, "?", nullptr});
        QVERIFY(m_target->notices().isEmpty());
    }

    // The user adds the line, and comes back.
    void theNoticeGoesAwayByItself()
    {
        const std::vector<const char *> none(6, nullptr);
        openOutside();
        QVERIFY(option("gap")->set(5).ok());
        save();
        m_module->answerOutside(none);
        QCOMPARE(codesOf(m_target->notices()), Codes{IssueCode::OwnFileNotLoaded});
        m_core->setWindowActive(false);
        m_core->setWindowActive(true);
        QTRY_COMPARE(m_module->questions.size(), std::size_t{3});
        QCOMPARE(codesOf(m_target->notices()), Codes{IssueCode::OwnFileNotLoaded});
        m_module->answerOutside({nullptr, nullptr, nullptr, nullptr, "5", nullptr});
        QVERIFY(m_target->notices().isEmpty());
    }

    // One that the installed version does not take stays out of the file that Hyprland loads.
    void aValueThatIsNotInTheFile()
    {
        put(m_main, R"({"panel": {"size": 100}, "slow": true})");
        openOutside();
        QVERIFY(option("size")->invalid());
        m_module->answerOutside({nullptr, "true", nullptr, nullptr, "7", nullptr});
        QVERIFY(m_target->notices().isEmpty());
        // Nobody can tell for how long, so it is unknown like any other that is saved.
        QCOMPARE(option("size")->outside(), OptionBridge::OutsideUnknown);
        put(m_main, R"({"panel": {"size": 100}})");
        QTRY_COMPARE(m_reloaded.size(), 1);
        m_core->setWindowActive(false);
        m_core->setWindowActive(true);
        QTRY_COMPARE(m_module->questions.size(), std::size_t{2});
        m_module->answerOutside(std::vector<const char *>(6, nullptr));
        QVERIFY(m_target->notices().isEmpty());
        QCOMPARE(option("size")->outside(), OptionBridge::OutsideUnknown);
    }

    // The answer is about the files of before, or about those of now. Nobody can tell which.
    void filesThatChangeWhileItAsks()
    {
        put(m_main, R"({"panel": {"size": 3}})");
        openOutside();
        put(m_main, R"({"old": true})");
        QTRY_COMPARE(m_reloaded.size(), 1);
        QCOMPARE(option("size")->savedValue(), QVariant());
        QCOMPARE(option("old")->savedValue(), QVariant(true));
        m_module->answerOutside({"3", nullptr, nullptr, nullptr, "7", nullptr});
        QCOMPARE(option("size")->outside(), OptionBridge::OutsideUnknown);
        QCOMPARE(option("old")->outside(), OptionBridge::OutsideUnknown);
        QCOMPARE(option("gap")->outside(), OptionBridge::SetOutside);
        QVERIFY(m_target->notices().isEmpty());

        // One that they do not set any more says nothing about the file, set or not.
        m_target->askOutsideAgain();
        put(m_main, "{}");
        QTRY_COMPARE(m_reloaded.size(), 2);
        m_module->answerOutside({nullptr, nullptr, nullptr, nullptr, "7", nullptr});
        QVERIFY(m_target->notices().isEmpty());

        // What is known stays when the files change later, but for what they set now.
        put(m_main, R"({"slow": true})");
        QTRY_COMPARE(m_reloaded.size(), 3);
        QCOMPARE(option("slow")->outside(), OptionBridge::OutsideUnknown);
        QCOMPARE(option("old")->outside(), OptionBridge::OutsideUnknown);
        QCOMPARE(option("slower")->outside(), OptionBridge::NotSetOutside);
        QCOMPARE(option("gap")->outside(), OptionBridge::SetOutside);
        QCOMPARE(m_module->questions.size(), std::size_t{2});
    }

    void optionsThatNeedARestart()
    {
        open();
        QVERIFY(!m_target->restartNeeded());
        QVERIFY(option("slower")->set(true).ok());
        QVERIFY(option("size")->set(5).ok());
        save();
        QVERIFY(m_results.back().restartNeeded);
        QVERIFY(m_target->restartNeeded());
        QCOMPARE(m_target->restartOptions(), QList<OptionBridge *>{option("slower")});

        // The option waits already.
        QVERIFY(option("slower")->set(false).ok());
        save();
        QVERIFY(!m_results.back().restartNeeded);
        QCOMPARE(m_target->restartOptions(), QList<OptionBridge *>{option("slower")});

        // An undo can add one too.
        Watch watch(*m_core);
        QVERIFY(option("slow")->set(true).ok());
        QCOMPARE(watch.check(), QString());
        save();
        QCOMPARE(m_target->restartOptions(),
                 (QList<OptionBridge *>{option("slower"), option("slow")}));
        QVERIFY(m_results.back().restartNeeded);
    }

    // ---- files that another program changes -----------------------------------------------------

    void aChangedFileIsShown()
    {
        put(m_main, R"({"panel": {"size": 3}})");
        open();
        QVERIFY(option("gap")->set(2).ok()); // in another file
        Watch watch(*m_core);
        connect(m_target, &TargetBridge::reloadedFromDisk, this,
                [&watch] { QCOMPARE(watch.counts().size(), 4); });
        put(m_main, R"({"panel": {"size": 4}})");
        put(m_monitor, R"({"panel": {"size": 6}})");
        QTRY_COMPARE(m_reloaded.size(), 1);
        QCOMPARE(m_reloaded.front(),
                 QStringLiteral("~/config/app/shell.json,~/config/app/monitors/DP-1/shell.json"));
        QCOMPARE(option("size")->value(), QVariant(4));
        QCOMPARE(option("size")->overriddenOn(), QStringList{QStringLiteral("DP-1")});
        QVERIFY(option("gap")->isModified());
        QVERIFY(!m_target->changedOnDisk());
        QCOMPARE(watch.check(), QString());
        QVERIFY(m_results.empty());

        // The same bytes again are no change.
        put(m_main, R"({"panel": {"size": 4}})");
        wait();
        QCOMPARE(m_reloaded.size(), 1);
        QCOMPARE(watch.check(), QString());
    }

    void aChangedFileWithUnsavedChangesWaits()
    {
        put(m_main, R"({"panel": {"size": 3}, "old": false})");
        open();
        QVERIFY(option("size")->set(5).ok());
        Watch watch(*m_core);
        put(m_main, R"({"panel": {"size": 3}, "old": true})");
        QTRY_VERIFY(m_target->changedOnDisk());
        QCOMPARE(watch.check(), QString());
        QCOMPARE(option("old")->value(), QVariant(false));
        QCOMPARE(option("size")->value(), QVariant(5));
        QVERIFY(m_reloaded.isEmpty());

        // Only the other program changed `old`, so there is nothing to choose.
        QVERIFY(m_target->save().ok());
        QCOMPARE(watch.check(), QString());
        QCoreApplication::processEvents();
        QCOMPARE(m_results.back().outcome, Operations::ChangedOnDisk);
        QVERIFY(!m_target->changedOnDisk());
        QVERIFY(m_target->conflicts().isEmpty());
        QCOMPARE(option("old")->value(), QVariant(true));
        QCOMPARE(option("size")->value(), QVariant(5));
        QCOMPARE(watch.check(), QString());
        save();
        QCOMPARE(QJsonDocument::fromJson(contentOf(m_main).toUtf8()),
                 QJsonDocument::fromJson(R"({"panel": {"size": 5}, "old": true})"));
        wait();
        QVERIFY(m_reloaded.isEmpty()); // the save's own writing is no change
    }

    void aFileThatWaitsIsReadOnceNothingIsUnsaved_data()
    {
        QTest::addColumn<bool>("discard");
        QTest::newRow("discard") << true;
        QTest::newRow("revert") << false;
    }

    void aFileThatWaitsIsReadOnceNothingIsUnsaved()
    {
        QFETCH(const bool, discard);
        put(m_main, R"({"panel": {"size": 3}})");
        open();
        QVERIFY(option("size")->set(5).ok());
        put(m_main, R"({"panel": {"size": 4}})");
        QTRY_VERIFY(m_target->changedOnDisk());
        QVERIFY((discard ? m_target->discardChanges() : option("size")->revert()).ok());
        QCOMPARE(option("size")->value(), QVariant(3));
        QTRY_VERIFY(!m_target->changedOnDisk());
        QCOMPARE(option("size")->value(), QVariant(4));
        QCOMPARE(m_reloaded, QStringList{QStringLiteral("~/config/app/shell.json")});
    }

    // The status is Failed while the file is broken, and nothing is lost.
    void aFileThatIsRepaired()
    {
        put(m_main, R"({"panel": {"size": 3}})");
        put(m_monitor, "{}");
        open();
        QVERIFY(option("size")->set(5).ok());
        put(m_monitor, "{");
        QTRY_COMPARE(m_target->status(), TargetBridge::Failed);
        QCOMPARE(codesOf(m_target->problems()), Codes{IssueCode::ParseFailed});
        QCOMPARE(option("size")->value(), QVariant(5));
        QVERIFY(m_reloaded.isEmpty());

        // This one waits no more: a save, which would find it, is not possible now.
        put(m_main, R"({"panel": {"size": 4}})");
        wait();
        QVERIFY(!m_target->changedOnDisk());
        QCOMPARE(m_target->status(), TargetBridge::Failed);
        Watch watch(*m_core);
        put(m_monitor, "{}");
        QTRY_COMPARE(m_target->status(), TargetBridge::Ready);
        QVERIFY(m_target->problems().isEmpty());
        QCOMPARE(m_target->conflicts().size(), 1);
        QCOMPARE(option("size")->value(), QVariant(5));
        QCOMPARE(option("size")->savedValue(), QVariant(4));
        QCOMPARE(m_reloaded, QStringList{QStringLiteral("~/config/app/shell.json")});
        QCOMPARE(watch.check(), QString());
    }

    // As stow and Home Manager do it: the configuration is a link, and now it leads to another one.
    void aFolderThatIsReplacedByAGoodOne()
    {
        const fs::path config = m_main.parent_path();
        const fs::path good = config.parent_path() / "good";
        const fs::path broken = config.parent_path() / "broken";
        put(broken / "shell.json", R"({"panel": {"size": 3}})");
        put(good / "shell.json", R"({"panel": {"size": 4}})");
        fs::remove_all(config);
        fs::create_symlink(broken, config);
        open();
        QVERIFY(option("size")->set(5).ok());
        put(broken / "monitors" / "DP-1" / "shell.json", "{");
        QTRY_COMPARE(m_target->status(), TargetBridge::Failed);
        const fs::path link = config.string() + ".new";
        fs::create_symlink(good, link);
        fs::rename(link, config);
        QTRY_COMPARE(m_target->status(), TargetBridge::Ready);
        QCOMPARE(m_target->conflicts().size(), 1);
        QCOMPARE(option("size")->value(), QVariant(5));
        QCOMPARE(option("size")->savedValue(), QVariant(4));
    }

    // Broken from the first start on, and then as it was before.
    void aFileThatIsRepairedWithoutAChange()
    {
        put(m_main, "{");
        open();
        QCOMPARE(m_target->status(), TargetBridge::Failed);
        fs::remove(m_main);
        QTRY_COMPARE(m_target->status(), TargetBridge::Ready);
        put(m_main, "{");
        QTRY_COMPARE(m_target->status(), TargetBridge::Failed);
        fs::remove(m_main);
        QTRY_COMPARE(m_target->status(), TargetBridge::Ready);
        QVERIFY(m_reloaded.isEmpty());
    }

    void aChangeDuringAnOperation()
    {
        open();
        QVERIFY(option("size")->set(5).ok());
        saveAndWrite();
        QVERIFY(m_target->busy());
        put(m_main, R"({"panel": {"size": 6}})");
        wait();
        QCOMPARE(option("size")->value(), QVariant(5));
        QVERIFY(m_reloaded.isEmpty());
        m_module->answerLast(ReloadResult::NotNeeded);
        QCOMPARE(m_results.back().outcome, Operations::Done);
        QTRY_COMPARE(option("size")->value(), QVariant(6));
        QCOMPARE(m_reloaded.size(), 1);
        QVERIFY(m_target->conflicts().isEmpty());
    }

    // A folder that a save made is watched from then on.
    void aFileInANewFolder()
    {
        open();
        QVERIFY(m_target->setScopeMonitor(QStringLiteral("DP-1")).ok());
        QVERIFY(option("size")->set(5).ok());
        save();
        wait();
        put(m_monitor, R"({"panel": {"size": 6}})");
        QTRY_COMPARE(option("size")->value(), QVariant(6));
    }

    // ---- conflicts -----------------------------------------------------------------------------

    void aConflict()
    {
        put(m_main, R"({"panel": {"size": 3}, "slow": true})");
        put(m_monitor, R"({"panel": {"size": 3}})");
        open();
        QVERIFY(option("size")->set(5).ok());
        QVERIFY(option("slow")->reset().ok());
        QVERIFY(m_target->setScopeMonitor(QStringLiteral("DP-1")).ok());
        QVERIFY(option("size")->set(6).ok());
        QVERIFY(m_target->conflicts().isEmpty());
        Watch watch(*m_core);
        put(m_main, R"({"panel": {"size": 4}, "slow": false})");
        put(m_monitor, "{}");
        QVERIFY(m_target->save().ok());
        QCOMPARE(watch.check(), QString());
        QCoreApplication::processEvents();
        QCOMPARE(watch.check(), QString());
        const QList<ConflictBridge *> conflicts = m_target->conflicts();
        QCOMPARE(conflicts.size(), 3);
        const auto check = [&conflicts](qsizetype at, const OptionBridge *option,
                                        const char *monitor, const QVariant &mine,
                                        const QVariant &theirs) {
            const ConflictBridge &conflict = *conflicts.at(at);
            QCOMPARE(conflict.option(), option);
            QCOMPARE(conflict.scopeMonitor(), QString::fromLatin1(monitor));
            QCOMPARE(conflict.mine(), mine);
            QCOMPARE(conflict.mineSet(), mine.isValid());
            QCOMPARE(conflict.theirs(), theirs);
            QCOMPARE(conflict.theirsSet(), theirs.isValid());
        };
        check(0, option("size"), "", 5, 4);
        check(1, option("size"), "DP-1", 6, QVariant());
        check(2, option("slow"), "", QVariant(), false);

        // One each way, whatever the current scope is. The last one goes with discardChanges().
        QVERIFY(conflicts.at(0)->resolve(true).ok());
        QCOMPARE(m_target->conflicts(),
                 (QList<ConflictBridge *>{conflicts.at(1), conflicts.at(2)}));
        QCOMPARE(watch.check(), QString());
        QVERIFY(conflicts.at(1)->resolve(false).ok());
        QCOMPARE(watch.check(), QString());
        QCOMPARE(m_target->conflicts(), QList<ConflictBridge *>{conflicts.at(2)});
        QCOMPARE(option("size")->valueIn({}), QVariant(5));
        QCOMPARE(option("size")->modifiedScopes(), QStringList{QString()});
        QCOMPARE(codesOf(m_target->save().issues), Codes{IssueCode::UnresolvedConflicts});
        QCOMPARE(codesOf(conflicts.at(0)->resolve(true).issues), Codes{IssueCode::NoSuchConflict});
        QVERIFY(m_target->discardChanges().ok());
        QVERIFY(m_target->conflicts().isEmpty());
        QCOMPARE(option("size")->valueIn({}), QVariant(4));
        QCOMPARE(watch.check(), QString());
    }

    void aConflictThatIsKeptIsSaved()
    {
        openWithConflict();
        QVERIFY(m_target->conflicts().constFirst()->resolve(true).ok());
        QVERIFY(option("size")->isModified());
        save();
        QCOMPARE(QJsonDocument::fromJson(contentOf(m_main).toUtf8()),
                 QJsonDocument::fromJson(R"({"panel": {"size": 5}})"));
    }

    // The same object, for as long as it is in the list.
    void aConflictThatGoesOn()
    {
        openWithConflict();
        const QPointer<ConflictBridge> conflict(m_target->conflicts().constFirst());
        const QSignalSpy mine(conflict, &ConflictBridge::mineChanged);
        const QSignalSpy mineSet(conflict, &ConflictBridge::mineSetChanged);
        const QSignalSpy theirs(conflict, &ConflictBridge::theirsChanged);
        const QSignalSpy theirsSet(conflict, &ConflictBridge::theirsSetChanged);
        const QSignalSpy list(m_target, &TargetBridge::conflictsChanged);
        const auto counts = [&] {
            return std::vector{mine.count(), mineSet.count(), theirs.count(), theirsSet.count()};
        };
        QVERIFY(option("size")->set(6).ok());
        QCOMPARE(conflict->mine(), QVariant(6));
        QCOMPARE(counts(), (std::vector<qsizetype>{1, 0, 0, 0}));
        QVERIFY(option("old")->set(true).ok());
        QVERIFY(option("size")->reset().ok());
        QVERIFY(!conflict->mineSet());
        QCOMPARE(counts(), (std::vector<qsizetype>{2, 1, 0, 0}));

        // The file changes once more. To merge it, a save would have to be possible.
        put(m_monitor, "[");
        QTRY_COMPARE(m_target->status(), TargetBridge::Failed);
        QCOMPARE(codesOf(conflict->resolve(true).issues), Codes{IssueCode::TargetNotReady});
        put(m_main, R"({"panel": {"size": 7}})");
        fs::remove(m_monitor);
        QTRY_COMPARE(m_target->status(), TargetBridge::Ready);
        QCOMPARE(conflict->theirs(), QVariant(7));
        QCOMPARE(counts(), (std::vector<qsizetype>{2, 1, 1, 0}));
        QVERIFY(list.isEmpty());

        // Until the user drops the change. QML may use it until it knows that.
        connect(m_target, &TargetBridge::conflictsChanged, this, [this, &conflict] {
            QVERIFY(m_target->conflicts().isEmpty());
            QVERIFY(!conflict.isNull());
        });
        QVERIFY(option("size")->revert().ok());
        QCOMPARE(list.count(), 1);
        QVERIFY(!conflict.isNull());
        QCoreApplication::sendPostedEvents(conflict, QEvent::DeferredDelete);
        QVERIFY(conflict.isNull());
    }

    void conflictsFromQml()
    {
        openWithConflict();
        QQmlEngine engine;
        QQmlComponent component(&engine);
        component.setData(R"(
            import QtQml
            import HyprConfig.Core
            QtObject {
                readonly property Target target: Core.targets[0]
                readonly property int open: target.conflicts.length
                property string seen
                readonly property Connections connections: Connections {
                    target: Core.targets[0]
                    function onReloadedFromDisk(files) { seen = files.join() }
                }
                function choose(): string {
                    const conflict = target.conflicts[0]
                    const shown = [conflict.option.id, conflict.scopeMonitor, conflict.mine,
                                   conflict.mineSet, conflict.theirs, conflict.theirsSet, open]
                    return JSON.stringify(shown.concat(conflict.resolve(false).ok, open,
                                                       conflict.resolve(false).issues[0].message))
                }
            })",
                          QUrl(QStringLiteral("test.qml")));
        const std::unique_ptr<QObject> object(component.create());
        QVERIFY2(object, qPrintable(component.errorString()));
        QString text;
        QVERIFY(QMetaObject::invokeMethod(object.get(), "choose", Q_RETURN_ARG(QString, text)));
        QCOMPARE(text, QStringLiteral(R"(["size","",5,true,4,true,1,true,0,)"
                                      R"("There is nothing to choose here any more."])"));
        put(m_main, "{}");
        QTRY_COMPARE(object->property("seen").toString(),
                     QStringLiteral("~/config/app/shell.json"));
    }

    // ---- backups and undo ----------------------------------------------------------------------

    void undoAndRedo()
    {
        put(m_main, R"({ "panel": {"size": 3} })");
        open();
        QVERIFY(option("size")->set(5).ok());
        QVERIFY(option("slow")->set(true).ok());
        save();
        const QString saved = contentOf(m_main);
        const QString first = m_target->backups().constFirst()->id();
        Watch watch(*m_core);

        QVERIFY(m_target->undoLastSave().ok());
        QCOMPARE(watch.check(), QString());
        QCoreApplication::processEvents();
        QCOMPARE(watch.check(), QString());
        QCOMPARE(contentOf(m_main), QStringLiteral(R"({ "panel": {"size": 3} })"));
        QCOMPARE(option("size")->value(), QVariant(3));
        m_module->answerLast(ReloadResult::NotNeeded);
        QCOMPARE(watch.check(), QString());
        QCOMPARE(m_results.back().operation, Operations::Restore);
        QCOMPARE(m_results.back().outcome, Operations::Done);

        const auto backups = m_target->backups();
        QCOMPARE(backups.size(), 2);
        QCOMPARE(backups.at(0)->id(), m_results.back().backupId);
        QCOMPARE(backups.at(0)->reason(), BackupBridge::Restore);
        QCOMPARE(backups.at(0)->time(), QDateTime::fromSecsSinceEpoch(2));
        QCOMPARE(backups.at(1)->id(), first);
        QCOMPARE(backups.at(1)->reason(), BackupBridge::Save);
        QCOMPARE(backups.at(1)->files(), QStringList{QStringLiteral("~/config/app/shell.json")});

        QVERIFY(m_target->undoLastSave().ok());
        QCoreApplication::processEvents();
        m_module->answerLast(ReloadResult::NotNeeded);
        QCOMPARE(contentOf(m_main), saved);
        QCOMPARE(option("size")->value(), QVariant(5));

        // An older one.
        QVERIFY(m_target->restoreBackup(first).ok());
        QCoreApplication::processEvents();
        m_module->answerLast(ReloadResult::NotNeeded);
        QCOMPARE(contentOf(m_main), QStringLiteral(R"({ "panel": {"size": 3} })"));
    }

    void whatAnUndoIsRefusedFor()
    {
        open();
        QCOMPARE(codesOf(m_target->undoLastSave().issues), Codes{IssueCode::NoSuchBackup});
        QVERIFY(option("size")->set(5).ok());
        save();
        QCOMPARE(codesOf(m_target->restoreBackup(QStringLiteral("../x")).issues),
                 Codes{IssueCode::NoSuchBackup});
        QVERIFY(option("size")->set(6).ok());
        QVERIFY(!m_target->canUndo());
        QCOMPARE(codesOf(m_target->undoLastSave().issues), Codes{IssueCode::UnsavedChanges});
        QVERIFY(option("size")->revert().ok());
        QVERIFY(m_target->canUndo());

        // One that goes away while the app runs.
        fs::remove_all(m_state / "backups" / "test_shell");
        QVERIFY(m_target->undoLastSave().ok());
        QCoreApplication::processEvents();
        QCOMPARE(m_results.back().outcome, Operations::Failed);
        QCOMPARE(codesOf(m_results.back().issues), Codes{IssueCode::NoSuchBackup});
        QVERIFY(m_target->backups().isEmpty());
        QVERIFY(!m_target->canUndo());
        QCOMPARE(option("size")->value(), QVariant(5));
    }

    // The user deleted the file, and the backup says that there was none.
    void anUndoWithNothingToDo()
    {
        open();
        QVERIFY(option("size")->set(5).ok());
        save();
        fs::remove(m_main);
        QVERIFY(m_target->undoLastSave().ok());
        QCoreApplication::processEvents();
        QCOMPARE(m_module->reports.size(), std::size_t{1});
        QCOMPARE(m_results.size(), std::size_t{2});
        QCOMPARE(m_results.back().outcome, Operations::Done);
        QCOMPARE(m_results.back().reload, Operations::ReloadNotNeeded);
        QVERIFY(!m_target->busy());
        QVERIFY(!option("size")->isSet());
    }

    // QML may still use the objects of a list until it knows that the list changed (§3).
    void oldBackupsGoAwayAfterTheSignal()
    {
        open();
        QVERIFY(option("size")->set(5).ok());
        save();
        const QPointer<BackupBridge> old = m_target->backups().constFirst();
        int calls = 0;
        connect(m_target, &TargetBridge::backupsChanged, this, [this, &old, &calls] {
            ++calls;
            QVERIFY(!old.isNull());
            QCOMPARE(m_target->backups().size(), 2);
        });
        // Also not right after it, when a delegate may still be on its way out.
        m_module->whenApplied = [&old] { QVERIFY(!old.isNull()); };
        QVERIFY(option("size")->set(6).ok());
        save();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QCOMPARE(calls, 1);
        QVERIFY(old.isNull());
    }

    // ---- from QML ------------------------------------------------------------------------------

    void theSameFromQml()
    {
        open();
        QQmlEngine engine;
        QQmlComponent component(&engine);
        component.setData(R"(
            import QtQml
            import HyprConfig.Core
            Connections {
                target: Core.targets[0]
                property list<string> seen
                function onOperationFinished(result) {
                    seen.push(result.operation === Operation.Save ? "save" : "restore",
                              result.outcome === Operation.Done ? "done" : "not done",
                              result.reload === Operation.ReloadFailed ? "no reload" : "reload",
                              String(result.restartNeeded), result.issues.map(i => i.message).join(),
                              String(result.backupId === target.backups[0].id))
                }
                function start(): string {
                    target.option("slow").set(true)
                    return String(target.save().ok) + target.save().issues[0].message
                }
                function show(): string {
                    const backup = target.backups[0]
                    return JSON.stringify([seen, target.restartNeeded, target.canUndo,
                        target.restartOptions.map(o => o.id), backup.reason === Backup.Save,
                        backup.time.getTime(), Array.from(backup.files), Core.busy])
                }
            })",
                          QUrl(QStringLiteral("test.qml")));
        const std::unique_ptr<QObject> object(component.create());
        QVERIFY2(object, qPrintable(component.errorString()));
        QString text;
        QVERIFY(QMetaObject::invokeMethod(object.get(), "start", Q_RETURN_ARG(QString, text)));
        QCOMPARE(text,
                 QStringLiteral("trueAnother change is still running. Try again in a moment."));
        QCoreApplication::processEvents();
        m_module->answerLast(ReloadResult::Failed);
        QVERIFY(QMetaObject::invokeMethod(object.get(), "show", Q_RETURN_ARG(QString, text)));
        QCOMPARE(text,
                 QStringLiteral(R"([["save","done","no reload","true","The files are saved, )"
                                R"(but the program did not load them. It will when it starts )"
                                R"(again.","true"],true,true,["slow"],true,1000,)"
                                R"(["~/config/app/shell.json"],false])"));
    }
};

} // namespace

QTEST_GUILESS_MAIN(TestTargetOperations)

#include "tst_targetoperations.moc"
