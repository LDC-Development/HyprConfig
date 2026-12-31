// Tests for reading, saving and undoing the files of a target (core/targetstore.h), and for what
// the app remembers of its own files (core/ownstate.h).
//
// Every test works in a new temporary folder, which holds the target's files and the app's state.
// The target is made up. It has a file of its own, one more for each monitor, and the same again
// for files that only HyprConfig writes.

#include "core/atomicfile.h"
#include "core/backupstore.h"
#include "core/issue.h"
#include "core/json.h"
#include "core/luawriter.h"
#include "core/module.h"
#include "core/optionvalues.h"
#include "core/ownstate.h"
#include "core/schemabindings.h"
#include "core/schemaloader.h"
#include "core/schemasyntax.h"
#include "core/targetedit.h"
#include "core/targetfile.h"
#include "core/targetstore.h"
#include "fakemodule.h"
#include "largewrites.h"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <QTemporaryDir>
#include <QTest>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <unistd.h>
#include <utility>
#include <variant>
#include <vector>

using namespace hyprconfig::core;
namespace fs = std::filesystem;

namespace {

using schema::FileFormat;
using schema::MonitorsIn;
using schema::Scope;
using Codes = std::vector<IssueCode>;
using Settings = std::map<std::string, std::string>; // "option" or "option@monitor", and its JSON

constexpr std::string_view kSchema = R"j({
  "hyprconfigSchema": 1,
  "target": "test_shell",
  "title": "Test",
  "versions": { "min": "1.0.0", "max": null },
  "groups": [ { "id": "all", "title": "All", "sections": [ { "id": "main", "options": [
    "size", "slow", "old", "gap", "tint", "newer", "rule", "run", "things", "secret"
  ] } ] } ],
  "options": {
    "size": {
      "type": "integer", "default": 1, "maximum": 9, "title": "Size",
      "x-scopes": ["global", "monitor"]
    },
    "slow": { "type": "boolean", "default": false, "title": "Slow", "x-apply": "restart" },
    "old": { "type": "boolean", "default": false, "title": "Old", "x-apply": "reload" },
    "gap": {
      "type": "integer", "default": 1, "maximum": 9, "title": "Gap",
      "x-scopes": ["global", "monitor"]
    },
    "tint": { "type": "string", "format": "color", "default": "#000000FF", "title": "Tint" },
    "newer": { "type": "integer", "default": 1, "title": "Newer", "x-since": "2.0.0" },
    "rule": {
      "type": "object", "default": {}, "title": "Rule", "x-order": ["on", "level", "run"], "properties": {
        "on": { "type": "boolean", "title": "On" },
        "level": { "type": "integer", "title": "Level" },
        "run": { "type": "string", "title": "Run", "x-executes": true }
      }
    },
    "run": { "type": "string", "default": "", "title": "Run", "x-executes": true },
    "things": {
      "type": "array", "maxItems": 3, "default": [], "title": "Things", "items": { "type": "string" }
    },
    "secret": { "type": "string", "default": "", "title": "Secret", "x-sensitive": true }
  },
  "storage": {
    "bindings": {
      "size": {
        "global": { "location": "main", "path": ["panel", "size"] },
        "monitor": { "location": "main_monitor", "path": ["panel", "size"] }
      },
      "slow": { "global": { "location": "main", "path": ["slow"] } },
      "old": { "global": { "location": "main", "path": ["old"] } },
      "gap": {
        "global": { "location": "own", "path": ["general", "gap"] },
        "monitor": { "location": "own_monitor", "path": ["gap"] }
      },
      "tint": {
        "global": { "location": "own", "path": ["general", "tint"] }, "colorEncoding": "hypr_rgba"
      },
      "newer": { "global": { "location": "own", "path": ["newer"] } },
      "rule": { "global": { "location": "own", "path": ["rule"] } },
      "run": { "global": { "location": "own", "path": ["run"] } },
      "things": { "global": { "location": "own", "path": ["things"] } },
      "secret": { "global": { "location": "own", "path": ["secret"] } }
    }
  }
})j";

// For a target that keeps the values of all monitors in its one file.
constexpr std::string_view kKeysSchema = R"j({
  "hyprconfigSchema": 1,
  "target": "test_shell",
  "title": "Test",
  "versions": { "min": "1.0.0", "max": null },
  "groups": [ { "id": "all", "title": "All", "sections": [ { "id": "main", "options": ["size"] } ] } ],
  "options": {
    "size": {
      "type": "integer", "default": 1, "title": "Size", "x-scopes": ["global", "monitor"]
    }
  },
  "storage": {
    "bindings": {
      "size": {
        "global": { "location": "main", "path": ["size"] },
        "monitor": { "location": "main_monitor", "path": ["monitors", "{monitor}", "size"] }
      }
    }
  }
})j";

// Colors, as JSON. Not written where they are used: moc cannot read a raw string that starts with a
// `#` inside a call.
constexpr std::string_view kTint = "\"#11223344\"";
constexpr std::string_view kOtherTint = "\"#AABBCCDD\"";

const schema::Locations &testLocations()
{
    static const std::optional<schema::Locations> locations = schema::makeLocations({
        {.id = "main", .pathRoot = "main"},
        {
            .id = "main_monitor",
            .scope = Scope::Monitor,
            .pathRoot = "main_monitor",
            .monitorsIn = MonitorsIn::Files,
        },
        {.id = "own", .format = FileFormat::Lua, .pathRoot = "own"},
        {
            .id = "own_monitor",
            .format = FileFormat::Lua,
            .scope = Scope::Monitor,
            .pathRoot = "own_monitor",
            .monitorsIn = MonitorsIn::Files,
        },
    });
    if (!locations.has_value()) {
        qFatal("the test's locations are not valid");
    }
    return *locations;
}

const schema::SchemaFile &testSchema()
{
    static const auto result = schema::parseSchemaFile(kSchema, "test_shell", testLocations());
    const auto *schema = std::get_if<schema::SchemaFile>(&result);
    if (schema == nullptr) {
        qFatal("the test's schema is not valid");
    }
    return *schema;
}

std::size_t indexOf(std::string_view id)
{
    const auto &options = testSchema().catalog.options;
    const auto found = std::ranges::find(options, id, &schema::Option::id);
    if (found == options.end()) {
        qFatal("no such option: %s", std::string(id).c_str());
    }
    return static_cast<std::size_t>(found - options.begin());
}

json::Value parsed(std::string_view text)
{
    auto result = json::parse(text, configFileLimits);
    auto *value = std::get_if<json::Value>(&result);
    if (value == nullptr) {
        qFatal("the test's JSON is not valid: %s", std::string(text).c_str());
    }
    return std::move(*value);
}

// `value` is JSON, empty for a reset.
ValueChange change(std::string_view id, std::string_view value, std::string_view monitor = {})
{
    return {
        .option = indexOf(id),
        .monitor = std::string(monitor),
        .value = value.empty() ? nullptr : std::make_shared<const json::Value>(parsed(value)),
    };
}

std::string contentOf(const fs::path &path)
{
    auto read = json::readFile(path, std::size_t{64} * 1024 * 1024);
    const auto *bytes = std::get_if<std::string>(&read);
    return bytes != nullptr ? *bytes : std::string("<none>");
}

bool has(std::string_view text, std::string_view part)
{
    return text.find(part) != std::string_view::npos;
}

void put(const fs::path &path, std::string_view bytes)
{
    fs::create_directories(path.parent_path());
    QVERIFY(writeFileAtomically(path, bytes));
}

// Its own files are Lua, and it can be told to have no text for them.
class TestModule : public FakeModule
{
  public:
    using FakeModule::FakeModule;

    [[nodiscard]] std::optional<std::string>
    render(const fs::path &path, std::span<const StoredValue> values) const override
    {
        if (!onlyPath.empty() && path != onlyPath) {
            return std::nullopt;
        }
        const auto table = luaTable(values);
        return hasText && table.has_value()
                   ? std::optional("-- test\nset(" + *table + ")\n" + std::string(padding, '\n'))
                   : std::nullopt;
    }

    [[nodiscard]] std::vector<std::optional<RenderedItem>>
    itemsAt(const fs::path &path, std::span<const StoredValue> values,
            std::span<const std::size_t> lines) const override
    {
        askedAbout.push_back(path);
        return FakeModule::itemsAt(path, values, lines);
    }

    mutable std::vector<fs::path> askedAbout; // the file of each call of itemsAt()
    bool hasText = true;
    std::size_t padding = 0; // more bytes at the end of the text
    fs::path onlyPath;       // when set, there is a text for no other path
};

// A value for a comparison. What a group holds is not shown.
std::string shown(const json::Value &value)
{
    if (value.kind() == json::Kind::String) {
        return std::string(value.string());
    }
    if (value.kind() == json::Kind::Boolean) {
        return value.boolean() ? "true" : "false";
    }
    const auto number = value.integer();
    return number.has_value() ? std::to_string(*number) : "{}";
}

constexpr schema::Version kFirst{.major = 1, .minor = 0, .patch = 0};
constexpr schema::Version kSecond{.major = 2, .minor = 0, .patch = 0};

