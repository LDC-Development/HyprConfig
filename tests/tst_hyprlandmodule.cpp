// Tests for the Hyprland module (modules/hyprland/hyprlandmodule.h): what it says about itself, the
// text of its file, and the reload after a save. The reload runs the fake hyprctl of
// tests/fakes/fake_version_program.cpp, which knows only `reload` and never contacts Hyprland.

#include "core/json.h"
#include "core/luawriter.h"
#include "core/module.h"
#include "core/modulecall.h"
#include "core/modulecheck.h"
#include "core/schemabindings.h"
#include "core/versiondetect.h"
#include "modules/hyprland/configtext.h"
#include "modules/hyprland/hyprland.h"
#include "modules/hyprland/hyprlandmodule.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QString>
#include <QTemporaryDir>
#include <QTest>
#include <string>
#include <utility>
#include <variant>
#include <vector>

using namespace hyprconfig;
using namespace std::chrono_literals;
using core::FileChange;
using core::ReloadResult;
using core::SaveReport;
using modules::hyprland::HyprlandModule;

namespace {

class TestHyprlandModule : public QObject
{
    Q_OBJECT

    std::unique_ptr<QTemporaryDir> m_home;
    std::filesystem::path m_config;
    std::filesystem::path m_file;
    std::filesystem::path m_hyprctl;

    void writeHomeFile(const char *name, const QByteArray &content) const
    {
        QFile file(m_home->filePath(QString::fromLatin1(name)));
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        QCOMPARE(file.write(content), content.size());
    }

    // The arguments of every call of the fake, one line for each call.
    [[nodiscard]] QByteArray calls() const
    {
        QFile file(m_home->filePath(QStringLiteral("fake_hyprctl_reload.calls")));
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    }

    [[nodiscard]] SaveReport saved(FileChange change, std::uint64_t number = 7) const
    {
        return {
            .number = number,
            .files = {{.path = m_file, .location = 0, .monitor = {}, .change = change}},
            .newFolders = {},
            .needsReload = false,
        };
    }

    // The answers to one report, in the time in which a second one would come too.
    static std::vector<core::ApplyResult> answersTo(HyprlandModule &module,
                                                    const SaveReport &report)
    {
        std::vector<core::ApplyResult> answers;
        const auto connection =
            connect(&module, &core::Module::applied, &module,
                    [&answers](const core::ApplyResult &result) { answers.push_back(result); });
        module.apply(report);
        const bool atOnce = !answers.empty();
        const bool came = QTest::qWaitFor([&answers] { return !answers.empty(); }, 15000);
        QTest::qWait(50);
        disconnect(connection);
        if (atOnce || !came) {
            return {};
        }
        return answers;
    }

    // The result of the reload, or nothing when the answer is not the one a save must get.
    static std::optional<ReloadResult> reloadOf(HyprlandModule &module, const SaveReport &report)
    {
        const auto answers = answersTo(module, report);
        if (answers.size() != 1 || answers.front().number != report.number ||
            !answers.front().needRestart.empty() || !answers.front().notices.empty()) {
            return std::nullopt;
        }
        return answers.front().reload;
    }

  private slots:
    void init()
    {
        m_home = std::make_unique<QTemporaryDir>();
        QVERIFY(m_home->isValid());
        qputenv("HOME", QFile::encodeName(m_home->path()));
        m_config = m_home->filePath(QStringLiteral(".config")).toStdString();
        m_file = m_config / "hypr" / "hyprconfig.lua";
        const QString fake = qEnvironmentVariable("HYPRCONFIG_TEST_HYPRCTL");
        if (!QDir::isAbsolutePath(fake)) {
            QFAIL("HYPRCONFIG_TEST_HYPRCTL must name the fake; run this test through ctest");
        }
        m_hyprctl = fake.toStdString();
        writeHomeFile("fake_hyprctl_reload.reply", "ok\n");
    }

    // The module never opens, writes or creates anything, whatever a test asked of it.
    void cleanup() { QVERIFY(!std::filesystem::exists(m_config)); }

