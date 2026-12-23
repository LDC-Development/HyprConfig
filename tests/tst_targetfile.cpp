// Tests for reading the files a target owns (core/targetfile.h). Every file is in a temporary
// folder.

#include "core/issue.h"
#include "core/json.h"
#include "core/schemabindings.h"
#include "core/schemaloader.h"
#include "core/targetfile.h"

#include <filesystem>
#include <fstream>
#include <optional>
#include <QTemporaryDir>
#include <QTest>
#include <string>
#include <string_view>
#include <sys/stat.h>
#include <utility>
#include <variant>
#include <vector>

using namespace hyprconfig::core;
using namespace hyprconfig::core::schema;
namespace fs = std::filesystem;

namespace {

// `main` and `main_monitor` are files of their own; `shared` and `shared_monitor` are one file.
constexpr std::string_view kSchema = R"j({
  "hyprconfigSchema": 1,
  "target": "test_shell",
  "title": "Test",
  "versions": { "min": "1.0.0", "max": null },
  "groups": [ { "id": "all", "title": "All", "sections": [
    { "id": "main", "options": ["size", "tint", "gap"] }
  ] } ],
  "options": {
    "tint": { "type": "string", "format": "color", "default": "#000000", "title": "Tint" },
    "size": {
      "type": "integer", "default": 1, "title": "Size", "x-scopes": ["global", "monitor"]
    },
    "gap": {
      "type": "integer", "default": 1, "title": "Gap", "x-scopes": ["global", "monitor"]
    }
  },
  "storage": {
    "bindings": {
      "tint": {
        "global": { "location": "main", "path": ["panel", "tint"] }, "colorEncoding": "hex_argb"
      },
      "size": {
        "global": { "location": "main", "path": ["panel", "size"] },
        "monitor": { "location": "main_monitor", "path": ["panel", "size"] }
      },
      "gap": {
        "global": { "location": "shared", "path": ["gap"] },
        "monitor": { "location": "shared_monitor", "path": ["monitors", "{monitor}", "gap"] }
      }
    }
  }
})j";

Locations testLocations()
{
    auto locations = makeLocations({
        {.id = "main", .pathRoot = "main"},
        {
            .id = "main_monitor",
            .scope = Scope::Monitor,
            .pathRoot = "main_monitor",
            .monitorsIn = MonitorsIn::Files,
        },
        {.id = "shared", .pathRoot = "shared"},
        {
            .id = "shared_monitor",
            .scope = Scope::Monitor,
            .pathRoot = "shared",
            .monitorsIn = MonitorsIn::Keys,
        },
    });
    if (!locations.has_value()) {
        qFatal("the test's locations are not valid");
    }
    return std::move(*locations);
}

SchemaFile testSchema(const Locations &locations)
{
    auto result = parseSchemaFile(kSchema, "test_shell", locations);
    auto *schema = std::get_if<SchemaFile>(&result);
    if (schema == nullptr) {
        qFatal("the test's schema is not valid");
    }
    return std::move(*schema);
}

json::Value parsed(std::string_view text)
{
    auto result = json::parse(text, configFileLimits);
    auto *value = std::get_if<json::Value>(&result);
    if (value == nullptr) {
        qFatal("the test's JSON is not valid");
    }
    return std::move(*value);
}

// "tint=#11223344 size@DP-1=3", in the order of the result.
QString dump(const SchemaFile &schema, const FileValues &read)
{
    QStringList values;
    for (const SavedValue &saved : read.values) {
        std::string text = schema.catalog.options[saved.option].id;
        text += saved.monitor.empty() ? "" : "@" + saved.monitor;
        text += '=';
        text += saved.value.kind() == json::Kind::String
                    ? std::string(saved.value.string())
                    : std::to_string(saved.value.integer().value_or(-1));
        values.append(QString::fromStdString(text));
    }
    return values.join(' ');
}

void write(const fs::path &path, std::string_view bytes)
{
    fs::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary) << bytes;
}

std::optional<IssueCode> errorOf(const fs::path &path)
{
    const auto result = readTargetFile(path);
    const auto *error = std::get_if<IssueCode>(&result);
    return error != nullptr ? std::optional(*error) : std::nullopt;
}

class TargetFileTest : public QObject
{
    Q_OBJECT

  private slots:
    void init();
    void readsAFile();
    void aMissingFileSetsNothing();
    void refusesWhatItCannotUse();
    void findsTheMonitorsWithAFile();
    void noFolderMeansNoMonitors();
    void readsTheValuesOfAFile();
    void somethingElseOnTheWaySetsNothing();
    void readsMonitorsKeptInKeys();

  private:
    std::unique_ptr<QTemporaryDir> m_dir;
    fs::path m_root;
};

void TargetFileTest::init()
{
    m_dir = std::make_unique<QTemporaryDir>();
    QVERIFY(m_dir->isValid());
    m_root = m_dir->path().toStdString();
}

void TargetFileTest::readsAFile()
{
    const std::string bytes = "{ \"b\": 1,\n  \"a\": {} }\n";
    write(m_root / "shell.json", bytes);
    const auto result = readTargetFile(m_root / "shell.json");
    const auto *file = std::get_if<TargetFile>(&result);
    QVERIFY(file != nullptr);
    QVERIFY(file->bytes == bytes);
    QVERIFY(file->tree == parsed(bytes));
}