class TestTargetStore : public QObject
{
    Q_OBJECT

    std::unique_ptr<QTemporaryDir> m_folder;
    fs::path m_config;
    fs::path m_state;
    fs::path m_main;       // the target's file
    fs::path m_monitor;    // its file for DP-1
    fs::path m_own;        // the file HyprConfig writes
    fs::path m_ownMonitor; // the one for DP-1
    fs::path m_ownState;   // what the app remembers of m_own
    std::unique_ptr<TestModule> m_module;

    [[nodiscard]] TargetStore store(schema::Version version = kFirst) const
    {
        return {*m_module, testSchema(), version, m_state};
    }

    // What the files set, as the store has it.
    static Settings settingsOf(const TargetStore &store)
    {
        Settings result;
        for (const schema::SavedValue &value : store.values().values) {
            std::string name = testSchema().catalog.options[value.option].id;
            if (!value.monitor.empty()) {
                name += "@" + value.monitor;
            }
            result[name] = shown(value.value);
        }
        return result;
    }

    static Codes codesOf(const StoreResult &result)
    {
        Codes codes;
        for (const Issue &issue : result.issues) {
            codes.push_back(issue.code);
        }
        return codes;
    }

    static StoreResult save(TargetStore &store, const std::vector<ValueChange> &changes)
    {
        return store.save(changes);
    }

    // The same, and when it asks about a file of HyprConfig, the user says yes.
    static StoreResult saveWithYes(TargetStore &store, const std::vector<ValueChange> &changes)
    {
        StoreResult asked = store.save(changes);
        if (asked.outcome != StoreOutcome::NeedsConfirmation) {
            return asked;
        }
        store.acceptChangedOwnFile();
        return store.save(changes);
    }

    // Every file under the test's folder, with its content.
    [[nodiscard]] std::map<std::string, std::string> everything() const
    {
        std::map<std::string, std::string> files;
        const fs::path root = m_folder->path().toStdString();
        for (const auto &entry : fs::recursive_directory_iterator(root)) {
            if (entry.is_regular_file()) {
                files[entry.path().string()] = contentOf(entry.path());
            }
        }
        return files;
    }

  private slots:
    void init()
    {
        m_folder = std::make_unique<QTemporaryDir>();
        QVERIFY(m_folder->isValid());
        const fs::path root = m_folder->path().toStdString();
        m_config = root / "config" / "app";
        m_state = root / "state" / "hyprconfig";
        m_main = m_config / "shell.json";
        m_monitor = m_config / "monitors" / "DP-1" / "shell.json";
        m_own = m_config / "hyprconfig.lua";
        m_ownMonitor = m_config / "own" / "DP-1" / "hyprconfig.lua";
        m_ownState = m_state / "values" / "test_shell" / "own.json";
        m_module = std::make_unique<TestModule>(ModuleInfo{
            .id = "test_shell",
            .name = "Test",
            .versionCheck = {},
            .locations = testLocations(),
            .files =
                {
                    {.path = m_main, .fileName = {}, .owner = FileOwner::Target},
                    {
                        .path = m_config / "monitors",
                        .fileName = "shell.json",
                        .owner = FileOwner::Target,
                    },
                    {.path = m_own, .fileName = {}, .owner = FileOwner::HyprConfig},
                    {
                        .path = m_config / "own",
                        .fileName = "hyprconfig.lua",
                        .owner = FileOwner::HyprConfig,
                    },
                },
        });
    }

    // ---- reading -------------------------------------------------------------------------------

    void readingCreatesNothing()
    {
        TargetStore files = store();
        QVERIFY(!files.isLoaded());
        QVERIFY(!files.load().has_value());
        QVERIFY(files.isLoaded());
        QVERIFY(settingsOf(files).empty());
        QVERIFY(files.backups().empty());
        QVERIFY(everything().empty());
    }

    void everyFileIsRead()
    {
        put(m_main, R"({"panel": {"size": 3}, "slow": "yes"})");
        put(m_monitor, R"({"panel": {"size": 4}})");
        put(m_config / "monitors" / "bad name" / "shell.json", R"({"panel": {"size": 5}})");
        TargetStore files = store();
        QVERIFY(!files.load().has_value());
        // A value that is not valid is there too, for the user to see.
        QCOMPARE(settingsOf(files), (Settings{{"size", "3"}, {"size@DP-1", "4"}, {"slow", "yes"}}));
        QCOMPARE(files.values().unsupportedMonitors, std::vector<std::string>{"bad name"});
    }

    void aFileThatCannotBeReadStopsEverything()
    {
        put(m_main, R"({"panel": {"size": 3}})");
        put(m_monitor, "{");
        TargetStore files = store();
        const auto problem = files.load();
        if (!problem.has_value()) {
            QFAIL("the broken file was read");
        }
        QCOMPARE(problem->code, IssueCode::ParseFailed);
        QVERIFY(problem->file == m_monitor);
        QVERIFY(files.problem().has_value());
        QVERIFY(!files.isLoaded());
        QVERIFY(settingsOf(files).empty());

        const auto before = everything();
        QCOMPARE(codesOf(save(files, {change("size", "5")})), Codes{IssueCode::TargetNotReady});
        QCOMPARE(everything(), before);

        put(m_monitor, "{}");
        QVERIFY(!files.load().has_value());
        QVERIFY(!files.problem().has_value());
        QCOMPARE(settingsOf(files), (Settings{{"size", "3"}}));
    }

    // ---- what other programs change ------------------------------------------------------------

    void nothingChanged()
    {
        put(m_main, R"({"panel": {"size": 3}})");
        TargetStore files = store();
        QVERIFY(!files.load().has_value());
        QCOMPARE(save(files, {change("gap", "2"), change("size", "4")}).outcome,
                 StoreOutcome::Done);
        put(m_main, contentOf(m_main));                         // the same again
        put(m_own, "-- changed");                               // for a save to find
        put(m_config / "monitors" / "DP-2" / "other.json", ""); // not a file of the target
        const OutsideChanges found = files.readChanged(std::vector{change("size", "5")});
        QVERIFY(found.read.empty());
        QVERIFY(found.waiting.empty());
        QCOMPARE(settingsOf(files), (Settings{{"gap", "2"}, {"size", "4"}}));
        QCOMPARE(codesOf(save(files, {change("gap", "3")})), Codes{IssueCode::OwnFileChanged});
        // Nor is what the app remembers of its own file read again.
        put(m_ownState, "{");
        QVERIFY(files.readChanged({}).read.empty());
        QVERIFY(files.isLoaded());
        QCOMPARE(settingsOf(files), (Settings{{"gap", "2"}, {"size", "4"}}));
    }

    void aChangedFileIsReadAgain()
    {
        put(m_main, R"({"panel": {"size": 3}})");
        TargetStore files = store();
        QVERIFY(!files.load().has_value());
        put(m_main, R"({"new": 1, "panel": {"size": 4}})");
        // The unsaved changes go to other files.
        const std::vector unsaved{change("gap", "2"), change("size", "7", "DP-1")};
        const OutsideChanges found = files.readChanged(unsaved);
        QCOMPARE(found.read, std::vector{m_main});
        QVERIFY(found.waiting.empty());
        QCOMPARE(settingsOf(files), (Settings{{"size", "4"}}));
        QVERIFY(files.readChanged(unsaved).read.empty());
        // A save starts from what is there now.
        QCOMPARE(save(files, {change("size", "5")}).outcome, StoreOutcome::Done);
        QVERIFY(parsed(contentOf(m_main)) == parsed(R"({"new": 1, "panel": {"size": 5}})"));
    }

    void aChangedFileWithUnsavedChangesWaits()
    {
        put(m_main, R"({"panel": {"size": 3}})");
        put(m_monitor, R"({"panel": {"size": 3}})");
        TargetStore files = store();
        QVERIFY(!files.load().has_value());
        const std::string other = R"({"panel": {"size": 4}})";
        put(m_main, other);
        put(m_monitor, other);
        const std::vector unsaved{change("size", "5")};
        const OutsideChanges found = files.readChanged(unsaved);
        QCOMPARE(found.read, std::vector{m_monitor});
        QCOMPARE(found.waiting, std::vector{m_main});
        QCOMPARE(settingsOf(files), (Settings{{"size", "3"}, {"size@DP-1", "4"}}));
        QCOMPARE(files.save(unsaved).outcome, StoreOutcome::ChangedOnDisk);
        QCOMPARE(contentOf(m_main), other);

        // One that can't be read waits too, and one that is as it was does not.
        put(m_main, "{");
        QCOMPARE(files.readChanged(unsaved).waiting, std::vector{m_main});
        QVERIFY(files.isLoaded());
        fs::remove(m_main);
        QCOMPARE(files.readChanged(unsaved).waiting, std::vector{m_main});
        put(m_main, R"({"panel": {"size": 3}})");
        QVERIFY(files.readChanged(unsaved).waiting.empty());
    }

