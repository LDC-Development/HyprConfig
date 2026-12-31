// Tests for the operations of a target on the bridge (core/bridge/targetoperations.cpp,
// docs/contracts/ui-bridge.md §8, §9.3 and §10): saving, applying, undo, and files that another
// program changes.
//
// Every test works in a new temporary folder, which is also HOME. The target and its module are
// made up. What the store does with the files has its own tests (tst_targetstore.cpp).

#include "core/backupstore.h"
#include "core/bridge/conflictbridge.h"
#include "core/bridge/corebridge.h"
#include "core/bridge/generatedfilebridge.h"
#include "core/bridge/issuebridge.h"
#include "core/bridge/migrationbridge.h"
#include "core/bridge/monitorbridge.h"
#include "core/bridge/operationbridge.h"
#include "core/bridge/optionbridge.h"
#include "core/bridge/targetbridge.h"
#include "core/confirmedversions.h"
#include "core/filewatch.h"
#include "core/issue.h"
#include "core/json.h"
#include "core/migrate.h"
#include "core/module.h"
#include "core/monitors.h"
#include "core/schemabindings.h"
#include "core/schemaloader.h"
#include "core/schemamigrations.h"
#include "core/schemasyntax.h"
#include "core/targetstore.h"
#include "core/versiondetect.h"
#include "fakemodule.h"
#include "largewrites.h"
#include "watch.h"

#include <chrono>
#include <cstddef>
#include <filesystem>
#include <fstream>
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
#include <QVariant>
#include <QVariantList>
#include <QVariantMap>
#include <span>
#include <string>
#include <string_view>
#include <sys/stat.h>
#include <unistd.h>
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
    },
    "migrations": [
      { "id": "launcher", "in": "1.3.0", "op": "remove", "note": "Copy it by hand.",
        "at": { "location": "main", "path": ["launcher"] } },
      { "id": "height", "in": "1.2.0", "op": "rename",
        "from": { "location": "main", "path": ["panel", "height"] },
        "to": { "location": "main", "path": ["panel", "size"] } },
      { "id": "monitor_height", "in": "1.2.0", "op": "rename",
        "from": { "location": "main_monitor", "path": ["panel", "height"] },
        "to": { "location": "main_monitor", "path": ["panel", "size"] } },
      { "id": "lazy", "in": "1.2.0", "op": "rename",
        "from": { "location": "main", "path": ["lazy"] },
        "to": { "location": "main", "path": ["slow"] } },
      { "id": "space", "in": "1.2.0", "op": "rename",
        "from": { "location": "own", "path": ["space"] },
        "to": { "location": "own", "path": ["gap"] } },
      { "id": "apart", "in": "1.2.0", "op": "rename",
        "from": { "location": "main", "path": ["apart"] },
        "to": { "location": "own", "path": ["gap"] } },
      { "id": "aged", "in": "1.2.0", "op": "retype", "convert": { "name": "int_to_bool" },
        "at": { "location": "main", "path": ["old"] } },
      { "id": "slower", "in": "1.2.0", "op": "remove",
        "at": { "location": "main", "path": ["slower"] } },
      { "id": "later", "in": "1.9.0", "op": "remove",
        "at": { "location": "main", "path": ["later"] } }
    ]
  }
})j";