void TargetFileTest::aMissingFileSetsNothing()
{
    for (const char *name : {"shell.json", "no/such/folder/shell.json"}) {
        const auto result = readTargetFile(m_root / name);
        const auto *file = std::get_if<TargetFile>(&result);
        QVERIFY(file != nullptr);
        QVERIFY(!file->bytes.has_value());
        QCOMPARE(file->tree.kind(), json::Kind::Object);
        QVERIFY(file->tree.members().empty());
    }
}

void TargetFileTest::refusesWhatItCannotUse()
{
    const fs::path path = m_root / "shell.json";
    for (const char *bytes : {
             "",
             "[]",
             "5",
             "{",
             R"({"a":1,"a":2})",
             R"({"a":1,})",
             "\xEF\xBB\xBF{}",
             "{\"a\":\"\xFF\"}",
         }) {
        write(path, bytes);
        QCOMPARE(errorOf(path), IssueCode::ParseFailed);
    }
    write(path, "{}" + std::string(configFileLimits.maxBytes - 2, ' '));
    QCOMPARE(errorOf(path), std::nullopt);
    write(path, "{}" + std::string(configFileLimits.maxBytes - 1, ' '));
    QCOMPARE(errorOf(path), IssueCode::FileTooLarge);
    QCOMPARE(errorOf(m_root), IssueCode::ReadFailed);
    // A FIFO is refused, not waited for.
    QCOMPARE(::mkfifo((m_root / "fifo").c_str(), S_IRUSR | S_IWUSR), 0);
    QCOMPARE(errorOf(m_root / "fifo"), IssueCode::ReadFailed);
}

void TargetFileTest::findsTheMonitorsWithAFile()
{
    const fs::path folder = m_root / "monitors";
    for (const char *name : {"HDMI-A-1", "DP-1", "Bad name", "\xFF"}) {
        write(folder / name / "shell.json", "{}");
    }
    write(folder / "DP-2" / "other.json", "{}"); // another file
    write(folder / "DP-3.json", "{}");           // not a folder
    fs::create_directories(folder / "DP-4");     // empty
    fs::create_directory_symlink(folder / "DP-1", folder / "eDP-1");

    const auto result = findMonitorFiles(folder, "shell.json");
    const auto *found = std::get_if<MonitorFiles>(&result);
    QVERIFY(found != nullptr);
    QVERIFY((found->monitors == std::vector<std::string>{"DP-1", "HDMI-A-1", "eDP-1"}));
    QVERIFY((found->unsupported == std::vector<std::string>{"Bad name", "\xFF"}));
}

void TargetFileTest::noFolderMeansNoMonitors()
{
    const auto result = findMonitorFiles(m_root / "monitors", "shell.json");
    const auto *found = std::get_if<MonitorFiles>(&result);
    QVERIFY(found != nullptr);
    QVERIFY(found->monitors.empty() && found->unsupported.empty());

    write(m_root / "file", "");
    const auto file = findMonitorFiles(m_root / "file", "shell.json");
    QVERIFY(std::holds_alternative<IssueCode>(file));
    QCOMPARE(std::get<IssueCode>(file), IssueCode::ReadFailed);
}

void TargetFileTest::readsTheValuesOfAFile()
{
    const Locations locations = testLocations();
    const SchemaFile schema = testSchema(locations);
    const json::Value main = parsed(
        R"({ "panel": { "size": 3, "tint": "#44112233", "other": 1 }, "gap": 9, "x": [1] })");
    const auto read = [&](std::string_view root, const json::Value &tree,
                          std::string_view monitor) {
        return dump(schema, readValues(schema, locations, root, tree, monitor));
    };
    QCOMPARE(read("main", main, {}), "tint=#11223344 size=3");
    // In a monitor's file only the option with that scope counts.
    QCOMPARE(read("main_monitor", main, "DP-1"), "size@DP-1=3");
    QCOMPARE(read("shared", main, {}), "gap=9");
    QCOMPARE(read("main", parsed("{}"), {}), "");
}

void TargetFileTest::somethingElseOnTheWaySetsNothing()
{
    const Locations locations = testLocations();
    const SchemaFile schema = testSchema(locations);
    for (const char *text : {
             R"({ "panel": 5 })",
             R"({ "panel": null })",
             R"({ "panel": [{ "size": 3 }] })",
             R"({ "panel": "size" })",
         }) {
        QVERIFY(readValues(schema, locations, "main", parsed(text), {}).values.empty());
    }
    // A value of another type is there, though: the check refuses it later.
    QCOMPARE(readValues(schema, locations, "main", parsed(R"({"panel":{"size":null}})"), {})
                 .values.size(),
             1U);
}

void TargetFileTest::readsMonitorsKeptInKeys()
{
    const Locations locations = testLocations();
    const SchemaFile schema = testSchema(locations);
    const json::Value tree = parsed(R"({ "gap": 1, "monitors": {
        "HDMI-A-1": { "gap": 2 }, "../x": { "gap": 3 }, "DP-1": { "gap": 4 }, "DP-2": {},
        "": 5, "DP-3": 6
    } })");
    const FileValues read = readValues(schema, locations, "shared", tree, {});
    QCOMPARE(dump(schema, read), "gap=1 gap@HDMI-A-1=2 gap@DP-1=4");
    QVERIFY((read.unsupportedMonitors == std::vector<std::string>{"", "../x"}));
}

} // namespace

QTEST_GUILESS_MAIN(TargetFileTest)
#include "tst_targetfile.moc"