    void filesOfMonitorsComeAndGo()
    {
        TargetStore files = store();
        QVERIFY(!files.load().has_value());
        put(m_monitor, R"({"panel": {"size": 4}})");
        put(m_config / "monitors" / "bad name" / "shell.json", "{}");
        const std::vector unsaved{change("size", "5", "DP-1")};
        QCOMPARE(files.readChanged(unsaved).waiting, std::vector{m_monitor});
        QVERIFY(settingsOf(files).empty());
        QCOMPARE(files.readChanged({}).read, std::vector{m_monitor});
        QCOMPARE(settingsOf(files), (Settings{{"size@DP-1", "4"}}));
        QCOMPARE(files.values().unsupportedMonitors, std::vector<std::string>{"bad name"});

        fs::remove_all(m_config / "monitors");
        QCOMPARE(files.readChanged(unsaved).waiting, std::vector{m_monitor});
        QCOMPARE(files.readChanged({}).read, std::vector{m_monitor});
        QVERIFY(settingsOf(files).empty());
        QVERIFY(files.values().unsupportedMonitors.empty());
        QVERIFY(files.readChanged({}).read.empty());
    }

    void aFileThatBreaksAndIsRepaired()
    {
        put(m_main, R"({"panel": {"size": 3}})");
        put(m_monitor, R"({"panel": {"size": 3}})");
        TargetStore files = store();
        QVERIFY(!files.load().has_value());
        put(m_main, R"({"panel": {"size": 4}})");
        put(m_monitor, "{");
        // Nothing is read, not even the file that is fine.
        QVERIFY(files.readChanged({}).read.empty());
        if (!files.problem().has_value()) {
            QFAIL("the broken file was read");
        }
        QVERIFY(files.problem()->file == m_monitor);
        QVERIFY(!files.isLoaded());
        QVERIFY(settingsOf(files).empty());
        QVERIFY(files.readChanged({}).read.empty());
        QVERIFY(files.problem().has_value());

        // Now both are, also with an unsaved change: no save could find it.
        fs::remove(m_monitor);
        const OutsideChanges found = files.readChanged(std::vector{change("size", "5")});
        QCOMPARE(found.read, (std::vector{m_main, m_monitor}));
        QVERIFY(found.waiting.empty());
        QVERIFY(!files.problem().has_value());
        QCOMPARE(settingsOf(files), (Settings{{"size", "4"}}));

        put(m_main, "{");
        QVERIFY(files.readChanged({}).read.empty());
        QVERIFY(!files.isLoaded());
        put(m_main, R"({"panel": {"size": 4}})");
        QVERIFY(files.readChanged({}).read.empty()); // as it was
        QVERIFY(files.isLoaded());
        QCOMPARE(settingsOf(files), (Settings{{"size", "4"}}));
    }

    void theFileOfAllMonitors()
    {
        const auto locations = schema::makeLocations({
            {.id = "main", .pathRoot = "main"},
            {
                .id = "main_monitor",
                .scope = Scope::Monitor,
                .pathRoot = "main",
                .monitorsIn = MonitorsIn::Keys,
            },
        });
        if (!locations.has_value()) {
            QFAIL("the test's locations are not valid");
        }
        const auto read = schema::parseSchemaFile(kKeysSchema, "test_shell", *locations);
        const auto *schema = std::get_if<schema::SchemaFile>(&read);
        QVERIFY(schema != nullptr);
        const LocationFile file{.path = m_main, .fileName = {}, .owner = FileOwner::Target};
        const TestModule module(ModuleInfo{
            .id = "test_shell",
            .name = "Test",
            .versionCheck = {},
            .locations = *locations,
            .files = {file, file},
        });
        put(m_main, R"({"size": 3})");
        TargetStore files(module, *schema, kFirst, m_state);
        QVERIFY(!files.load().has_value());
        QCOMPARE(files.placesToWatch(), std::vector{m_main});

        put(m_main, R"({"size": 4})");
        const std::vector unsaved{
            ValueChange{
                .option = 0,
                .monitor = "DP-1",
                .value = std::make_shared<const json::Value>(parsed("5")),
            },
        };
        QCOMPARE(files.readChanged(unsaved).waiting, std::vector{m_main});
        QCOMPARE(files.save(unsaved).outcome, StoreOutcome::ChangedOnDisk);
        QCOMPARE(files.readChanged({}).read, std::vector{m_main});
        QCOMPARE(files.save(unsaved).outcome, StoreOutcome::Done);
        QVERIFY(parsed(contentOf(m_main)) ==
                parsed(R"({"size": 4, "monitors": {"DP-1": {"size": 5}}})"));
    }

    // Also the app's own file, only for whether it can be written.
    void placesToWatch()
    {
        const TargetStore files = store();
        const fs::path monitors = m_config / "monitors";
        std::vector<fs::path> places = files.placesToWatch();
        const auto isThere = [&places](const fs::path &place) {
            return std::ranges::find(places, place) != places.end();
        };
        QCOMPARE(places.size(), std::size_t{4});
        QVERIFY(isThere(m_main) && isThere(monitors) && isThere(m_own));
        QVERIFY(!isThere(m_monitor));
        fs::create_directories(monitors / "DP-1");
        fs::create_directories(monitors / "bad name");
        places = files.placesToWatch();
        QCOMPARE(places.size(), std::size_t{5});
        QVERIFY(isThere(m_monitor));
    }

    // Only for looking at: whatever is in them, nothing of it is used.
    void theFilesThatTheAppWrites()
    {
        using State = GeneratedFile::State;
        const auto shownFiles = [](const TargetStore &files) {
            std::vector<std::pair<fs::path, State>> all;
            for (const GeneratedFile &file : files.generatedFiles()) {
                all.emplace_back(file.path, file.state);
            }
            return all;
        };
        using Files = std::vector<std::pair<fs::path, State>>;
        TargetStore files = store();
        QVERIFY(files.generatedFiles().empty());
        QVERIFY(!files.load().has_value());
        QCOMPARE(shownFiles(files), (Files{{m_own, State::Missing}}));

        QCOMPARE(save(files, {change("gap", "2"), change("gap", "3", "DP-1"), change("size", "4")})
                     .outcome,
                 StoreOutcome::Done);
        QCOMPARE(shownFiles(files),
                 (Files{{m_own, State::Written}, {m_ownMonitor, State::Written}}));
        QCOMPARE(files.generatedFiles().front().text, contentOf(m_own));
        QVERIFY(!files.generatedFiles().front().text.empty());

        // A new start of the app knows it again.
        TargetStore again = store();
        QVERIFY(!again.load().has_value());
        QCOMPARE(shownFiles(again), shownFiles(files));

        const std::string odd = "gap = 9 -- \xFF";
        put(m_own, odd);
        QCOMPARE(files.generatedFiles().front().state, State::Changed);
        QCOMPARE(files.generatedFiles().front().text, odd);
        QCOMPARE(settingsOf(files).at("gap"), "2");

        put(m_own, std::string(configFileLimits.maxBytes + 1, ' '));
        QCOMPARE(files.generatedFiles().front().state, State::Unreadable);
        QVERIFY(files.generatedFiles().front().text.empty());
        fs::remove(m_own);
        QCOMPARE(files.generatedFiles().front().state, State::Missing);
        fs::create_directories(m_own);
        QCOMPARE(files.generatedFiles().front().state, State::Unreadable);
    }

    // One that the app does not know, such as after copying the configuration to a new computer.
    void aGeneratedFileWithoutAState()
    {
        put(m_own, "set({})");
        TargetStore files = store();
        QVERIFY(!files.load().has_value());
        QCOMPARE(files.generatedFiles().front().state, GeneratedFile::State::Changed);
    }

    void aSensitiveValueInAGeneratedFile()
    {
        TargetStore files = store();
        QVERIFY(!files.load().has_value());
        QVERIFY(!files.generatedFiles().front().sensitive);
        QCOMPARE(save(files, {change("gap", "2")}).outcome, StoreOutcome::Done);
        QVERIFY(!files.generatedFiles().front().sensitive);
        QCOMPARE(save(files, {change("secret", "\"x\"")}).outcome, StoreOutcome::Done);
        QVERIFY(files.generatedFiles().front().sensitive);
        QCOMPARE(save(files, {change("secret", "")}).outcome, StoreOutcome::Done);
        QVERIFY(!files.generatedFiles().front().sensitive);
    }

    // ---- saving --------------------------------------------------------------------------------

    void theFirstSaveMakesTheFile()
    {
        TargetStore files = store();
        QVERIFY(!files.load().has_value());
        const StoreResult result = save(files, {change("size", "5")});
        QCOMPARE(result.outcome, StoreOutcome::Done);
        QVERIFY(result.issues.empty());
        QVERIFY(parsed(contentOf(m_main)) == parsed(R"({"panel": {"size": 5}})"));
        QCOMPARE(settingsOf(files), (Settings{{"size", "5"}}));

        QCOMPARE(result.report.files.size(), std::size_t{1});
        QVERIFY(result.report.files.front().path == m_main);
        QCOMPARE(result.report.files.front().location, std::size_t{0});
        QCOMPARE(result.report.files.front().change, FileChange::Created);
        QVERIFY(result.report.newFolders ==
                (std::vector<fs::path>{m_config.parent_path(), m_config}));
        QVERIFY(!result.report.needsReload);
        QVERIFY(result.needRestart.empty());

        const auto backups = files.backups();
        QCOMPARE(backups.size(), std::size_t{1});
        QCOMPARE(backups.front().id, result.backupId);
        QVERIFY(!backups.front().files.front().existed);
        QVERIFY(!fs::exists(m_own));
    }