// The one before it, with a command that is gone.
constexpr std::string_view kOlderSchema = R"j({
  "hyprconfigSchema": 1,
  "target": "test_shell",
  "title": "Test",
  "versions": { "min": "0.5.0", "max": "1.0.0" },
  "groups": [ { "id": "all", "title": "All", "sections": [ { "id": "main", "options": [
    "command"
  ] } ] } ],
  "options": {
    "command": { "type": "string", "default": "", "title": "Command", "x-executes": true }
  },
  "storage": {
    "bindings": {
      "command": { "global": { "location": "main", "path": ["launcher", "command"] } }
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
    std::vector<core::schema::SchemaFile> files;
    for (const std::string_view text : {kSchema, kOlderSchema}) {
        auto read = core::schema::parseSchemaFile(text, "test_shell", testLocations());
        auto *file = std::get_if<core::schema::SchemaFile>(&read);
        if (file == nullptr) {
            qFatal("a schema of the test is not valid");
        }
        files.push_back(std::move(*file));
    }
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
    void answerLast(ReloadResult reload, std::vector<IssueCode> notices = {},
                    std::vector<fs::path> needRestart = {})
    {
        emit applied({
            .number = reports.back().number,
            .reload = reload,
            .needRestart = std::move(needRestart),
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

    // "DP-1* a/b-": the monitors, with `*` for values of its own, `-` for one that is not connected
    // and `?` for a name that is not supported.
    [[nodiscard]] QString monitors() const
    {
        QStringList names;
        for (const MonitorBridge *monitor : m_target->monitors()) {
            names.append(monitor->name() + (monitor->hasOverrides() ? u"*" : u"") +
                         (monitor->connected() ? u"" : u"-") + (monitor->supported() ? u"" : u"?"));
        }
        return names.join(u' ');
    }

    static core::ConnectedMonitors connected(const std::vector<std::string> &names)
    {
        std::vector<core::ConnectedMonitor> monitors;
        for (const std::string &name : names) {
            core::ConnectedMonitor &monitor = monitors.emplace_back();
            monitor.name = name;
            monitor.x = (static_cast<int>(monitors.size()) - 1) * 1920;
            monitor.width = 1920;
            monitor.height = 1080;
        }
        return monitors;
    }

    // "height lazy!": the ids of the list, with `!` for a conflict.
    [[nodiscard]] QString migrations() const
    {
        QStringList ids;
        for (const MigrationBridge *migration : m_target->migrations()) {
            ids.append(migration->id() + (migration->conflict() ? u"!" : u""));
        }
        return ids.join(u' ');
    }

    [[nodiscard]] MigrationBridge *migration(const char *id) const
    {
        for (MigrationBridge *migration : m_target->migrations()) {
            if (migration->id() == QLatin1StringView(id)) {
                return migration;
            }
        }
        qFatal("there is no migration %s", id);
    }

    static QVariantMap choose(const QVariant &id,
                              const QVariant &choice = static_cast<int>(MigrationBridge::Apply))
    {
        return {{QStringLiteral("id"), id}, {QStringLiteral("choice"), choice}};
    }

    // Applies them, up to the report for the module.
    void migrate(const QVariantList &choices)
    {
        QVERIFY(m_target->applyMigrations(choices).ok());
        QVERIFY(m_target->busy());
        QCoreApplication::processEvents();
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
        using Op = core::schema::Migration::Op;
        QVERIFY(same(MigrationBridge::Rename, Op::Rename));
        QVERIFY(same(MigrationBridge::Remove, Op::Remove));
        QVERIFY(same(MigrationBridge::Retype, Op::Retype));
        QVERIFY(same(MigrationBridge::RenameValue, Op::RenameValue));
        QVERIFY(same(MigrationBridge::Apply, core::MigrationChoice::Apply));
        QVERIFY(same(MigrationBridge::KeepNew, core::MigrationChoice::KeepNew));
        QVERIFY(same(MigrationBridge::UseOld, core::MigrationChoice::UseOld));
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

        // The yes is for what the user was asked about, not for what comes later.
        QVERIFY(m_target->acceptChangedOwnFile().ok());
        QVERIFY(m_target->discardChanges().ok());
        put(m_own, "-- more of mine");
        QVERIFY(option("gap")->set(3).ok());
        saveAndWrite();
        QCOMPARE(m_results.back().outcome, Operations::NeedsConfirmation);
        QCOMPARE(contentOf(m_own), QStringLiteral("-- more of mine"));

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

    // ---- the file that the app writes (§5.7) ---------------------------------------------------

    void theStatesOfAGeneratedFile()
    {
        const auto same = [](auto ours, auto theirs) {
            return static_cast<int>(ours) == static_cast<int>(theirs);
        };
        using State = core::GeneratedFile::State;
        QVERIFY(same(GeneratedFiles::Written, State::Written));
        QVERIFY(same(GeneratedFiles::Changed, State::Changed));
        QVERIFY(same(GeneratedFiles::Missing, State::Missing));
        QVERIFY(same(GeneratedFiles::Unreadable, State::Unreadable));
    }

    void theGeneratedFile()
    {
        open();
        const QSignalSpy changes(m_target, &TargetBridge::generatedFilesChanged);
        const auto shown = [this] { return m_target->generatedFiles().value(0); };
        QCOMPARE(m_target->generatedFiles().size(), 1);
        QCOMPARE(shown().name, QStringLiteral("~/config/hypr/hyprconfig.lua"));
        QCOMPARE(shown().state, GeneratedFiles::Missing);
        QVERIFY(!shown().sensitive);

        QVERIFY(option("gap")->set(3).ok());
        QCOMPARE(changes.count(), 0); // it is not what the next save would write
        save();
        QCOMPARE(shown().state, GeneratedFiles::Written);
        QCOMPARE(shown().text, contentOf(m_own));
        QCOMPARE(changes.count(), 1);
        wait(); // the app sees its own write too, which is no change
        QCOMPARE(changes.count(), 1);

        // It is read again when something else changes it, and nothing of it is used.
        put(m_own, "return 'mine'\n");
        QTRY_COMPARE(shown().state, GeneratedFiles::Changed);
        QCOMPARE(shown().text, QStringLiteral("return 'mine'\n"));
        QCOMPARE(changes.count(), 2);
        QCOMPARE(option("gap")->value(), QVariant(3));
        QVERIFY(m_reloaded.isEmpty());
        QVERIFY(!m_target->changedOnDisk());
        fs::remove(m_own);
        QTRY_COMPARE(shown().state, GeneratedFiles::Missing);
        QVERIFY(shown().text.isEmpty());

        // An undo writes it too.
        QVERIFY(m_target->undoLastSave().ok());
        QCoreApplication::processEvents();
        m_module->answerLast(ReloadResult::NotNeeded);
        QCOMPARE(shown().state, GeneratedFiles::Written);
        QCOMPARE(shown().text, contentOf(m_own));
    }

    // With changes that are not saved, too.
    void theGeneratedFileWhileEditing()
    {
        open();
        QVERIFY(option("gap")->set(3).ok());
        save();
        QVERIFY(option("gap")->set(4).ok());
        put(m_own, "x");
        QTRY_COMPARE(m_target->generatedFiles().value(0).text, QStringLiteral("x"));
        QCOMPARE(option("gap")->value(), QVariant(4));
        QVERIFY(option("gap")->isModified());
        QVERIFY(m_target->conflicts().isEmpty());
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

    // The module knows files that the target only reads after a restart (§8.2). What changed in one
    // waits, whatever the option usually needs.
    void optionsInAFileThatNeedsARestart()
    {
        open();
        QVERIFY(option("old")->set(true).ok());
        QVERIFY(option("gap")->set(2).ok());
        QVERIFY(m_target->setScopeMonitor(QStringLiteral("DP-1")).ok());
        QVERIFY(option("size")->set(5).ok());
        saveAndWrite();
        QVERIFY(!m_target->restartNeeded());
        Watch watch(*m_core);
        // One that the report does not have says nothing about an option.
        m_module->answerLast(ReloadResult::NotNeeded, {},
                             {m_monitor, m_monitor.parent_path() / "other.json"});
        QCOMPARE(watch.check(), QString());
        QVERIFY(m_results.back().restartNeeded);
        QCOMPARE(m_target->restartOptions(), QList<OptionBridge *>{option("size")});

        // The file still waits, and so does the option.
        QVERIFY(option("size")->set(6).ok());
        saveAndWrite();
        m_module->answerLast(ReloadResult::NotNeeded, {}, {m_monitor});
        QVERIFY(!m_results.back().restartNeeded);
        QCOMPARE(m_target->restartOptions(), QList<OptionBridge *>{option("size")});

        // Only what this operation changed: the save before changed "old" and "gap".
        QVERIFY(option("size")->set(7).ok());
        saveAndWrite();
        m_module->answerLast(ReloadResult::NotNeeded, {}, {m_main, m_own});
        QVERIFY(!m_results.back().restartNeeded);
        QCOMPARE(m_target->restartOptions(), QList<OptionBridge *>{option("size")});

        // An undo changes files too.
        QVERIFY(m_target->setScopeMonitor({}).ok());
        QVERIFY(option("gap")->set(3).ok());
        save();
        QVERIFY(m_target->undoLastSave().ok());
        QCoreApplication::processEvents();
        m_module->answerLast(ReloadResult::NotNeeded, {}, {m_own});
        QCOMPARE(m_results.back().operation, Operations::Restore);
        QVERIFY(m_results.back().restartNeeded);
        QCOMPARE(m_target->restartOptions(),
                 (QList<OptionBridge *>{option("size"), option("gap")}));
    }

    // ---- files that another program changes -----------------------------------------------------

    void aChangedFileIsShown()
    {
        put(m_main, R"({"panel": {"size": 3}})");
        open();
        QVERIFY(option("gap")->set(2).ok()); // in another file
        Watch watch(*m_core);
        connect(m_target, &TargetBridge::reloadedFromDisk, this,
                [this, &watch] { QCOMPARE(watch.counts().size(), 5); });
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

    void aFileThatCannotBeWritten()
    {
        if (geteuid() == 0) {
            QSKIP("root can write everywhere");
        }
        put(m_main, R"({"panel": {"size": 3}})");
        open();
        QVERIFY(m_target->readOnlyFiles().isEmpty());
        QVERIFY(option("size")->set(4).ok());

        fs::permissions(m_main, fs::perms::owner_read);
        Watch watch(*m_core);
        QVERIFY(m_target->save().ok());
        QCOMPARE(watch.check(), QString());
        QTRY_COMPARE(m_results.size(), 1);
        QCOMPARE(m_results.back().outcome, Operations::Failed);
        QCOMPARE(codesOf(m_results.back().issues), std::vector{IssueCode::FileReadOnly});
        QCOMPARE(m_results.back().issues.constFirst().message,
                 QStringLiteral("~/config/app/shell.json is read-only, so nothing was changed."));
        QTRY_VERIFY(!m_target->readOnlyFiles().isEmpty());
        QCOMPARE(watch.check(), QString());
        QCOMPARE(m_target->readOnlyFiles(), QStringList{QStringLiteral("~/config/app/shell.json")});
        QCOMPARE(m_target->status(), TargetBridge::Ready);

        // Its options are locked, with their values. Those of other files are not.
        const OptionBridge *size = option("size");
        QCOMPARE(size->lockReason(), OptionBridge::FileReadOnly);
        QVERIFY(!size->editable() && !size->resettable());
        QCOMPARE(size->value(), QVariant(4));
        QCOMPARE(codesOf(option("size")->set(5).issues), std::vector{IssueCode::FileReadOnly});
        QCOMPARE(codesOf(option("size")->reset().issues), std::vector{IssueCode::FileReadOnly});
        QVERIFY(option("size")->revert().ok());
        QCOMPARE(size->value(), QVariant(3));
        QVERIFY(option("gap")->editable() && option("gap")->set(2).ok());

        fs::permissions(m_main, fs::perms::owner_all);
        QTRY_VERIFY(option("size")->editable());
        QVERIFY(m_target->readOnlyFiles().isEmpty());
    }

    // HyprConfig never reads the file it owns again, but whether it can write it counts at once
    // too.
    void anOwnFileThatCanBeWrittenAgain()
    {
        if (geteuid() == 0) {
            QSKIP("root can write everywhere");
        }
        const fs::path folder = m_own.parent_path();
        fs::create_directories(folder);
        fs::permissions(folder, fs::perms::owner_read | fs::perms::owner_exec);
        open();
        QCOMPARE(m_target->status(), TargetBridge::Ready);
        QCOMPARE(m_target->readOnlyFiles(),
                 QStringList{QStringLiteral("~/config/hypr/hyprconfig.lua")});
        QCOMPARE(option("gap")->lockReason(), OptionBridge::FileReadOnly);
        QVERIFY(option("size")->editable());

        fs::permissions(folder, fs::perms::owner_all);
        QTRY_VERIFY(option("gap")->editable());
        QVERIFY(m_target->readOnlyFiles().isEmpty());
        QVERIFY(option("gap")->set(2).ok());
        save();
        QVERIFY(fs::exists(m_own));

        // And the other way round, now that the file is there.
        fs::permissions(m_own, fs::perms::owner_read);
        QTRY_VERIFY(!option("gap")->editable());
        QVERIFY(m_reloaded.isEmpty());
        fs::permissions(m_own, fs::perms::owner_all);
        QTRY_VERIFY(option("gap")->editable());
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

    // ---- monitors ------------------------------------------------------------------------------

    void theMonitors()
    {
        put(m_monitor, R"({"panel": {"size": 5}})");
        open();
        QCOMPARE(monitors(), QStringLiteral("DP-1*-"));
        const QPointer<MonitorBridge> first = m_target->monitors().constFirst();
        QVERIFY(!first->geometryKnown());
        QCOMPARE(first->width(), 0);

        const QSignalSpy list(m_target, &TargetBridge::monitorsChanged);
        const QSignalSpy isConnected(first, &MonitorBridge::connectedChanged);
        const QSignalSpy known(first, &MonitorBridge::geometryKnownChanged);
        const QSignalSpy x(first, &MonitorBridge::xChanged);
        const QSignalSpy width(first, &MonitorBridge::widthChanged);
        const QSignalSpy names(m_core.get(), &CoreBridge::connectedMonitorsChanged);
        QVERIFY(!m_core->monitorsKnown());

        // Hyprland's order. The object of a monitor stays the same.
        m_core->setConnectedMonitors(connected({"HDMI-A-1", "DP-1"}));
        QCOMPARE(monitors(), QStringLiteral("HDMI-A-1 DP-1*"));
        QCOMPARE(m_target->monitors().at(1), first);
        QCOMPARE(m_core->connectedMonitors(),
                 (QStringList{QStringLiteral("HDMI-A-1"), QStringLiteral("DP-1")}));
        QVERIFY(m_core->monitorsKnown() && first->geometryKnown());
        QCOMPARE(first->x(), 1920);
        QCOMPARE(first->width(), 1920);
        QCOMPARE(first->height(), 1080);
        QCOMPARE(list.size(), 1);
        QCOMPARE(isConnected.size(), 1);
        QCOMPARE(known.size(), 1);
        QCOMPARE(x.size(), 1);

        // The same again is no change. A new place is one, but not of the list.
        m_core->setConnectedMonitors(connected({"HDMI-A-1", "DP-1"}));
        std::vector<core::ConnectedMonitor> moved =
            connected({"HDMI-A-1", "DP-1"}).value_or(std::vector<core::ConnectedMonitor>());
        moved.back().x = -5;
        m_core->setConnectedMonitors(moved);
        QCOMPARE(first->x(), -5);
        QCOMPARE(x.size(), 2);
        QCOMPARE(width.size(), 1);
        QCOMPARE(list.size(), 1);
        QCOMPARE(names.size(), 1);

        // Hyprland is gone. The monitor with values stays.
        const QPointer<MonitorBridge> other = m_target->monitors().constFirst();
        m_core->setConnectedMonitors(std::nullopt);
        QCOMPARE(monitors(), QStringLiteral("DP-1*-"));
        QVERIFY(!m_core->monitorsKnown() && m_core->connectedMonitors().isEmpty());
        QCOMPARE(first->x(), 0);
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QVERIFY(other.isNull() && !first.isNull());
    }

    // Also with only a change that is not saved, or with only the value that it removes.
    void theMonitorsOfTheUnsavedChanges()
    {
        open();
        QCOMPARE(monitors(), QString());
        QVERIFY(option("size")->set(3).ok()); // for all of them
        QVERIFY(m_target->setScopeMonitor(QStringLiteral("DP-9")).ok());
        QCOMPARE(monitors(), QString());
        QVERIFY(option("size")->set(4).ok());
        QCOMPARE(monitors(), QStringLiteral("DP-9*-"));
        save();
        QVERIFY(option("size")->reset().ok());
        QCOMPARE(monitors(), QStringLiteral("DP-9*-"));
        save();
        QCOMPARE(monitors(), QString());
        QVERIFY(option("size")->set(4).ok());
        QVERIFY(m_target->discardChanges().ok());
        QCOMPARE(monitors(), QString());
    }

    // Folders that name no monitor that HyprConfig can use, and one that Hyprland has.
    // Each property that changes is told, and only those.
    void whatAMonitorDoes()
    {
        open();
        std::vector<core::ConnectedMonitor> now(2);
        now[0].name = "DP-1";
        now[1].name = "DP-2";
        m_core->setConnectedMonitors(now);
        MonitorBridge *monitor = m_target->monitors().value(0);
        QVERIFY(monitor != nullptr);
        QVERIFY(monitor->turnedOn() && monitor->geometryKnown());
        QCOMPARE(monitor->scale(), 1.0);
        QVERIFY(monitor->modes().isEmpty() && monitor->mode().isEmpty());
        now[0].width = 1920;
        now[0].height = 1080;
        m_core->setConnectedMonitors(now);

        std::vector<std::pair<QByteArray, std::unique_ptr<QSignalSpy>>> spies;
        const QMetaObject &meta = MonitorBridge::staticMetaObject;
        for (int i = meta.propertyOffset(); i < meta.propertyCount(); ++i) {
            if (meta.property(i).hasNotifySignal()) {
                const QMetaMethod signal = meta.property(i).notifySignal();
                spies.emplace_back(signal.name(), std::make_unique<QSignalSpy>(monitor, signal));
            }
        }
        // The signals since the last call, sorted.
        const auto told = [&spies] {
            QStringList names;
            for (const auto &[name, spy] : spies) {
                if (!spy->isEmpty()) {
                    names.append(QString::fromLatin1(name));
                    spy->clear();
                }
            }
            names.sort();
            return names.join(u' ');
        };
        now[0].description = "A Screen";
        now[0].modes = {"1920x1080@60.00", "1280x720@60.00"};
        now[0].mode = "1280x720@60.00";
        now[0].scale = 1.5;
        now[0].rotation = 1;
        now[0].mirrorOf = "DP-2";
        m_core->setConnectedMonitors(now);
        QCOMPARE(told(),
                 QStringLiteral("descriptionChanged mirrorOfChanged modeChanged modesChanged "
                                "rotationChanged scaleChanged"));
        QCOMPARE(monitor->description(), QStringLiteral("A Screen"));
        QCOMPARE(monitor->modes(), (QStringList{QStringLiteral("1920x1080@60.00"),
                                                QStringLiteral("1280x720@60.00")}));
        QCOMPARE(monitor->mode(), QStringLiteral("1280x720@60.00"));
        QCOMPARE(monitor->scale(), 1.5);
        QCOMPARE(monitor->rotation(), 1);
        QCOMPARE(monitor->mirrorOf(), QStringLiteral("DP-2"));

        // Turned off: still connected, and its modes are known.
        core::ConnectedMonitor off;
        off.name = now[0].name;
        off.description = now[0].description;
        off.modes = now[0].modes;
        off.turnedOn = false;
        m_core->setConnectedMonitors(std::vector{off, now[1]});
        QVERIFY(monitor->connected());
        QVERIFY(!monitor->turnedOn() && !monitor->geometryKnown());
        QCOMPARE(told(), QStringLiteral("geometryKnownChanged heightChanged mirrorOfChanged "
                                        "modeChanged rotationChanged scaleChanged turnedOnChanged "
                                        "widthChanged"));
        QCOMPARE(m_core->connectedMonitors().size(), 2);
        QCOMPARE(monitor->width(), 0);
    }

    void monitorsThatAreNotSupported()
    {
        const fs::path folder = m_monitor.parent_path().parent_path();
        const fs::path strange = folder / "a b\xFF"; // which Qt can't open
        fs::create_directories(strange);
        std::ofstream(strange / "shell.json") << "{}";
        put(m_monitor, "{}"); // without values
        open();
        QCOMPARE(m_target->monitors().size(), 1);
        QVERIFY(!m_target->monitors().constFirst()->supported());
        QVERIFY(m_target->monitors().constFirst()->hasOverrides());

        fs::remove_all(folder);
        open();
        m_core->setConnectedMonitors(connected({"x/y"}));
        QCOMPARE(monitors(), QStringLiteral("x/y?"));
    }

    void monitorsFromQml()
    {
        put(m_monitor, R"({"panel": {"size": 5}})");
        open();
        m_core->setConnectedMonitors(connected({"HDMI-A-1", "DP-1"}));
        QQmlEngine engine;
        QQmlComponent component(&engine);
        component.setData(R"(
            import QtQml
            import HyprConfig.Core
            QtObject {
                readonly property list<Monitor> all: Core.targets[0].monitors
                readonly property string text: JSON.stringify([Core.monitorsKnown,
                    Array.from(Core.connectedMonitors), all.map(m => [m.name, m.connected,
                    m.supported, m.hasOverrides, m.geometryKnown, m.x, m.y, m.width, m.height])])
            })",
                          QUrl(QStringLiteral("test.qml")));
        const std::unique_ptr<QObject> object(component.create());
        QVERIFY2(object, qPrintable(component.errorString()));
        QCOMPARE(object->property("text").toString(),
                 QStringLiteral(R"([true,["HDMI-A-1","DP-1"],)"
                                R"([["HDMI-A-1",true,true,false,true,0,0,1920,1080],)"
                                R"(["DP-1",true,true,true,true,1920,0,1920,1080]]])"));
        m_core->setConnectedMonitors(std::nullopt);
        QCOMPARE(object->property("text").toString(),
                 QStringLiteral(R"([false,[],[["DP-1",false,true,true,false,0,0,0,0]]])"));
    }

    // ---- migrations ----------------------------------------------------------------------------

    void theMigrationsOfTheFiles()
    {
        put(m_main, R"({"panel": {"height": 4}, "launcher": {"command": "ls"}, "later": 1})");
        put(m_monitor, R"({"panel": {"height": 5}})");
        open();
        QCOMPARE(migrations(), QStringLiteral("height monitor_height launcher"));

        const MigrationBridge *height = migration("height");
        QCOMPARE(height->op(), MigrationBridge::Rename);
        QCOMPARE(height->inVersion(), QStringLiteral("1.2.0"));
        QCOMPARE(height->summary(),
                 QStringLiteral("Rename panel.height to panel.size in shell.json"));
        QCOMPARE(height->note(), QString());
        QCOMPARE(height->option(), option("size"));
        QCOMPARE(height->files(), QStringList{QStringLiteral("~/config/app/shell.json")});
        QVERIFY(!height->conflict() && !height->deletesCommand() && !height->movesCommand());
        QCOMPARE(migration("monitor_height")->files(),
                 QStringList{QStringLiteral("~/config/app/monitors/DP-1/shell.json")});

        const MigrationBridge *launcher = migration("launcher");
        QCOMPARE(launcher->op(), MigrationBridge::Remove);
        QCOMPARE(launcher->summary(), QStringLiteral("Remove launcher from shell.json"));
        QCOMPARE(launcher->note(), QStringLiteral("Copy it by hand."));
        QCOMPARE(launcher->option(), nullptr);
        QVERIFY(launcher->deletesCommand());

        // The rename is not done, so the option has no value yet.
        QVERIFY(!option("size")->isSetIn({}));

        // A removed key has no option, also when one is stored there.
        put(m_main, R"({"slower": "text"})");
        open();
        QCOMPARE(migration("slower")->option(), nullptr);
    }

    void aMigration()
    {
        put(m_main, R"({"other": [1], "panel": {"height": 4}, "launcher": {"command": "ls"}})");
        open();
        const QSignalSpy changed(m_target, &TargetBridge::migrationsChanged);
        const QPointer<MigrationBridge> before = migration("height");
        migrate({choose(QStringLiteral("height"))});
        QCOMPARE(option("size")->valueIn({}), QVariant(4));
        QCOMPARE(changed.size(), 1);
        QVERIFY(m_results.empty()); // the module has not answered
        QCOMPARE(m_module->reports.back().files.size(), 1);
        m_module->answerLast(ReloadResult::NotNeeded);
        QCOMPARE(m_results.size(), 1);
        QCOMPARE(m_results.back().operation, Operations::Migrate);
        QCOMPARE(m_results.back().outcome, Operations::Done);
        QVERIFY(!m_results.back().restartNeeded);

        // Nothing else in the file changed, and the one that was not chosen is still there.
        const QJsonObject file = QJsonDocument::fromJson(contentOf(m_main).toUtf8()).object();
        QCOMPARE(file, QJsonDocument::fromJson(
                           R"({"other": [1], "panel": {"size": 4}, "launcher": {"command": "ls"}})")
                           .object());
        QCOMPARE(migrations(), QStringLiteral("launcher"));
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QVERIFY(before.isNull());

        // One backup, and an undo gives the old key back.
        QCOMPARE(m_target->backups().size(), 1);
        QCOMPARE(m_target->backups().constFirst()->reason(), BackupBridge::Migrate);
        QCOMPARE(m_target->backups().constFirst()->id(), m_results.back().backupId);
        QVERIFY(m_target->undoLastSave().ok());
        QCoreApplication::processEvents();
        m_module->answerLast(ReloadResult::NotNeeded);
        QCOMPARE(migrations(), QStringLiteral("height launcher"));
    }

    // The deletion that the user confirmed, and an option that needs a restart.
    void severalAtOnce()
    {
        put(m_main, R"({"lazy": true, "old": 1, "launcher": {"command": "ls"}})");
        open();
        QCOMPARE(migrations(), QStringLiteral("lazy aged launcher"));
        QCOMPARE(migration("aged")->summary(),
                 QStringLiteral("Convert old to its new form in shell.json"));
        migrate({
            choose(QStringLiteral("launcher")),
            choose(QStringLiteral("aged")),
            choose(QStringLiteral("lazy")),
        });
        QVERIFY(m_module->reports.back().needsReload);
        m_module->answerLast(ReloadResult::Done);
        QCOMPARE(QJsonDocument::fromJson(contentOf(m_main).toUtf8()).object(),
                 QJsonDocument::fromJson(R"({"old": true, "slow": true})").object());
        QVERIFY(m_results.back().restartNeeded);
        QCOMPARE(m_target->restartOptions(), QList<OptionBridge *>{option("slow")});
        QCOMPARE(m_target->backups().size(), 1);
        QCOMPARE(migrations(), QString());
    }

    void aMigrationWithAConflict()
    {
        const auto apply = [this](MigrationBridge::Choice choice) {
            put(m_main, R"({"panel": {"height": 4, "size": 2}})");
            open();
            QCOMPARE(migrations(), QStringLiteral("height!"));
            migrate({choose(QStringLiteral("height"), static_cast<int>(choice))});
            m_module->answerLast(ReloadResult::NotNeeded);
            QCOMPARE(migrations(), QString());
        };
        apply(MigrationBridge::KeepNew);
        QCOMPARE(option("size")->valueIn({}), QVariant(2));
        apply(MigrationBridge::UseOld);
        QCOMPARE(option("size")->valueIn({}), QVariant(4));
    }

    void whatMigrationsAreRefusedFor()
    {
        const auto codes = [this](const QVariantList &choices) {
            return codesOf(m_target->applyMigrations(choices).issues);
        };
        const QString height = QStringLiteral("height");
        put(m_main, R"({"panel": {"height": 4}, "lazy": true, "slow": false, "later": 1})");
        open();
        QCOMPARE(migrations(), QStringLiteral("height lazy!"));
        const QString before = contentOf(m_main);

        const Codes unknown{IssueCode::NoSuchMigration};
        QCOMPARE(codes({choose(QStringLiteral("later"))}), unknown);
        QCOMPARE(codes({choose(height), choose(QStringLiteral("x"))}), unknown);
        QCOMPARE(codes({choose(1)}), unknown);
        QCOMPARE(codes({height}), unknown);
        QCOMPARE(codes({QVariant()}), unknown);

        const Codes bad{IssueCode::BadChoice};
        const QString lazy = QStringLiteral("lazy");
        QCOMPARE(codes({choose(height, static_cast<int>(MigrationBridge::KeepNew))}), bad);
        QCOMPARE(codes({choose(lazy)}), bad);
        QCOMPARE(codes({choose(lazy, 3)}), bad);
        QCOMPARE(codes({choose(lazy, -1)}), bad);
        QCOMPARE(codes({choose(lazy, 1.5)}), bad);
        QCOMPARE(codes({choose(lazy, QStringLiteral("UseOld"))}), bad);
        QCOMPARE(codes({choose(height, QVariant())}), bad);
        QCOMPARE(codes({choose(height), choose(height)}), bad);

        QVERIFY(option("old")->set(true).ok());
        QCOMPARE(codes({choose(height)}), Codes{IssueCode::UnsavedChanges});
        QVERIFY(m_target->discardChanges().ok());
        QCOMPARE(contentOf(m_main), before);
        QVERIFY(!m_target->busy());

        QVERIFY(m_target->applyMigrations({choose(height)}).ok());
        QCOMPARE(codes({choose(height)}), Codes{IssueCode::Busy});
        QCOMPARE(codesOf(option("old")->set(true).issues), Codes{IssueCode::Busy});
        QCoreApplication::processEvents();
        m_module->answerLast(ReloadResult::NotNeeded);
        QCOMPARE(m_results.size(), 1);

        // None at all is an operation with nothing to do.
        QVERIFY(m_target->applyMigrations({}).ok());
        QCoreApplication::processEvents();
        QCOMPARE(m_results.back().outcome, Operations::Done);
        QCOMPARE(m_results.back().backupId, QString());

        open({.major = 2, .minor = 1});
        QCOMPARE(codes({choose(lazy, 1)}), Codes{IssueCode::UntestedVersion});
        QVERIFY(m_target->confirmUntestedVersion().ok());
        QVERIFY(m_target->applyMigrations({choose(lazy, 1)}).ok());

        TargetBridge other(std::move(testSchemas().front()), {.major = 1});
        QCOMPARE(other.migrations().size(), 0);
        QCOMPARE(codesOf(other.applyMigrations({}).issues), Codes{IssueCode::TargetNotReady});
    }

    // The files are checked first, and then nothing is written.
    void aFileThatChangedBeforeTheMigration()
    {
        put(m_main, R"({"panel": {"height": 4}})");
        open();
        QVERIFY(m_target->applyMigrations({choose(QStringLiteral("height"))}).ok());
        put(m_main, R"({"panel": {"height": 5}, "lazy": true})");
        QCoreApplication::processEvents();
        QCOMPARE(m_results.back().outcome, Operations::ChangedOnDisk);
        QCOMPARE(m_results.back().operation, Operations::Migrate);
        QCOMPARE(contentOf(m_main), QStringLiteral(R"({"panel": {"height": 5}, "lazy": true})"));
        QCOMPARE(m_target->backups().size(), 0);
        QCOMPARE(migrations(), QStringLiteral("height lazy"));

        migrate({choose(QStringLiteral("height"))});
        m_module->answerLast(ReloadResult::NotNeeded);
        QCOMPARE(option("size")->valueIn({}), QVariant(5));
    }

    // The list follows the files, also when they can't be read.
    void theMigrationsFollowTheFiles()
    {
        put(m_main, R"({"panel": {"height": 4}})");
        open();
        const QSignalSpy changed(m_target, &TargetBridge::migrationsChanged);
        put(m_main, R"({"panel": {"height": 5}})");
        QTRY_COMPARE(m_reloaded.size(), 1);
        QCOMPARE(changed.size(), 0); // the same migration
        put(m_main, R"({"panel": {"size": 5}, "lazy": true})");
        QTRY_COMPARE(migrations(), QStringLiteral("lazy"));
        put(m_main, "{");
        QTRY_COMPARE(m_target->status(), TargetBridge::Failed);
        QCOMPARE(migrations(), QString());
        QCOMPARE(codesOf(m_target->applyMigrations({}).issues), Codes{IssueCode::TargetNotReady});
        QCOMPARE(changed.size(), 2);
    }

    // The value may be one that nobody else may read, and it stays so in the new file.
    void aMigrationIntoANewFile()
    {
        constexpr fs::perms kPrivate = fs::perms::owner_read | fs::perms::owner_write;
        constexpr fs::perms kGroup = kPrivate | fs::perms::group_read;
        constexpr fs::perms kUsual = kGroup | fs::perms::others_read;
        struct Case
        {
            mode_t mask;
            fs::perms before;
            fs::perms after;
        };
        for (const auto &[mask, before, after] : {
                 Case{.mask = 0022, .before = kPrivate, .after = kPrivate},
                 Case{.mask = 0022, .before = kGroup, .after = kGroup},
                 Case{.mask = 0022, .before = kUsual, .after = kUsual},
                 Case{.mask = 0022, .before = fs::perms::all, .after = kUsual},
                 // Nor more than any other new file of the user.
                 Case{.mask = 0027, .before = kUsual, .after = kGroup},
                 Case{.mask = 0077, .before = kUsual, .after = kPrivate},
             }) {
            fs::remove(m_own);
            fs::remove_all(m_state / "values"); // what the app knows of it
            put(m_main, R"({"apart": 3})");
            fs::permissions(m_main, before);
            open();
            const mode_t old = ::umask(mask);
            migrate({choose(QStringLiteral("apart"))});
            ::umask(old);
            QCOMPARE(m_target->backups().constFirst()->reason(), BackupBridge::Migrate);
            QVERIFY(fs::status(m_own).permissions() == after);
            QVERIFY(fs::status(m_main).permissions() == before);
        }

        // One that is there keeps its own.
        fs::permissions(m_own, kGroup);
        put(m_main, R"({"apart": 4})");
        fs::permissions(m_main, kPrivate);
        open();
        migrate({choose(QStringLiteral("apart"), MigrationBridge::UseOld)});
        QVERIFY(fs::status(m_own).permissions() == kGroup);
    }

    // The values of a file that HyprConfig writes are in the app's own state.
    void aMigrationOfAFileOfHyprConfig()
    {
        open();
        QVERIFY(option("gap")->set(3).ok());
        save();
        // As an older version of the target had it.
        const fs::path state = m_state / "values" / "test_shell" / "own.json";
        QString text = contentOf(state);
        QVERIFY(text.contains(QStringLiteral("\"gap\"")));
        put(state, text.replace(QStringLiteral("\"gap\""), QStringLiteral("\"space\""))
                       .toUtf8()
                       .constData());
        open();
        QCOMPARE(migrations(), QStringLiteral("space"));
        QCOMPARE(migration("space")->summary(),
                 QStringLiteral("Rename space to gap in hyprconfig.lua"));
        QVERIFY(!option("gap")->isSetIn({}));

        // Changed by hand: the user has to agree first.
        const QString ours = contentOf(m_own);
        put(m_own, "-- mine\n");
        migrate({choose(QStringLiteral("space"))});
        QCOMPARE(m_results.back().outcome, Operations::NeedsConfirmation);
        QCOMPARE(codesOf(m_results.back().issues), Codes{IssueCode::OwnFileChanged});
        QCOMPARE(contentOf(m_own), QStringLiteral("-- mine\n"));
        QVERIFY(m_target->acceptChangedOwnFile().ok());
        migrate({choose(QStringLiteral("space"))});
        m_module->answerLast(ReloadResult::Done);
        QCOMPARE(m_results.back().outcome, Operations::Done);
        QCOMPARE(option("gap")->valueIn({}), QVariant(3));
        QCOMPARE(contentOf(m_own), ours);
        QCOMPARE(migrations(), QString());
    }

    void migrationsFromQml()
    {
        put(m_main, R"({"panel": {"height": 4, "size": 2}, "launcher": {"command": "ls"}})");
        open();
        QQmlEngine engine;
        QQmlComponent component(&engine);
        component.setData(R"(
            import QtQml
            import HyprConfig.Core
            QtObject {
                readonly property Target target: Core.targets[0]
                readonly property int count: target.migrations.length
                function apply(): string {
                    const choices = target.migrations.map(m => ({
                        id: m.id, choice: m.conflict ? Migration.UseOld : Migration.Apply }))
                    const wrong = target.applyMigrations([{ id: "height" }])
                    return JSON.stringify([target.migrations.map(m => [m.summary, m.deletesCommand,
                        m.op === Migration.Remove, m.option?.id ?? null]), wrong.issues[0].message,
                        wrong.issues[0].code === Issue.BadChoice,
                        target.applyMigrations(choices).ok])
                }
            })",
                          QUrl(QStringLiteral("test.qml")));
        const std::unique_ptr<QObject> object(component.create());
        QVERIFY2(object, qPrintable(component.errorString()));
        QCOMPARE(object->property("count").toInt(), 2);
        QString text;
        QVERIFY(QMetaObject::invokeMethod(object.get(), "apply", Q_RETURN_ARG(QString, text)));
        QCOMPARE(text,
                 QStringLiteral(R"([[["Rename panel.height to panel.size in shell.json",false,)"
                                R"(false,"size"],["Remove launcher from shell.json",true,true,)"
                                R"(null]],"This is not one of the choices for this update of )"
                                R"(your files.",true,true])"));
        QCoreApplication::processEvents();
        m_module->answerLast(ReloadResult::NotNeeded);
        QCOMPARE(object->property("count").toInt(), 0);
        QCOMPARE(option("size")->valueIn({}), QVariant(4));
    }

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
