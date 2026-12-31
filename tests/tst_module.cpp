// Tests for the module interface (core/module.h): the paths of a module's files, the check of what
// a module says about itself (core/modulecheck.h), and the calls after a save (core/modulecall.h),
// for what is set outside (core/outsidecall.h) and to try a change (core/trialcall.h).
// The modules are made up, and nothing here touches a file.

#include "core/luawriter.h"
#include "core/module.h"
#include "core/modulecall.h"
#include "core/modulecheck.h"
#include "core/outsidecall.h"
#include "core/schemabindings.h"
#include "core/trialcall.h"
#include "core/versiondetect.h"
#include "fakemodule.h"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <QCoreApplication>
#include <QSignalSpy>
#include <QTest>
#include <string>
#include <utility>
#include <vector>

using namespace hyprconfig::core;

namespace {

using enum ModuleMistake;
using schema::FileFormat;
using schema::Location;
using schema::MonitorsIn;
using schema::Scope;
using Mistakes = std::vector<std::optional<ModuleMistake>>;

std::filesystem::path config()
{
    return "/home/someone/.config";
}

schema::Locations locationsOf(std::vector<Location> locations)
{
    const auto made = schema::makeLocations(std::move(locations));
    if (!made.has_value()) {
        qFatal("the test's locations are not valid");
    }
    return *made;
}

ModuleInfo moduleWith(std::string id, std::vector<Location> locations,
                      std::vector<LocationFile> files)
{
    return {
        .id = std::move(id),
        .name = "Test",
        .versionCheck = {.kind = version::Kind::Caelestia, .program = {}, .versionFile = {}},
        .locations = locationsOf(std::move(locations)),
        .files = std::move(files),
    };
}

// The two modules of §7.
ModuleInfo hyprlandLike()
{
    return moduleWith("hyprland",
                      {{.id = "config", .format = FileFormat::Lua, .pathRoot = "config"}},
                      {
                          {
                              .path = config() / "hypr/hyprconfig.lua",
                              .fileName = {},
                              .owner = FileOwner::HyprConfig,
                          },
                      });
}

ModuleInfo caelestiaLike()
{
    return moduleWith("caelestia",
                      {
                          {.id = "main", .pathRoot = "main"},
                          {
                              .id = "main_monitor",
                              .scope = Scope::Monitor,
                              .pathRoot = "main_monitor",
                              .monitorsIn = MonitorsIn::Files,
                          },
                      },
                      {
                          {.path = config() / "caelestia/shell.json", .fileName = {}},
                          {.path = config() / "caelestia/monitors", .fileName = "shell.json"},
                      });
}

// What checkModules() says about one module by itself.
std::optional<ModuleMistake> mistakeOf(const ModuleInfo &module,
                                       const std::filesystem::path &folder = config())
{
    const std::vector<const ModuleInfo *> modules{&module};
    return checkModules(modules, folder).at(0);
}

Mistakes mistakesOf(const ModuleInfo &a, const ModuleInfo &b)
{
    const std::vector<const ModuleInfo *> modules{&a, &b};
    return checkModules(modules, config());
}

// A module with one JSON file of the target.
ModuleInfo withPath(const std::filesystem::path &path)
{
    return moduleWith("shell", {{.id = "main", .pathRoot = "main"}},
                      {{.path = path, .fileName = {}}});
}

// Two locations with the path roots `first` and `second`, and their files.
ModuleInfo withTwo(const std::string &first, const std::string &second, LocationFile firstFile,
                   LocationFile secondFile)
{
    return moduleWith("shell", {{.id = "a", .pathRoot = first}, {.id = "b", .pathRoot = second}},
                      {std::move(firstFile), std::move(secondFile)});
}

SaveReport reportOf(const std::string &path)
{
    SaveReport report;
    report.number = 99; // not the one that is sent
    report.files.push_back({.path = path, .location = 0, .monitor = {}});
    return report;
}

class ModuleTest : public QObject
{
    Q_OBJECT