    void theRestOfTheFileStays()
    {
        put(m_main, R"({"other": [1, {"a": null}], "panel": {"size": 3, "more": "x"}})");
        fs::permissions(m_main, fs::perms::owner_read | fs::perms::owner_write);
        TargetStore files = store();
        QVERIFY(!files.load().has_value());
        const StoreResult result = save(files, {change("size", "5")});
        QCOMPARE(result.outcome, StoreOutcome::Done);
        QCOMPARE(result.report.files.front().change, FileChange::Replaced);
        QVERIFY(result.report.newFolders.empty());
        QVERIFY(parsed(contentOf(m_main)) ==
                parsed(R"({"other": [1, {"a": null}], "panel": {"size": 5, "more": "x"}})"));
        QVERIFY(fs::status(m_main).permissions() ==
                (fs::perms::owner_read | fs::perms::owner_write));

        // The next one is made from what is there now, not from what was read first.
        QCOMPARE(save(files, {change("size", "")}).outcome, StoreOutcome::Done);
        QVERIFY(parsed(contentOf(m_main)) ==
                parsed(R"({"other": [1, {"a": null}], "panel": {"more": "x"}})"));
    }

    void aMonitorGetsAFileOfItsOwn()
    {
        put(m_main, "{}");
        TargetStore files = store();
        QVERIFY(!files.load().has_value());
        const StoreResult result = save(files, {change("size", "7", "DP-1")});
        QCOMPARE(result.outcome, StoreOutcome::Done);
        QVERIFY(parsed(contentOf(m_monitor)) == parsed(R"({"panel": {"size": 7}})"));
        QCOMPARE(contentOf(m_main), std::string("{}"));
        QCOMPARE(result.report.files.size(), std::size_t{1});
        QCOMPARE(result.report.files.front().monitor, std::string("DP-1"));
        QCOMPARE(result.report.files.front().location, std::size_t{1});
        QCOMPARE(settingsOf(files), (Settings{{"size@DP-1", "7"}}));

        // The folders stay new for as long as the app runs.
        const std::vector<fs::path> folders = {m_config / "monitors", m_monitor.parent_path()};
        QVERIFY(result.report.newFolders == folders);
        QVERIFY(save(files, {change("size", "8", "DP-1")}).report.newFolders == folders);
    }

    void onlyWhatChangedIsWritten()
    {
        put(m_main, R"({"panel":{"size":3}})");
        TargetStore files = store();
        QVERIFY(!files.load().has_value());
        const auto before = everything();
        const std::vector<std::vector<ValueChange>> nothing = {
            {},
            {change("size", "3")},
            {change("slow", ""), change("gap", ""), change("size", "", "DP-1")},
        };
        for (const auto &changes : nothing) {
            const StoreResult result = save(files, changes);
            QCOMPARE(result.outcome, StoreOutcome::Done);
            QVERIFY(result.report.files.empty());
            QVERIFY(result.backupId.empty());
            QCOMPARE(everything(), before);
        }
    }

    void whatTheTargetHasToDo()
    {
        TargetStore files = store();
        QVERIFY(!files.load().has_value());
        StoreResult result = save(files, {change("slow", "true"), change("size", "2")});
        QVERIFY(!result.report.needsReload);
        QCOMPARE(result.needRestart, std::vector<std::size_t>{indexOf("slow")});
        result = save(files, {change("old", "true")});
        QVERIFY(result.report.needsReload);
        QVERIFY(result.needRestart.empty());

        // The same for an undo, which knows only the values.
        result = files.restore(result.backupId);
        QVERIFY(result.report.needsReload);
        QVERIFY(result.needRestart.empty());
        result = files.restore(files.backups().back().id);
        QVERIFY(!result.report.needsReload);
        QCOMPARE(result.needRestart, std::vector<std::size_t>{indexOf("slow")});
    }

    void whatChangedInEachFile()
    {
        put(m_main, R"({"old": true, "panel": {"size": 3}})");
        TargetStore files = store();
        QVERIFY(!files.load().has_value());
        using Changed = std::vector<ChangedOption>;
        const std::size_t size = indexOf("size");
        const std::size_t gap = indexOf("gap");
        StoreResult result = save(files, {
                                             change("gap", "2"),
                                             change("size", "5", "DP-1"),
                                             change("size", ""),
                                             change("old", "true"), // as it was
                                         });
        QVERIFY(result.changed == (Changed{{size, m_main}, {size, m_monitor}, {gap, m_own}}));
        // The paths are those of the report.
        for (const ChangedOption &changed : result.changed) {
            QVERIFY(std::ranges::find(result.report.files, changed.file, &WrittenFile::path) !=
                    result.report.files.end());
        }

        // An undo, and the undo of it.
        result = files.restore(result.backupId);
        QCOMPARE(result.outcome, StoreOutcome::Done);
        QVERIFY(result.changed == (Changed{{size, m_main}, {size, m_monitor}, {gap, m_own}}));
        result = files.restore(result.backupId);
        QCOMPARE(result.changed.size(), std::size_t{3});

        // Nothing changes when nothing is written, or when it can't be.
        QVERIFY(save(files, {change("gap", "2")}).changed.empty());
        QVERIFY(save(files, {change("gap", "100")}).changed.empty());
    }

    void aRefusedChangeStopsTheWholeSave()
    {
        TargetStore files = store();
        QVERIFY(!files.load().has_value());
        const StoreResult result = save(files, {
                                                   change("gap", "2"),
                                                   change("size", "10"),
                                                   change("slow", "true", "DP-1"),
                                                   change("run", R"("ls")"),
                                                   change("size", "3", "../x"),
                                               });
        QCOMPARE(result.outcome, StoreOutcome::Failed);
        Codes codes = codesOf(result);
        std::ranges::sort(codes);
        Codes expected = {
            IssueCode::AboveMaximum,
            IssueCode::NotInScope,
            IssueCode::Command,
            IssueCode::UnsupportedMonitor,
        };
        std::ranges::sort(expected);
        QCOMPARE(codes, expected);
        QVERIFY(std::ranges::none_of(result.issues,
                                     [](const Issue &issue) { return issue.optionId.empty(); }));
        QVERIFY(everything().empty());
    }

    // ---- files that another program changed ----------------------------------------------------

    void aChangedFileIsNotOverwritten()
    {
        put(m_main, R"({"panel": {"size": 3}})");
        TargetStore files = store();
        QVERIFY(!files.load().has_value());
        put(m_main, R"({"panel": {"size": 3}, "slow": true})");
        const auto before = everything();

        // Not even the other file of the same save.
        const std::vector<ValueChange> changes = {change("size", "5"), change("gap", "2")};
        const StoreResult result = files.save(changes);
        QCOMPARE(result.outcome, StoreOutcome::ChangedOnDisk);
        QCOMPARE(codesOf(result), Codes{IssueCode::ChangedOnDisk});
        QVERIFY(result.file == m_main);
        QVERIFY(result.backupId.empty());
        QCOMPARE(everything(), before);

        QVERIFY(!files.load().has_value());
        QCOMPARE(files.save(changes).outcome, StoreOutcome::Done);
        QVERIFY(parsed(contentOf(m_main)) == parsed(R"({"panel": {"size": 5}, "slow": true})"));
        QVERIFY(fs::exists(m_own));
    }

    void aFileThatCameOrWentIsAChange()
    {
        TargetStore files = store();
        QVERIFY(!files.load().has_value());
        put(m_monitor, "{}");
        QCOMPARE(save(files, {change("size", "5", "DP-1")}).outcome, StoreOutcome::ChangedOnDisk);
        QVERIFY(!files.load().has_value());
        fs::remove(m_monitor);
        QCOMPARE(save(files, {change("size", "5", "DP-1")}).outcome, StoreOutcome::ChangedOnDisk);
        QVERIFY(!fs::exists(m_monitor));
        // The files that this save does not write do not matter.
        QCOMPARE(save(files, {change("size", "5")}).outcome, StoreOutcome::Done);
    }

    void aFileThatBrokeIsNotOverwritten()
    {
        put(m_main, "{}");
        TargetStore files = store();
        QVERIFY(!files.load().has_value());
        put(m_main, "{,}");
        const StoreResult result = save(files, {change("size", "5")});
        QCOMPARE(result.outcome, StoreOutcome::Failed);
        QCOMPARE(codesOf(result), Codes{IssueCode::ParseFailed});
        QVERIFY(result.file == m_main);
        QCOMPARE(contentOf(m_main), std::string("{,}"));
        QVERIFY(files.backups().empty());
    }

    // ---- when something fails ------------------------------------------------------------------