    void whatItSaysAboutItself()
    {
        const HyprlandModule module(m_config, m_hyprctl);
        const core::ModuleInfo &info = module.info();
        QCOMPARE(info.id, std::string("hyprland"));
        QCOMPARE(info.name, std::string("Hyprland"));
        QCOMPARE(info.versionCheck.kind, core::version::Kind::Hyprland);
        QVERIFY(info.versionCheck.program == m_hyprctl);
        QVERIFY(info.versionCheck.versionFile.empty());

        // Two locations in one file: the options, and the lists that join what the user has.
        QCOMPARE(info.locations.all().size(), std::size_t{2});
        QVERIFY(!info.locations.all()[modules::hyprland::kConfigLocation].joins);
        QVERIFY(info.locations.all()[modules::hyprland::kCallsLocation].joins);
        QCOMPARE(info.files.size(), std::size_t{2});
        for (const core::LocationFile &file : info.files) {
            QVERIFY(file.path == m_file);
            QVERIFY(file.fileName.empty());
            QCOMPARE(file.owner, core::FileOwner::HyprConfig);
        }

        const std::array<const core::ModuleInfo *, 1> all = {&info};
        const auto mistakes = core::checkModules(all, m_config);
        QCOMPARE(mistakes.size(), std::size_t{1});
        QVERIFY(!mistakes.front().has_value());
    }

    void theTextOfItsFile()
    {
        const HyprlandModule module(m_config, m_hyprctl);
        auto parsed = core::json::parse("5", {.maxBytes = 16, .maxDepth = 1});
        auto *five = std::get_if<core::json::Value>(&parsed);
        if (five == nullptr) {
            QFAIL("the test's value is not valid");
        }
        std::vector<core::StoredValue> values(1);
        values.front().path = {"general", "gaps_in"};
        values.front().value = std::move(*five);
        const auto text = module.render(m_file, values);
        QVERIFY(text.has_value());
        QVERIFY(text == modules::hyprland::configText(values));
        QVERIFY(module.render(m_file, {}) == modules::hyprland::configText({}));

        // Never the text of another file.
        QVERIFY(!module.render(m_config / "hypr" / "hyprland.lua", values).has_value());
        QVERIFY(!module.render({}, {}).has_value());
    }

    // Also for a file that was already there: Hyprland does not always notice by itself.
    void everySaveReloads()
    {
        HyprlandModule module(m_config, m_hyprctl);
        QCOMPARE(reloadOf(module, saved(FileChange::Created)), ReloadResult::Done);
        QCOMPARE(calls(), QByteArray("reload\n"));
        QCOMPARE(reloadOf(module, saved(FileChange::Replaced, 8)), ReloadResult::Done);
        QCOMPARE(calls(), QByteArray("reload\nreload\n"));
        QCOMPARE(reloadOf(module, saved(FileChange::Deleted, 9)), ReloadResult::Done);
        QCOMPARE(calls(), QByteArray("reload\nreload\nreload\n"));
    }

    void nothingWrittenNeedsNoReload()
    {
        HyprlandModule module(m_config, m_hyprctl);
        SaveReport report;
        report.number = 3;
        QCOMPARE(reloadOf(module, report), ReloadResult::NotNeeded);
        QCOMPARE(calls(), QByteArray());
        report.needsReload = true;
        QCOMPARE(reloadOf(module, report), ReloadResult::Done);
        QCOMPARE(calls(), QByteArray("reload\n"));
    }

    void onlyOkIsAReload_data()
    {
        QTest::addColumn<QByteArray>("reply");
        QTest::addColumn<QByteArray>("exitCode");
        QTest::addColumn<bool>("done");
        QTest::newRow("ok") << QByteArray("ok\n") << QByteArray("0") << true;
        QTest::newRow("no newline") << QByteArray("ok") << QByteArray("0") << true;
        QTest::newRow("unknown request")
            << QByteArray("unknown request\n") << QByteArray("0") << false;
        QTest::newRow("more than ok") << QByteArray("ok\nok\n") << QByteArray("0") << false;
        QTest::newRow("nothing") << QByteArray() << QByteArray("0") << false;
        QTest::newRow("not running")
            << QByteArray("HYPRLAND_INSTANCE_SIGNATURE not set! (is hyprland running?)\n\n")
            << QByteArray("1") << false;
        QTest::newRow("ok, but an error") << QByteArray("ok\n") << QByteArray("7") << false;
        QTest::newRow("too long") << QByteArray("ok") + QByteArray(8192, '\n') << QByteArray("0")
                                  << false;
    }

    void onlyOkIsAReload()
    {
        QFETCH(const QByteArray, reply);
        QFETCH(const QByteArray, exitCode);
        QFETCH(const bool, done);
        writeHomeFile("fake_hyprctl_reload.reply", reply);
        writeHomeFile("fake_hyprctl_reload.exit", exitCode);
        HyprlandModule module(m_config, m_hyprctl);
        QCOMPARE(reloadOf(module, saved(FileChange::Replaced)),
                 done ? ReloadResult::Done : ReloadResult::Failed);
    }