  private slots:
    void theFileOfAMonitor();
    void rendersNothingByDefault();
    void goodModules();
    void ids();
    void paths();
    void fileNames();
    void formatsAndOwners();
    void filesOfOnePathRoot();
    void sharedFiles();
    void oneAnswerForEachCall();
    void anAnswerFromInsideApply();
    void noAnswer();
    void outsideAnswers();
    void noOutsideAnswer();
    void aTrialAndItsEnd();
    void noAnswerToATrial();
    void aModuleThatCannotTry();
};

void ModuleTest::theFileOfAMonitor()
{
    const LocationFile one{.path = "/c/shell.json", .fileName = {}};
    QCOMPARE(pathOf(one, ""), "/c/shell.json");
    QCOMPARE(pathOf(one, "DP-1"), "/c/shell.json");
    const LocationFile each{.path = "/c/monitors", .fileName = "shell.json"};
    QCOMPARE(pathOf(each, "DP-1"), "/c/monitors/DP-1/shell.json");
    for (const char *name : {"", ".", "..", "../..", "/etc", "a/b", "DP 1"}) {
        QVERIFY2(!pathOf(each, name).has_value(), name);
    }
}

void ModuleTest::rendersNothingByDefault()
{
    class Plain : public Module
    {
      public:
        [[nodiscard]] const ModuleInfo &info() const override { return m_info; }
        void apply(const SaveReport & /*report*/) override {}

      private:
        ModuleInfo m_info = caelestiaLike();
    };
    QVERIFY(!Plain().render("/c/shell.json", {}).has_value());
    QCOMPARE(FakeModule(hyprlandLike()).render("/c/hyprconfig.lua", {}), "return 0\n");
}

void ModuleTest::goodModules()
{
    QCOMPARE(mistakesOf(hyprlandLike(), caelestiaLike()), (Mistakes{std::nullopt, std::nullopt}));
    QVERIFY(checkModules({}, config()).empty());
    // The config folder can end in a `/`.
    QCOMPARE(mistakeOf(hyprlandLike(), "/home/someone/.config/"), std::nullopt);
    // A file for all monitors, with the monitors in its keys.
    const LocationFile extras{
        .path = config() / "shell/hyprconfig.lua",
        .fileName = {},
        .owner = FileOwner::HyprConfig,
    };
    QCOMPARE(mistakeOf(moduleWith("shell",
                                  {
                                      {
                                          .id = "extras",
                                          .format = FileFormat::Lua,
                                          .pathRoot = "extras",
                                      },
                                      {
                                          .id = "extras_monitor",
                                          .format = FileFormat::Lua,
                                          .scope = Scope::Monitor,
                                          .pathRoot = "extras",
                                          .monitorsIn = MonitorsIn::Keys,
                                      },
                                  },
                                  {extras, extras})),
             std::nullopt);
}

void ModuleTest::ids()
{
    ModuleInfo module = hyprlandLike();
    for (const std::string &id : {std::string("a"), std::string("shell_2"), std::string(32, 'a')}) {
        module.id = id;
        QCOMPARE(mistakeOf(module), std::nullopt);
    }
    for (const std::string &id : {
             std::string(),
             std::string("Shell"),
             std::string("sHell"),
             std::string("2shell"),
             std::string("_shell"),
             std::string("my-shell"),
             std::string("a.b"),
             std::string("../a"),
             std::string("a/b"),
             std::string("é"),
             std::string(33, 'a'),
         }) {
        module.id = id;
        QCOMPARE(mistakeOf(module), BadId);
    }
    module.id = "caelestia";
    QCOMPARE(mistakesOf(module, caelestiaLike()), (Mistakes{BadId, BadId}));
    QCOMPARE(nameOf(BadId), "BadId");
}

void ModuleTest::paths()
{
    for (const char *path : {
             "",
             "shell.json",
             "/home/someone/.config/shell/../hypr/hyprland.json",
             "/home/someone/.config/./shell.json",
             "/home/someone/.config/shell/",
         }) {
        QCOMPARE(mistakeOf(withPath(path)), BadPath);
    }
    for (const char *path : {
             "/home/someone/.config",
             "/home/someone/.config-old/shell.json",
             "/home/someone/.bashrc",
             "/home/someone/shell.json",
             "/shell.json",
             "/",
         }) {
        QCOMPARE(mistakeOf(withPath(path)), OutsideConfig);
    }
    const ModuleInfo good = withPath("/home/someone/.config/shell.json");
    QCOMPARE(mistakeOf(good), std::nullopt);
    // Without a config folder that can be trusted, no path is inside it.
    for (const char *folder : {"", ".config", "/home/someone/../someone/.config"}) {
        QCOMPARE(mistakeOf(good, folder), OutsideConfig);
    }
}

void ModuleTest::fileNames()
{
    ModuleInfo module = caelestiaLike();
    for (const std::string &name : {
             std::string(),
             std::string("."),
             std::string(".."),
             std::string("../shell.json"),
             std::string("a/shell.json"),
             std::string("shell\0.json", 11),
         }) {
        module.files[1].fileName = name;
        QCOMPARE(mistakeOf(module), BadFileName);
    }
    module = caelestiaLike();
    module.files[0].fileName = "shell.json"; // there is no monitor to put in the path
    QCOMPARE(mistakeOf(module), BadFileName);

    module = caelestiaLike();
    module.files.pop_back();
    QCOMPARE(mistakeOf(module), FileCount);
    module.files.clear();
    QCOMPARE(mistakeOf(module), FileCount);
}

void ModuleTest::formatsAndOwners()
{
    const auto with = [](FileFormat format, FileOwner owner, const char *name) {
        return mistakeOf(
            moduleWith("shell", {{.id = "main", .format = format, .pathRoot = "main"}},
                       {{.path = config() / "shell" / name, .fileName = {}, .owner = owner}}));
    };
    using enum FileOwner;
    QCOMPARE(with(FileFormat::Json, Target, "shell.json"), std::nullopt);
    QCOMPARE(with(FileFormat::Lua, Target, "shell.lua"), WrongFormat);
    QCOMPARE(with(FileFormat::Toml, Target, "shell.toml"), WrongFormat);
    QCOMPARE(with(FileFormat::Toml, HyprConfig, "hyprconfig.toml"), WrongFormat);
    QCOMPARE(with(FileFormat::Json, HyprConfig, "hyprconfig.json"), std::nullopt);
    QCOMPARE(with(FileFormat::Lua, HyprConfig, "hyprconfig.lua"), std::nullopt);
    // What joins the user's own files can't be in one of them.
    const auto joining = [](FileOwner owner) {
        return mistakeOf(moduleWith(
            "shell", {{.id = "calls", .pathRoot = "main", .joins = true}},
            {{.path = config() / "shell/hyprconfig.json", .fileName = {}, .owner = owner}}));
    };
    QCOMPARE(joining(HyprConfig), std::nullopt);
    QCOMPARE(joining(Target), WrongFormat);
    // Never a file of the user.
    QCOMPARE(with(FileFormat::Lua, HyprConfig, "hyprland.lua"), NotOurName);
    QCOMPARE(with(FileFormat::Lua, HyprConfig, "Hyprconfig.lua"), NotOurName);

    ModuleInfo module = caelestiaLike();
    module.files[1].owner = HyprConfig;
    QCOMPARE(mistakeOf(module), NotOurName);
    module.files[1].fileName = "hyprconfig.json";
    QCOMPARE(mistakeOf(module), std::nullopt);
}

void ModuleTest::filesOfOnePathRoot()
{
    const LocationFile file{.path = config() / "shell/hyprconfig.json", .fileName = {}};
    QCOMPARE(mistakeOf(withTwo("root", "root", file, file)), std::nullopt);
    LocationFile other = file;
    other.path = config() / "shell/other.json";
    QCOMPARE(mistakeOf(withTwo("root", "root", file, other)), DifferentFiles);
    other = file;
    other.owner = FileOwner::HyprConfig;
    QCOMPARE(mistakeOf(withTwo("root", "root", file, other)), DifferentFiles);
}

void ModuleTest::sharedFiles()
{
    const LocationFile file{.path = config() / "shell/a.json", .fileName = {}};
    LocationFile other{.path = config() / "shell/b.json", .fileName = {}};
    QCOMPARE(mistakeOf(withTwo("a", "b", file, other)), std::nullopt);
    other.path = "/home/someone/.config//shell/a.json";
    QCOMPARE(mistakeOf(withTwo("a", "b", file, other)), SharedFile);

    // The file of one monitor, by its whole path.
    ModuleInfo module = caelestiaLike();
    module.files[0].path = config() / "caelestia/monitors/DP-1/shell.json";
    QCOMPARE(mistakeOf(module), SharedFile);
    module.files[0].path = config() / "caelestia/monitors/DP-1/other.json";
    QCOMPARE(mistakeOf(module), std::nullopt);
    module.files[0].path = config() / "caelestia/monitors/no monitor/shell.json";
    QCOMPARE(mistakeOf(module), std::nullopt);

    // Between two modules it is a mistake of both, and of no other.
    module = caelestiaLike();
    module.id = "shell";
    const ModuleInfo first = caelestiaLike();
    const ModuleInfo third = hyprlandLike();
    const std::vector<const ModuleInfo *> all{&first, &third, &module};
    QCOMPARE(checkModules(all, config()), (Mistakes{SharedFile, std::nullopt, SharedFile}));
    // Its own mistake comes first.
    module.files.pop_back();
    QCOMPARE(mistakesOf(module, first), (Mistakes{FileCount, SharedFile}));
}

void ModuleTest::oneAnswerForEachCall()
{
    FakeModule module(caelestiaLike());
    ModuleCall call(module);
    const QSignalSpy finished(&call, &ModuleCall::finished);
    const auto last = [&finished] { return finished.last().at(0).value<ApplyResult>(); };

    module.answer(0); // nothing was asked
    QVERIFY(call.start(reportOf("/c/a.json")));
    QVERIFY(call.isRunning());
    QCOMPARE(module.reports.size(), std::size_t{1});
    const std::uint64_t first = module.reports[0].number;
    QCOMPARE(module.reports[0].files.at(0).path, "/c/a.json");
    // Not a second one before the answer.
    QVERIFY(!call.start(reportOf("/c/b.json")));
    QCOMPARE(module.reports.size(), std::size_t{1});

    module.answer(first + 1); // of another call
    QCoreApplication::processEvents();
    QCOMPARE(finished.count(), 0);
    module.answer(first);
    module.answer(first, ReloadResult::Failed); // one too many
    QCOMPARE(finished.count(), 0);              // never from inside applied()
    QCoreApplication::processEvents();
    QCOMPARE(finished.count(), 1);
    QCOMPARE(last().number, first);
    QCOMPARE(last().reload, ReloadResult::Done);
    QVERIFY(!call.isRunning());

    QVERIFY(call.start(reportOf("/c/b.json")));
    QVERIFY(module.reports.at(1).number != first);
}

void ModuleTest::anAnswerFromInsideApply()
{
    FakeModule module(caelestiaLike());
    module.answersAtOnce = true;
    ModuleCall call(module);
    const QSignalSpy finished(&call, &ModuleCall::finished);
    QVERIFY(call.start(reportOf("/c/a.json")));
    QCOMPARE(finished.count(), 0);
    QCoreApplication::processEvents();
    QCOMPARE(finished.count(), 1);
}

void ModuleTest::noAnswer()
{
    FakeModule module(caelestiaLike());
    ModuleCall call(module);
    call.setTimeout(std::chrono::milliseconds(1));
    QSignalSpy finished(&call, &ModuleCall::finished);
    QVERIFY(call.start(reportOf("/c/a.json")));
    QVERIFY(finished.wait(10'000));
    const auto result = finished.at(0).at(0).value<ApplyResult>();
    QCOMPARE(result.reload, ReloadResult::Failed);
    QCOMPARE(result.number, module.reports.at(0).number);
    QVERIFY(!call.isRunning());

    // Too late: not the answer to the next call either.
    call.setTimeout(std::chrono::minutes(1));
    QVERIFY(call.start(reportOf("/c/b.json")));
    module.answer(module.reports.at(0).number);
    QCoreApplication::processEvents();
    QCOMPARE(finished.count(), 1);
    module.answer(module.reports.at(1).number, ReloadResult::NotNeeded);
    QCoreApplication::processEvents();
    QCOMPARE(finished.count(), 2);
    QCOMPARE(finished.at(1).at(0).value<ApplyResult>().reload, ReloadResult::NotNeeded);
}

void ModuleTest::outsideAnswers()
{
    FakeModule module(hyprlandLike());
    OutsideCall call(module);
    const QSignalSpy finished(&call, &OutsideCall::finished);
    const auto say = [&module](std::uint64_t number, std::size_t values) {
        OutsideAnswer answer;
        answer.number = number;
        answer.known = true;
        answer.values.resize(values);
        emit module.outsideAnswered(answer);
    };
    const auto last = [&finished] { return finished.last().at(0).value<OutsideAnswer>(); };

    say(0, 0); // nothing was asked
    call.ask({{.path = {"a"}}, {.path = {"b"}}});
    call.ask({{.path = {"c"}}}); // takes the place of the first one
    QCOMPARE(module.questions.size(), std::size_t{2});
    QVERIFY(module.questions[0].number != module.questions[1].number);
    say(module.questions[0].number, 2);
    QCoreApplication::processEvents();
    QCOMPARE(finished.count(), 0);
    say(module.questions[1].number, 1);
    say(module.questions[1].number, 1); // one too many
    QCOMPARE(finished.count(), 0);      // never from inside outsideAnswered()
    QCoreApplication::processEvents();
    QCOMPARE(finished.count(), 1);
    QVERIFY(last().known);

    // Not a value for each option: none of them counts.
    call.ask({{.path = {"c"}}});
    say(module.questions.back().number, 2);
    QCoreApplication::processEvents();
    QCOMPARE(finished.count(), 2);
    QVERIFY(!last().known);
    QVERIFY(last().values.empty());

    call.ask({{.path = {"c"}}});
    call.cancel();
    say(module.questions.back().number, 1);
    QCoreApplication::processEvents();
    QCOMPARE(finished.count(), 2);
}

void ModuleTest::noOutsideAnswer()
{
    FakeModule module(hyprlandLike());
    OutsideCall call(module);
    call.setTimeout(std::chrono::milliseconds(1));
    QSignalSpy finished(&call, &OutsideCall::finished);
    call.ask({{.path = {"a"}}});
    QVERIFY(finished.wait(10'000));
    QCOMPARE(finished.count(), 1);
    QVERIFY(!finished.at(0).at(0).value<OutsideAnswer>().known);
}

std::vector<StoredValue> oneValue()
{
    std::vector<StoredValue> values(1);
    values.front().path = {"size"};
    values.front().value = json::Value::fromInteger(3);
    return values;
}

void ModuleTest::aTrialAndItsEnd()
{
    FakeModule module(hyprlandLike());
    TrialCall call(module);
    const QSignalSpy started(&call, &TrialCall::started);
    const QSignalSpy ended(&call, &TrialCall::ended);
    emit module.tried(0, true); // nothing was asked
    emit module.trialEnded(0, true);

    call.start(oneValue());
    QCOMPARE(module.trials.size(), std::size_t{1});
    QCOMPARE(module.trials[0].values, std::vector<std::string>{"size = 3"});
    const std::uint64_t first = module.trials[0].number;
    emit module.tried(first + 1, true);  // of another one
    emit module.trialEnded(first, true); // nobody asked for that yet
    emit module.tried(first, true);
    emit module.tried(first, false); // one too many
    QCOMPARE(started.count(), 0);    // never from inside tried()
    QCoreApplication::processEvents();
    QCOMPARE(ended.count(), 0);
    QCOMPARE(started.count(), 1);
    QCOMPARE(started.last().at(0).toBool(), true);

    call.end();
    QCOMPARE(module.endedTrials, std::vector<std::uint64_t>{first});
    emit module.trialEnded(first, false);
    emit module.trialEnded(first, true); // one too many
    QCOMPARE(ended.count(), 0);
    QCoreApplication::processEvents();
    QCOMPARE(ended.count(), 1);
    QCOMPARE(ended.last().at(0).toBool(), false);

    call.start({});
    QVERIFY(module.trials.at(1).number != first);
    QVERIFY(module.trials.at(1).values.empty());
    emit module.tried(module.trials.at(1).number, false);
    QCoreApplication::processEvents();
    QCOMPARE(started.count(), 2);
    QCOMPARE(started.last().at(0).toBool(), false);
}

void ModuleTest::noAnswerToATrial()
{
    FakeModule module(hyprlandLike());
    TrialCall call(module);
    call.setTimeout(std::chrono::milliseconds(1));
    QSignalSpy started(&call, &TrialCall::started);
    QSignalSpy ended(&call, &TrialCall::ended);
    call.start(oneValue());
    QVERIFY(started.wait(10'000));
    QCOMPARE(started.last().at(0).toBool(), false);
    call.end();
    QVERIFY(ended.wait(10'000));
    QCOMPARE(ended.last().at(0).toBool(), false);
    // Too late.
    emit module.tried(module.trials.at(0).number, true);
    emit module.trialEnded(module.trials.at(0).number, true);
    QCoreApplication::processEvents();
    QCOMPARE(started.count(), 1);
    QCOMPARE(ended.count(), 1);
}

// The default of the interface: it says that it can't, and that there is nothing to take back.
void ModuleTest::aModuleThatCannotTry()
{
    class Simple : public Module
    {
      public:
        [[nodiscard]] const ModuleInfo &info() const override { return m_info; }
        void apply(const SaveReport & /*report*/) override {}

      private:
        ModuleInfo m_info = hyprlandLike();
    };
    Simple module;
    TrialCall call(module);
    const QSignalSpy started(&call, &TrialCall::started);
    const QSignalSpy ended(&call, &TrialCall::ended);
    call.start(oneValue());
    QCOMPARE(started.count(), 0);
    QTRY_COMPARE(started.count(), 1);
    QCOMPARE(started.last().at(0).toBool(), false);
    call.end();
    QCOMPARE(ended.count(), 0);
    QTRY_COMPARE(ended.count(), 1);
    QCOMPARE(ended.last().at(0).toBool(), true);
}

} // namespace

QTEST_GUILESS_MAIN(ModuleTest)
#include "tst_module.moc"