    void withoutABackupNothingIsWritten()
    {
        put(m_main, "{}");
        put(m_state / "backups", "a file in place of the folder");
        TargetStore files = store();
        QVERIFY(!files.load().has_value());
        const auto before = everything();
        const StoreResult result = save(files, {change("size", "5"), change("gap", "2")});
        QCOMPARE(result.outcome, StoreOutcome::Failed);
        QCOMPARE(codesOf(result), Codes{IssueCode::BackupFailed});
        QCOMPARE(everything(), before);
        QVERIFY(settingsOf(files).empty());
    }

    void aFailedWriteIsPutBack()
    {
        put(m_main, R"({ "panel": {"size": 3} })");
        TargetStore files = store();
        QVERIFY(!files.load().has_value());
        QCOMPARE(save(files, {change("gap", "2")}).outcome, StoreOutcome::Done);
        const std::string own = contentOf(m_own);
        const std::string state = contentOf(m_ownState);
        // The last file to write has something in the way of its folder.
        put(m_config / "own", "a file in place of the folder");

        const std::vector<ValueChange> changes = {
            change("size", "5"),
            change("gap", "3"),
            change("gap", "4", "DP-1"),
        };
        const StoreResult result = files.save(changes);
        QCOMPARE(result.outcome, StoreOutcome::Failed);
        QCOMPARE(codesOf(result), Codes{IssueCode::WriteFailed});
        QVERIFY(result.file == m_ownMonitor);
        QVERIFY(!result.rollbackFailed);
        // Nothing changed, so there is nothing to undo: the newest backup is that of the first
        // save.
        QVERIFY(result.backupId.empty());
        QCOMPARE(files.backups().size(), std::size_t{1});
        QCOMPARE(contentOf(m_main), std::string(R"({ "panel": {"size": 3} })"));
        QCOMPARE(contentOf(m_own), own);
        QCOMPARE(contentOf(m_ownState), state);
        QVERIFY(!fs::exists(m_state / "values" / "test_shell" / "own_monitor" / "DP-1" /
                            "values.json"));
        QCOMPARE(settingsOf(files), (Settings{{"gap", "2"}, {"size", "3"}}));

        // The user can fix it and save the same changes.
        fs::remove(m_config / "own");
        QCOMPARE(files.save(changes).outcome, StoreOutcome::Done);
        QCOMPARE(settingsOf(files), (Settings{{"gap", "3"}, {"gap@DP-1", "4"}, {"size", "5"}}));
    }

    // As when Home Manager made the configuration. Nothing was written, so there is nothing to put
    // back, and that is no second failure.
    void aFolderThatCannotBeWritten()
    {
        if (geteuid() == 0) {
            QSKIP("root can write everywhere");
        }
        put(m_main, "{}");
        TargetStore files = store();
        QVERIFY(!files.load().has_value());
        fs::permissions(m_config, fs::perms::owner_read | fs::perms::owner_exec);
        const StoreResult result = save(files, {change("size", "5"), change("gap", "2")});
        fs::permissions(m_config, fs::perms::owner_all);
        QCOMPARE(codesOf(result), Codes{IssueCode::FileReadOnly});
        QVERIFY(result.file == m_main);
        QVERIFY(!result.rollbackFailed);
        QVERIFY(files.backups().empty());
        QCOMPARE(contentOf(m_main), std::string("{}"));
    }

    void readOnlyFiles()
    {
        if (geteuid() == 0) {
            QSKIP("root can write everywhere");
        }
        const std::size_t size = indexOf("size");
        const std::size_t gap = indexOf("gap");
        // The file is a link to one that no program may change, as with NixOS.
        const fs::path real = m_state.parent_path() / "nix" / "shell.json";
        put(real, R"({"size": 3})");
        fs::create_directories(m_config);
        fs::create_symlink(real, m_main);
        fs::permissions(real, fs::perms::owner_read);
        TargetStore files = store();
        QVERIFY(!files.load().has_value());
        QVERIFY(files.isReadOnly(size, ""));
        QVERIFY(!files.isReadOnly(size, "DP-1") && !files.isReadOnly(gap, ""));
        QVERIFY(files.readOnlyFiles() == std::vector<fs::path>{m_main});
        // Not the other file either.
        const StoreResult result = save(files, {change("size", "5"), change("gap", "2")});
        QCOMPARE(codesOf(result), Codes{IssueCode::FileReadOnly});
        QVERIFY(result.file == m_main);
        QVERIFY(files.backups().empty() && !fs::exists(m_own));
        QCOMPARE(save(files, {change("gap", "2")}).outcome, StoreOutcome::Done);

        // It can change at any time, and the next look at the files finds it.
        fs::permissions(real, fs::perms::owner_all);
        QVERIFY(files.isReadOnly(size, ""));
        QVERIFY(files.readChanged({}).read.empty());
        QVERIFY(!files.isReadOnly(size, "") && files.readOnlyFiles().empty());
        QCOMPARE(save(files, {change("size", "5")}).outcome, StoreOutcome::Done);

        // An undo would write it too.
        const std::string backup = files.backups().front().id;
        fs::permissions(real.parent_path(), fs::perms::owner_read | fs::perms::owner_exec);
        const StoreResult undone = files.restore(backup);
        const std::string after = contentOf(real);
        fs::permissions(real.parent_path(), fs::perms::owner_all);
        QCOMPARE(codesOf(undone), Codes{IssueCode::FileReadOnly});
        QCOMPARE(after, contentOf(m_main));
        QCOMPARE(files.restore(backup).outcome, StoreOutcome::Done);
    }

    // The folder counts for a file that is not there.
    void aFolderThatTakesNoNewFile()
    {
        if (geteuid() == 0) {
            QSKIP("root can write everywhere");
        }
        fs::create_directories(m_config);
        fs::permissions(m_config, fs::perms::owner_read | fs::perms::owner_exec);
        TargetStore files = store();
        const bool problem = files.load().has_value();
        const std::size_t size = indexOf("size");
        const bool all = files.isReadOnly(size, "") && files.isReadOnly(size, "DP-1");
        const std::vector<fs::path> listed = files.readOnlyFiles();
        fs::permissions(m_config, fs::perms::owner_all);
        QVERIFY(!problem && all);
        QVERIFY(std::ranges::find(listed, m_main) != listed.end());
    }

    void aFileThatCannotBePutBackIsSaid()
    {
        put(m_main, "{}");
        const auto now = std::chrono::system_clock::time_point(std::chrono::seconds(1));
        const fs::path backups = m_state / "backups" / "test_shell";
        TargetStore files(*m_module, testSchema(), kFirst, m_state, [now] { return now; });
        QVERIFY(!files.load().has_value());
        // The second file is too large for the limit that this sets, and at that moment the backup
        // goes away.
        m_module->padding = std::size_t{128} * 1024;
        const LargeWrites large(std::size_t{64} * 1024, backups / "19700101T000001.000Z",
                                backups / "gone");
        const StoreResult result = save(files, {change("size", "5"), change("gap", "4")});
        QCOMPARE(codesOf(result), Codes{IssueCode::WriteFailed});
        QVERIFY(result.file == m_own);
        QVERIFY(result.rollbackFailed);
        QCOMPARE(result.backupId, std::string("19700101T000001.000Z"));
        QVERIFY(fs::exists(backups / "gone"));
        QVERIFY(parsed(contentOf(m_main)) == parsed(R"({"panel": {"size": 5}})"));
    }

    void aFailureKeepsEveryBackup_data()
    {
        QTest::addColumn<bool>("undo");
        QTest::addColumn<bool>("half"); // the files that were written can't be put back
        QTest::newRow("save") << false << false;
        QTest::newRow("save, half written") << false << true;
        QTest::newRow("undo") << true << false;
        QTest::newRow("undo, half written") << true << true;
    }