    void withoutHyprctlTheReloadFails()
    {
        const std::vector<std::filesystem::path> programs = {
            {},
            "hyprctl",
            m_hyprctl.parent_path() / "missing",
        };
        for (const auto &program : programs) {
            HyprlandModule module(m_config, program);
            QCOMPARE(reloadOf(module, saved(FileChange::Replaced)), ReloadResult::Failed);
        }
        QCOMPARE(calls(), QByteArray());
    }

    // The core waits 5 seconds for the answer (docs/contracts/module-interface.md §5.2).
    void aReloadThatHangsFailsInTime()
    {
        QVERIFY(modules::hyprland::kReloadTimeout <= 4500ms);
        writeHomeFile("fake_hyprctl_reload.mode", "hang");
        HyprlandModule module(m_config, m_hyprctl);
        module.setReloadTimeout(300ms);
        QCOMPARE(reloadOf(module, saved(FileChange::Replaced)), ReloadResult::Failed);
        QCOMPARE(calls(), QByteArray("reload\n"));
    }

    // The core does not do this, but each report still gets its own answer.
    void twoReportsAtOnce()
    {
        HyprlandModule module(m_config, m_hyprctl);
        std::vector<std::uint64_t> numbers;
        connect(&module, &core::Module::applied, this,
                [&numbers](const core::ApplyResult &result) { numbers.push_back(result.number); });
        module.apply(saved(FileChange::Created, 1));
        module.apply(saved(FileChange::Replaced, 2));
        QTRY_COMPARE(numbers.size(), std::size_t{2});
        QTest::qWait(50);
        std::ranges::sort(numbers);
        QCOMPARE(numbers, (std::vector<std::uint64_t>{1, 2}));
        QCOMPARE(calls(), QByteArray("reload\nreload\n"));
    }

    // Trying a change is in tst_hyprlandlists.cpp. Here: what never reaches hyprctl.
    void aTrialThatCannotBeSent()
    {
        HyprlandModule module(m_config, m_hyprctl);
        std::vector<std::pair<std::uint64_t, bool>> answers;
        connect(&module, &core::Module::tried, this,
                [&answers](std::uint64_t number, bool ok) { answers.emplace_back(number, ok); });
        const auto trial = [](std::uint64_t number, const char *monitor) {
            auto parsed = core::json::parse(monitor, {.maxBytes = 64, .maxDepth = 3});
            auto *value = std::get_if<core::json::Value>(&parsed);
            core::Trial made{.number = number, .values = {}};
            made.values.push_back({
                .location = modules::hyprland::kCallsLocation,
                .path = {modules::hyprland::kCallsKey, "monitors"},
                .monitorAt = {},
                .value = value != nullptr ? std::move(*value) : core::json::Value(),
            });
            return made;
        };
        module.tryValues({.number = 1, .values = {}}); // nothing to send, so nothing goes wrong
        module.tryValues(trial(2, "[]"));
        module.tryValues(trial(3, R"([{"monitor": "/dispatch exit"}])"));
        QVERIFY(answers.empty()); // never from inside the call
        QTRY_COMPARE(answers.size(), std::size_t{3});
        const std::vector<std::pair<std::uint64_t, bool>> expected = {
            {1, true},
            {2, true},
            {3, false},
        };
        QCOMPARE(answers, expected);
        QCOMPARE(calls(), QByteArray());
    }

    void throughTheCore()
    {
        HyprlandModule module(m_config, m_hyprctl);
        core::ModuleCall call(module);
        std::vector<ReloadResult> results;
        connect(&call, &core::ModuleCall::finished, this,
                [&results](const core::ApplyResult &result) { results.push_back(result.reload); });
        QVERIFY(call.start(saved(FileChange::Created)));
        QTRY_COMPARE(results.size(), std::size_t{1});
        QVERIFY(call.start(saved(FileChange::Replaced)));
        QTRY_COMPARE(results.size(), std::size_t{2});
        QCOMPARE(results, (std::vector<ReloadResult>{ReloadResult::Done, ReloadResult::Done}));
    }

    void destroyingItWhileItWaits()
    {
        writeHomeFile("fake_hyprctl_reload.mode", "hang");
        int answers = 0;
        auto module = std::make_unique<HyprlandModule>(m_config, m_hyprctl);
        connect(module.get(), &core::Module::applied, this, [&answers] { ++answers; });
        module->apply(saved(FileChange::Replaced));
        QTRY_VERIFY(!calls().isEmpty());
        module.reset();
        QTest::qWait(50);
        QCOMPARE(answers, 0);
    }
};

} // namespace

QTEST_GUILESS_MAIN(TestHyprlandModule)
#include "tst_hyprlandmodule.moc"