    // The next backup makes one too many. The oldest one only goes once the files are written: it
    // can be the one that the user is going back to.
    void aFailureKeepsEveryBackup()
    {
        QFETCH(const bool, undo);
        QFETCH(const bool, half);
        const auto now = std::chrono::system_clock::time_point(std::chrono::seconds(1));
        const fs::path backups = m_state / "backups" / "test_shell";
        TargetStore files(*m_module, testSchema(), kFirst, m_state, [now] { return now; });
        QVERIFY(!files.load().has_value());
        const std::vector large{change("size", "5"), change("gap", "4")};
        const std::vector small{change("size", "6"), change("gap", "3")};
        m_module->padding = std::size_t{128} * 1024;
        QCOMPARE(save(files, large).outcome, StoreOutcome::Done);
        m_module->padding = 0;
        for (std::size_t i = 0; i < kDefaultBackupsKept; ++i) {
            const std::string value = std::to_string((i % 2) + 1);
            QCOMPARE(save(files, {change("size", value), change("gap", value)}).outcome,
                     StoreOutcome::Done);
        }
        const auto idsOf = [](const std::vector<BackupInfo> &all) {
            std::vector<std::string> ids;
            ids.reserve(all.size());
            std::ranges::transform(all, std::back_inserter(ids), &BackupInfo::id);
            return ids;
        };
        const std::vector<std::string> before = idsOf(files.backups());
        QCOMPARE(before.size(), kDefaultBackupsKept + 1); // with the first one of all
        const std::string &oldest = before[before.size() - 2];
        const Settings settings = settingsOf(files);

        m_module->padding = std::size_t{128} * 1024;
        {
            const LargeWrites limit(std::size_t{64} * 1024,
                                    half ? backups / "19700101T000001.000Z-52" : backups / "none",
                                    backups / "gone");
            const StoreResult result = undo ? files.restore(oldest) : save(files, large);
            QCOMPARE(codesOf(result), Codes{IssueCode::WriteFailed});
            QCOMPARE(result.rollbackFailed, half);
        }
        QCOMPARE(fs::exists(backups / "gone"), half);
        QCOMPARE(idsOf(files.backups()), before);

        // Then it works, and the oldest one goes.
        m_module->padding = 0;
        QVERIFY(!files.load().has_value());
        const StoreResult result = undo ? files.restore(oldest) : saveWithYes(files, small);
        QCOMPARE(result.outcome, StoreOutcome::Done);
        const std::vector<std::string> after = idsOf(files.backups());
        QCOMPARE(after.size(), kDefaultBackupsKept + 1);
        QCOMPARE(after.front(), result.backupId);
        QVERIFY(std::ranges::find(after, oldest) == after.end());
        QCOMPARE(after.back(), before.back());
        if (undo) {
            QCOMPARE(settingsOf(files), (Settings{{"gap", "4"}, {"size", "5"}}));
        } else if (!half) {
            QVERIFY(settingsOf(files) != settings);
        }
    }

    void oneFileUnderTwoNamesIsNotWrittenTwice()
    {
        const fs::path other = m_config / "monitors" / "DP-2" / "shell.json";
        put(m_monitor, "{}");
        fs::create_directories(other.parent_path());
        fs::create_symlink(m_monitor, other);
        TargetStore files = store();
        QVERIFY(!files.load().has_value());
        const ValueChange first = change("size", "5", "DP-1");
        const ValueChange second = change("size", "6", "DP-2");
        const StoreResult both = save(files, {first, second});
        QCOMPARE(codesOf(both), Codes{IssueCode::WriteFailed});
        QVERIFY(both.file == other);
        QCOMPARE(contentOf(m_monitor), std::string("{}"));
        QVERIFY(files.backups().empty());

        // One at a time, the app sees that the other one changed too.
        QCOMPARE(save(files, {first}).outcome, StoreOutcome::Done);
        QCOMPARE(save(files, {second}).outcome, StoreOutcome::ChangedOnDisk);
        QVERIFY(!files.load().has_value());
        QCOMPARE(save(files, {second}).outcome, StoreOutcome::Done);
        QVERIFY(fs::is_symlink(other));
    }

    // The app's own state is never a link. Through one, a save would write a file of the user.
    void aStateThatIsALinkIsNotWritten()
    {
        TargetStore files = store();
        QVERIFY(!files.load().has_value());
        const StoreResult first = save(files, {change("gap", "2")});
        QCOMPARE(first.outcome, StoreOutcome::Done);
        // A backup that someone changed can name the state alone.
        const std::vector<fs::path> onlyState{m_ownState};
        const std::string changed = BackupStore(m_state / "backups" / "test_shell")
                                        .create(onlyState, BackupReason::Save)
                                        .id;
        QVERIFY(!changed.empty());
        const fs::path mine = m_config / "hyprland.lua";
        put(mine, "-- mine");
        fs::remove(m_ownState);
        fs::create_symlink(mine, m_ownState);

        QVERIFY(!files.load().has_value());
        const StoreResult result = save(files, {change("gap", "3")});
        QCOMPARE(codesOf(result), Codes{IssueCode::WriteFailed});
        QVERIFY(result.file == m_ownState);
        QCOMPARE(codesOf(files.restore(first.backupId)), Codes{IssueCode::WriteFailed});
        QCOMPARE(codesOf(files.restore(changed)), Codes{IssueCode::WriteFailed});
        QCOMPARE(contentOf(mine), std::string("-- mine"));
        QVERIFY(fs::is_symlink(m_ownState));
    }

    // In a file of HyprConfig, the whole option would be missing.
    void aValueThatIsPartlyWrongIsNotSaved()
    {
        put(m_ownState, R"({"format": 1, "sha256": "", "values": {"rule": {"on": 5}}})");
        TargetStore files = store();
        QVERIFY(!files.load().has_value());
        const StoreResult result = save(files, {change("rule", R"({"on": 5, "level": 2})")});
        QCOMPARE(result.outcome, StoreOutcome::Failed);
        QCOMPARE(codesOf(result), Codes{IssueCode::WrongType});
        QCOMPARE(result.issues.front().optionId, std::string("rule"));
        QVERIFY(!fs::exists(m_own));
        QCOMPARE(saveWithYes(files, {change("rule", R"({"on": true, "level": 2})")}).outcome,
                 StoreOutcome::Done);
        QVERIFY(has(contentOf(m_own), R"(["level"] = 2)"));
    }

    void aFileWithoutATextIsNotWritten()
    {
        TargetStore files = store();
        QVERIFY(!files.load().has_value());
        m_module->hasText = false;
        QCOMPARE(codesOf(save(files, {change("gap", "2")})), Codes{IssueCode::WriteFailed});
        QVERIFY(everything().empty());
    }

    // ---- files that HyprConfig owns ------------------------------------------------------------

    void theAppRemembersItsOwnValues()
    {
        TargetStore files = store();
        QVERIFY(!files.load().has_value());
        const StoreResult result =
            save(files, {change("gap", "2"), change("tint", kTint), change("gap", "3", "DP-1")});
        QCOMPARE(result.outcome, StoreOutcome::Done);
        const std::string text = contentOf(m_own);
        QVERIFY(has(text, "gap = 2"));
        QVERIFY(has(text, R"j("rgba(11223344)")j"));
        QVERIFY(has(contentOf(m_ownMonitor), "gap = 3"));

        // The state is the app's own business: not in the report, nor in the list of backups.
        QCOMPARE(result.report.files.size(), std::size_t{2});
        QVERIFY(result.report.files[0].path == m_own);
        QVERIFY(result.report.files[1].path == m_ownMonitor);
        QCOMPARE(files.backups().front().files.size(), std::size_t{2});
        QVERIFY(fs::status(m_ownState).permissions() ==
                (fs::perms::owner_read | fs::perms::owner_write));

        // The next start reads them from there, and never from the file.
        TargetStore next = store();
        QVERIFY(!next.load().has_value());
        const Settings all = {{"gap", "2"}, {"gap@DP-1", "3"}, {"tint", "#11223344"}};
        QCOMPARE(settingsOf(next), all);
        put(m_own, "something else");
        QVERIFY(!next.load().has_value());
        QCOMPARE(settingsOf(next), all);
    }

    void anOwnFileThatChangedIsAskedAbout_data()
    {
        QTest::addColumn<QString>("what");
        QTest::newRow("edited") << QStringLiteral("edited");
        QTest::newRow("deleted") << QStringLiteral("deleted");
        QTest::newRow("no state") << QStringLiteral("no state");
        QTest::newRow("broken state") << QStringLiteral("broken state");
        QTest::newRow("both gone but a broken state") << QStringLiteral("only broken state");
    }

    void anOwnFileThatChangedIsAskedAbout()
    {
        QFETCH(const QString, what);
        TargetStore files = store();
        QVERIFY(!files.load().has_value());
        QCOMPARE(save(files, {change("gap", "2")}).outcome, StoreOutcome::Done);
        if (what == QStringLiteral("edited")) {
            put(m_own, "-- mine");
        }
        if (what == QStringLiteral("deleted") || what == QStringLiteral("only broken state")) {
            fs::remove(m_own);
        }
        if (what == QStringLiteral("no state")) {
            fs::remove(m_ownState);
        }
        if (what.contains(QStringLiteral("broken state"))) {
            put(m_ownState, R"({"format": 2, "sha256": "", "values": {}})");
        }
        QVERIFY(!files.load().has_value());
        const std::string changed = contentOf(m_own);
        const auto before = everything();

        const std::vector<ValueChange> changes = {change("size", "5"), change("gap", "3")};
        const StoreResult asked = files.save(changes);
        QCOMPARE(asked.outcome, StoreOutcome::NeedsConfirmation);
        QCOMPARE(codesOf(asked), Codes{IssueCode::OwnFileChanged});
        QVERIFY(asked.file == m_own);
        QCOMPARE(everything(), before);

        files.acceptChangedOwnFile();
        const StoreResult saved = files.save(changes);
        QCOMPARE(saved.outcome, StoreOutcome::Done);
        QVERIFY(has(contentOf(m_own), "gap = 3"));

        // The yes was for that save only, and the backup has what was there.
        put(m_own, "-- again");
        QCOMPARE(save(files, {change("gap", "4")}).outcome, StoreOutcome::NeedsConfirmation);
        QCOMPARE(files.restore(saved.backupId).outcome, StoreOutcome::Done);
        if (changed != "<none>") {
            QCOMPARE(contentOf(m_own), changed);
        }
    }

    void aYesIsForOneVersionOfTheFile_data()
    {
        // What the user is asked about, and what is there later. <none> is no file.
        QTest::addColumn<QByteArray>("asked");
        QTest::addColumn<QByteArray>("later");
        const QByteArray large(static_cast<qsizetype>(configFileLimits.maxBytes + 1), ' ');
        QTest::newRow("edited again") << QByteArray("-- mine") << QByteArray("-- more");
        QTest::newRow("then deleted") << QByteArray("-- mine") << QByteArray("<none>");
        QTest::newRow("deleted, then made") << QByteArray("<none>") << QByteArray("-- mine");
        QTest::newRow("then too large") << QByteArray("-- mine") << large;
        QTest::newRow("too large, then larger") << large << (large + ' ');
        QTest::newRow("too large, then not") << large << QByteArray("-- mine");
    }

    // The user can agree, drop the changes, and edit the file by hand again.
    void aYesIsForOneVersionOfTheFile()
    {
        QFETCH(const QByteArray, asked);
        QFETCH(const QByteArray, later);
        const auto become = [this](const QByteArray &text) {
            fs::remove(m_own);
            if (text != "<none>") {
                put(m_own, text.toStdString());
            }
        };
        TargetStore files = store();
        QVERIFY(!files.load().has_value());
        QCOMPARE(save(files, {change("gap", "2")}).outcome, StoreOutcome::Done);

        become(asked);
        files.acceptChangedOwnFile(); // nobody was asked
        QCOMPARE(save(files, {change("gap", "3")}).outcome, StoreOutcome::NeedsConfirmation);
        files.acceptChangedOwnFile();

        become(later);
        const auto before = everything();
        QCOMPARE(save(files, {change("gap", "4")}).outcome, StoreOutcome::NeedsConfirmation);
        QCOMPARE(everything(), before);

        // Saying yes to the new one is enough, also for other changes.
        files.acceptChangedOwnFile();
        const StoreResult saved = save(files, {change("gap", "3")});
        QCOMPARE(saved.outcome, StoreOutcome::Done);
        QVERIFY(has(contentOf(m_own), "gap = 3"));
        // It was for that save only, even when the same version comes back.
        become(later);
        QCOMPARE(save(files, {change("gap", "4")}).outcome, StoreOutcome::NeedsConfirmation);
        QCOMPARE(files.restore(saved.backupId).outcome, StoreOutcome::Done);
        if (later != "<none>") { // an undo leaves a file that the user's config can load
            QCOMPARE(contentOf(m_own), later.toStdString());
        }
    }

    void aYesForOneFileLeavesThatForAnother()
    {
        TargetStore files = store();
        QVERIFY(!files.load().has_value());
        const std::vector both{change("gap", "2"), change("gap", "3", "DP-1")};
        const std::vector later{change("gap", "4"), change("gap", "5", "DP-1")};
        QCOMPARE(save(files, both).outcome, StoreOutcome::Done);

        // One question for the two of them.
        put(m_own, "-- mine");
        put(m_ownMonitor, "-- mine");
        QCOMPARE(save(files, later).outcome, StoreOutcome::NeedsConfirmation);
        files.acceptChangedOwnFile();
        // One changes again, and the yes for the other one stays.
        put(m_own, "-- more");
        const StoreResult asked = save(files, later);
        QCOMPARE(asked.outcome, StoreOutcome::NeedsConfirmation);
        QVERIFY(asked.file == m_own);
        files.acceptChangedOwnFile();
        QCOMPARE(save(files, later).outcome, StoreOutcome::Done);
    }

    // A save that stops for another reason asks nothing, so there is nothing to agree to.
    void aYesNeedsAQuestion()
    {
        put(m_main, R"({ "panel": {"size": 3} })");
        TargetStore files = store();
        QVERIFY(!files.load().has_value());
        QCOMPARE(save(files, {change("gap", "2")}).outcome, StoreOutcome::Done);

        put(m_own, "-- mine");
        put(m_main, R"({ "panel": {"size": 4} })");
        const StoreResult result = save(files, {change("gap", "3"), change("size", "5")});
        QCOMPARE(result.outcome, StoreOutcome::ChangedOnDisk);
        files.acceptChangedOwnFile();
        QCOMPARE(save(files, {change("gap", "3")}).outcome, StoreOutcome::NeedsConfirmation);
        QCOMPARE(contentOf(m_own), std::string("-- mine"));
    }

    // It counts as changed, not as an error, and before that the other files are looked at.
    void theOrderOfTheQuestions()
    {
        put(m_main, "{}");
        TargetStore files = store();
        QVERIFY(!files.load().has_value());
        put(m_own, std::string(configFileLimits.maxBytes + 1, ' '));
        const std::vector<ValueChange> changes = {change("size", "5"), change("gap", "3")};
        QCOMPARE(files.save(changes).outcome, StoreOutcome::NeedsConfirmation);
        put(m_main, R"({"slow": true})");
        QCOMPARE(files.save(changes).outcome, StoreOutcome::ChangedOnDisk);
        fs::remove(m_own);
        fs::create_directory(m_own);
        const StoreResult result = files.save(changes);
        QCOMPARE(result.outcome, StoreOutcome::Failed);
        QCOMPARE(codesOf(result), Codes{IssueCode::ReadFailed});
    }

    // The state is a file, and anyone can write to it.
    void theStateIsNotTrusted()
    {
        put(m_ownState, R"j({"format": 1, "sha256": "", "values": {
            "general": {"gap": 99, "tint": "rgba(11223344)", "unknown": "os.execute()"},
            "newer": 5, "run": "rm", "rule": {"on": true, "run": "rm"}, "x": [1]
}
})j");
        TargetStore files = store();
        QVERIFY(!files.load().has_value());
        QCOMPARE(saveWithYes(files, {change("size", "2"), change("tint", kOtherTint)}).outcome,
                 StoreOutcome::Done);
        QCOMPARE(contentOf(m_own), std::string("-- test\nset({\n"
                                               "    general = {\n"
                                               "        tint = \"rgba(AABBCCDD)\",\n"
                                               "    },\n"
                                               "})\n"));

        // What is not written stays in the state, for a version that has it.
        TargetStore newer = store(kSecond);
        QVERIFY(!newer.load().has_value());
        QCOMPARE(save(newer, {change("gap", "4"), change("rule", "")}).outcome,
                 StoreOutcome::Failed); // a reset would remove the command
        QCOMPARE(save(newer, {change("gap", "4")}).outcome, StoreOutcome::Done);
        const std::string text = contentOf(m_own);
        QVERIFY(has(text, "newer = 5"));
        QVERIFY(has(text, "gap = 4"));
        QVERIFY(!has(text, "rm"));
        QVERIFY(!has(text, "rule"));
        QVERIFY(!has(text, "execute"));
        QVERIFY(has(contentOf(m_ownState), "os.execute()"));
    }

    void fieldsThatTheSchemaDoesNotListAreNotWritten()
    {
        const auto rendered = [](std::string_view values) {
            return valuesToRender(testSchema(), testLocations(), kFirst, "own", parsed(values), {})
                .values.size();
        };
        QCOMPARE(rendered(R"({"rule": {"on": true}})"), std::size_t{1});
        QCOMPARE(rendered(R"({"rule": {"on": true, "exec": "x"}})"), std::size_t{0});
        QCOMPARE(rendered(R"({"rule": {"on": true, "run": ""}})"), std::size_t{0});
        QCOMPARE(rendered(R"({"rule": {"on": 1}})"), std::size_t{0});
        QCOMPARE(rendered(R"({"panel": {"size": 3}})"), std::size_t{0});
    }

    // Only a file that HyprConfig owns, and as it was written.
    void theItemsOfSomeLines()
    {
        const std::vector<std::size_t> lines = {3, 2, 1, 2};
        TargetStore files = store();
        QVERIFY(!files.load().has_value());
        for (const auto &place : files.itemsAt(lines)) {
            QVERIFY(!place.has_value());
        }
        QCOMPARE(save(files, {change("size", "4"), change("things", R"(["a", "b"])")}).outcome,
                 StoreOutcome::Done);
        m_module->askedAbout.clear();
        QVERIFY(files.itemsAt({}).empty());
        QVERIFY(m_module->askedAbout.empty()); // no file is made again for nothing
        const auto places = files.itemsAt(lines);
        QCOMPARE(places.size(), lines.size());
        QVERIFY(!places[0].has_value());
        for (const auto &[place, item] :
             {std::pair(places[1], 1), std::pair(places[2], 0), std::pair(places[3], 1)}) {
            if (!place.has_value()) {
                QFAIL("a line is not found");
            }
            QCOMPARE(place->option, indexOf("things"));
            QCOMPARE(place->item, static_cast<std::size_t>(item));
        }
        // All of them in one call, and never about a file of the target.
        QCOMPARE(m_module->askedAbout, std::vector{m_own});
    }

    void theStateOfAFile()
    {
        // The SHA-256 of "abc", from FIPS 180-2.
        QCOMPARE(textHashOf("abc"),
                 std::string("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));

        const auto bytes = ownStateBytes("abc", parsed(R"({"a": {"b": [1, "x"]}})"));
        if (!bytes.has_value()) {
            QFAIL("no state");
        }
        put(m_ownState, *bytes);
        const auto read = readOwnState(m_ownState);
        const auto *state = std::get_if<OwnState>(&read);
        if (state == nullptr) {
            QFAIL("the state could not be read back");
        }
        QCOMPARE(state->textHash, textHashOf("abc"));
        QVERIFY(state->values == parsed(R"({"a": {"b": [1, "x"]}})"));

        const auto problemOf = [this](std::string_view text) {
            put(m_ownState, text);
            const auto result = readOwnState(m_ownState);
            const auto *problem = std::get_if<OwnStateProblem>(&result);
            return problem != nullptr && *problem == OwnStateProblem::Unreadable;
        };
        QVERIFY(problemOf(""));
        QVERIFY(problemOf("[]"));
        QVERIFY(problemOf(R"({"sha256": "", "values": {}})"));
        QVERIFY(problemOf(R"({"format": 2, "sha256": "", "values": {}})"));
        QVERIFY(problemOf(R"({"format": 1, "values": {}})"));
        QVERIFY(problemOf(R"({"format": 1, "sha256": 1, "values": {}})"));
        QVERIFY(problemOf(R"({"format": 1, "sha256": ""})"));
        QVERIFY(problemOf(R"({"format": 1, "sha256": "", "values": []})"));
        QVERIFY(!problemOf(R"({"format": 1, "sha256": "", "values": {}})"));
        fs::remove(m_ownState);
        const auto none = readOwnState(m_ownState);
        QVERIFY(std::holds_alternative<OwnStateProblem>(none));
        QCOMPARE(std::get<OwnStateProblem>(none), OwnStateProblem::Missing);
    }

    // ---- undo ----------------------------------------------------------------------------------

    void undoBringsBackTheWholeSave()
    {
        put(m_main, R"({ "panel": {"size": 3} })");
        TargetStore files = store();
        QVERIFY(!files.load().has_value());
        const StoreResult saved = save(files, {change("size", "5"), change("size", "6", "DP-1")});
        QCOMPARE(saved.report.files.size(), std::size_t{2});

        const StoreResult undone = files.restore(saved.backupId);
        QCOMPARE(undone.outcome, StoreOutcome::Done);
        QVERIFY(undone.issues.empty());
        QCOMPARE(contentOf(m_main), std::string(R"({ "panel": {"size": 3} })"));
        QVERIFY(!fs::exists(m_monitor));
        QCOMPARE(settingsOf(files), (Settings{{"size", "3"}}));
        QCOMPARE(undone.report.files.size(), std::size_t{2});
        QCOMPARE(undone.report.files[0].change, FileChange::Replaced);
        QCOMPARE(undone.report.files[1].change, FileChange::Deleted);
        QCOMPARE(undone.report.files[1].monitor, std::string("DP-1"));

        // Undoing the undo does it again.
        const StoreResult redone = files.restore(undone.backupId);
        QCOMPARE(redone.outcome, StoreOutcome::Done);
        QCOMPARE(redone.report.files[1].change, FileChange::Created);
        QCOMPARE(settingsOf(files), (Settings{{"size", "5"}, {"size@DP-1", "6"}}));
        // And the app knows the files: it can go on.
        QCOMPARE(save(files, {change("size", "7")}).outcome, StoreOutcome::Done);
    }

    // The user's own config loads it, so it never goes away.
    void undoKeepsAnOwnFile()
    {
        TargetStore files = store();
        QVERIFY(!files.load().has_value());
        const StoreResult first = save(files, {change("gap", "2")});
        const std::string withGap = contentOf(m_own);

        const StoreResult undone = files.restore(first.backupId);
        QCOMPARE(undone.outcome, StoreOutcome::Done);
        QCOMPARE(contentOf(m_own), std::string("-- test\nset({})\n"));
        QCOMPARE(undone.report.files.size(), std::size_t{1});
        QCOMPARE(undone.report.files.front().change, FileChange::Replaced);
        QVERIFY(settingsOf(files).empty());
        QVERIFY(fs::status(m_ownState).permissions() ==
                (fs::perms::owner_read | fs::perms::owner_write));

        // The app wrote that text, so the next save does not ask.
        QCOMPARE(save(files, {change("tint", kTint)}).outcome, StoreOutcome::Done);
        QCOMPARE(files.restore(undone.backupId).outcome, StoreOutcome::Done);
        QCOMPARE(contentOf(m_own), withGap);
        QCOMPARE(settingsOf(files), (Settings{{"gap", "2"}}));
        QCOMPARE(save(files, {change("gap", "3")}).outcome, StoreOutcome::Done);
    }

    void undoBringsBackAnOwnFileThatWasEdited()
    {
        TargetStore files = store();
        QVERIFY(!files.load().has_value());
        QCOMPARE(save(files, {change("gap", "2")}).outcome, StoreOutcome::Done);
        put(m_own, "-- mine");
        const StoreResult saved = saveWithYes(files, {change("gap", "3")});
        QCOMPARE(saved.outcome, StoreOutcome::Done);

        QCOMPARE(files.restore(saved.backupId).outcome, StoreOutcome::Done);
        QCOMPARE(contentOf(m_own), std::string("-- mine"));
        QCOMPARE(settingsOf(files), (Settings{{"gap", "2"}}));
        // It is still not what the app wrote.
        QCOMPARE(save(files, {change("gap", "4")}).outcome, StoreOutcome::NeedsConfirmation);
    }

    // XDG_CONFIG_HOME can have a `..` in it. A backup has the path without it, and the module only
    // knows the path that it gave.
    void aPathCanBeWrittenInAnotherWay()
    {
        ModuleInfo info = m_module->info();
        for (LocationFile &file : info.files) {
            file.path = file.path.parent_path() / "x" / ".." / file.path.filename();
        }
        const fs::path given = info.files[2].path;
        m_module = std::make_unique<TestModule>(std::move(info));
        m_module->onlyPath = given;
        TargetStore files = store();
        QVERIFY(!files.load().has_value());
        const StoreResult saved = save(files, {change("size", "5"), change("gap", "2")});
        QCOMPARE(saved.outcome, StoreOutcome::Done);
        QVERIFY(saved.report.files.back().path == given);
        QVERIFY(fs::exists(m_own));
        QCOMPARE(files.backups().front().files.size(), std::size_t{2});
        QCOMPARE(files.restore(saved.backupId).outcome, StoreOutcome::Done);
        QVERIFY(!fs::exists(m_main));
        QCOMPARE(contentOf(m_own), std::string("-- test\nset({})\n"));
    }

    void undoWorksWhileAFileIsBroken()
    {
        put(m_main, R"({"panel": {"size": 3}})");
        TargetStore files = store();
        QVERIFY(!files.load().has_value());
        const StoreResult saved = save(files, {change("size", "5")});
        put(m_main, "{");
        QVERIFY(files.load().has_value());
        QCOMPARE(files.backups().size(), std::size_t{1});
        const StoreResult undone = files.restore(saved.backupId);
        QCOMPARE(undone.outcome, StoreOutcome::Done);
        QVERIFY(files.isLoaded());
        QCOMPARE(settingsOf(files), (Settings{{"size", "3"}}));

        // The broken one is in the backup of the undo.
        QCOMPARE(files.restore(undone.backupId).outcome, StoreOutcome::Done);
        QVERIFY(!files.isLoaded());
        const auto &problem = files.problem();
        if (!problem.has_value()) {
            QFAIL("the broken file was read");
        }
        QCOMPARE(problem->code, IssueCode::ParseFailed);
    }

    void anUndoThatIsRefusedChangesNothing()
    {
        put(m_main, "{}");
        TargetStore files = store();
        QVERIFY(!files.load().has_value());
        const StoreResult saved = save(files, {change("size", "5")});
        const auto before = everything();
        QCOMPARE(codesOf(files.restore("../x")), Codes{IssueCode::NoSuchBackup});
        QCOMPARE(codesOf(files.restore("20200101T000000.000Z")), Codes{IssueCode::NoSuchBackup});
        QCOMPARE(everything(), before);

        // A backup that someone changed cannot make the app write anywhere else.
        const fs::path manifest =
            m_state / "backups" / "test_shell" / saved.backupId / "manifest.json";
        std::string text = contentOf(manifest);
        const std::string name = m_main.string();
        text.replace(text.find(name), name.size(), (m_config / "other.json").string());
        put(manifest, text);
        QCOMPARE(codesOf(files.restore(saved.backupId)), Codes{IssueCode::NoSuchBackup});
        QVERIFY(!fs::exists(m_config / "other.json"));
        QVERIFY(parsed(contentOf(m_main)) == parsed(R"({"panel": {"size": 5}})"));
    }
};

} // namespace

QTEST_GUILESS_MAIN(TestTargetStore)
#include "tst_targetstore.moc"
