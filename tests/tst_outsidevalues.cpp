// Tests for the lists that join what the user's own files have, between the core and a module
// (core/outsidevalues.h, docs/contracts/module-interface.md §5.3). The options with one value are
// tested on the bridge (tst_targetoperations.cpp) and with Hyprland (tst_optionquery.cpp).

#include "core/json.h"
#include "core/jsonwriter.h"
#include "core/module.h"
#include "core/optionvalues.h"
#include "core/outsidevalues.h"
#include "core/schemabindings.h"
#include "core/schemaloader.h"
#include "fakemodule.h"

#include <cstddef>
#include <memory>
#include <optional>
#include <QByteArray>
#include <QTest>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

using namespace hyprconfig::core;
using Said = OutsideAnswer::Value::State;
using State = schema::OutsideValue::State;

namespace {

constexpr std::string_view kSchema = R"j({
  "hyprconfigSchema": 1, "target": "test_shell", "title": "Test",
  "versions": { "min": "1.0.0", "max": null },
  "groups": [ { "id": "all", "title": "All", "sections": [ { "id": "main", "options": [
    "keys", "gap"
  ] } ] } ],
  "options": {
    "keys": {
      "type": "array", "default": [], "maxItems": 9, "title": "Keys", "x-uniqueBy": ["key", "on"],
      "items": {
        "type": "object", "required": ["key"], "x-order": ["key", "on", "level", "note"],
        "properties": {
          "key": { "type": "string", "format": "key-combination", "title": "Key" },
          "on": { "type": "boolean", "default": true, "title": "On" },
          "level": { "type": "integer", "maximum": 9, "title": "Level" },
          "note": { "type": "string", "maxLength": 5, "title": "Note" }
        }
      }
    },
    "gap": { "type": "integer", "default": 1, "title": "Gap" }
  },
  "storage": { "bindings": {
    "keys": { "global": { "location": "calls", "path": ["calls", "keys"] } },
    "gap": { "global": { "location": "own", "path": ["gap"] } }
  } }
})j";

const schema::Locations &testLocations()
{
    static const auto locations = schema::makeLocations({
        {.id = "own", .format = schema::FileFormat::Lua, .pathRoot = "own"},
        {.id = "calls", .format = schema::FileFormat::Lua, .pathRoot = "own", .joins = true},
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

json::Value parsed(std::string_view text)
{
    auto result = json::parse(text, json::schemaFileLimits);
    if (auto *value = std::get_if<json::Value>(&result)) {
        return std::move(*value);
    }
    qFatal("bad JSON in test: %s", std::string(text).c_str());
}

// The program lists none that says `level: 0`.
class TestModule : public FakeModule
{
  public:
    using FakeModule::FakeModule;

    [[nodiscard]] bool isListed(std::span<const std::string> path,
                                const json::Value &item) const override
    {
        const json::Value *level = item.find("level");
        return path.back() == "keys" && (level == nullptr || level->integer() != 0);
    }
};

class OutsideValuesTest : public QObject
{
    Q_OBJECT

    TestModule m_module{ModuleInfo{
        .id = "test_shell",
        .name = "Test",
        .versionCheck = {},
        .locations = testLocations(),
        .files = {},
    }};

    // What an answer that lists `listed` gives for `keys`, when the file has `own`.
    [[nodiscard]] schema::OutsideValue read(const char *own, const char *listed,
                                            Said state = Said::Listed) const
    {
        const schema::SchemaFile &file = testSchema();
        std::vector<schema::SavedValue> saved;
        if (own != nullptr) {
            saved.push_back({.option = 0, .monitor = {}, .value = parsed(own)});
        }
        const schema::OptionValues values(file.catalog, file.catalog.versions.min(),
                                          std::move(saved));
        const OutsideOptions options = outsideOptions(file, values, file.catalog.versions.min());
        OutsideAnswer answer;
        answer.known = true;
        answer.values.push_back({
            .state = state,
            .value = std::make_shared<const json::Value>(parsed(listed)),
        });
        answer.values.push_back({.state = Said::NotSet, .value = nullptr});
        const OutsideReading reading = readOutside(m_module, file, values, options.asked, answer);
        return reading.values.front();
    }

    [[nodiscard]] QByteArray elsewhere(const char *own, const char *listed) const
    {
        const schema::OutsideValue value = read(own, listed);
        if (value.state != State::Joins || value.value == nullptr) {
            return "unknown";
        }
        return QByteArray::fromStdString(
                   json::write(*value.value, json::schemaFileLimits).value_or("?"))
            .simplified()
            .replace(" ", "");
    }

  private slots:
    void whatIsKnownBefore();
    void onlyWhatIsValid();
    void withoutOurOwn();
    void aWrongAnswer();
    void onlyGlobalShortcutsWithAName();
    void onlyDevicesThatTheFormatTakes();
};

void OutsideValuesTest::whatIsKnownBefore()
{
    const std::vector<schema::OutsideValue> values = outsideBeforeAnswer(testSchema());
    QCOMPARE(values.size(), std::size_t{2});
    QCOMPARE(values[0].state, State::Joins);
    QVERIFY(values[0].value == nullptr);
    QCOMPARE(values[1].state, State::Unknown);
}

void OutsideValuesTest::onlyWhatIsValid()
{
    QCOMPARE(elsewhere(nullptr, "[]"), QByteArray("[]"));
    // A field that is not valid or not known goes away, and the rest stays.
    QCOMPARE(elsewhere(nullptr, R"([{"key": "Q", "on": true, "level": 10, "note": "too long",
                                     "exec": "x"}])"),
             QByteArray(R"([{"key":"Q","on":true}])"));
    QCOMPARE(elsewhere(nullptr, R"([{"key": "Q", "on": false, "level": 3, "note": "ok"}])"),
             QByteArray(R"([{"key":"Q","level":3,"note":"ok","on":false}])"));
    // Without one of the fields that make it unique, nobody can tell which one it is.
    QCOMPARE(elsewhere(nullptr, R"([{"key": "Q"}, {"on": true}, {"key": 3, "on": true}, 5, []])"),
             QByteArray("[]"));
}

void OutsideValuesTest::withoutOurOwn()
{
    const char *listed = R"([{"key": "SUPER + Q", "on": true, "level": 1},
                             {"key": "SUPER + q", "on": true, "level": 2},
                             {"key": "SUPER + Q", "on": false}])";
    // One for each of ours: the default counts, and so does another case.
    QCOMPARE(elsewhere(R"([{"key": "SUPER + Q"}])", listed),
             QByteArray(R"([{"key":"SUPER+q","level":2,"on":true},{"key":"SUPER+Q","on":false}])"));
    QCOMPARE(elsewhere(R"([{"key": "SUPER + Q"}, {"key": "SUPER + Q", "on": false}])", listed),
             QByteArray(R"([{"key":"SUPER+q","level":2,"on":true}])"));
    // One that the program does not list takes nothing away.
    QCOMPARE(elsewhere(R"([{"key": "SUPER + Q", "level": 0}])", listed),
             elsewhere(nullptr, listed));
    // A saved value that is not in the file takes nothing away either.
    QCOMPARE(elsewhere(R"([{"key": "SUPER + Q", "level": 10}])", listed),
             elsewhere(nullptr, listed));
}

void OutsideValuesTest::aWrongAnswer()
{
    for (const Said state : {Said::Unknown, Said::NotSet, Said::Set}) {
        const schema::OutsideValue value = read(nullptr, "[]", state);
        QCOMPARE(value.state, State::Joins);
        QVERIFY(value.value == nullptr);
    }
    QCOMPARE(elsewhere(nullptr, R"({"key": "Q"})"), QByteArray("[]"));
}

void OutsideValuesTest::onlyGlobalShortcutsWithAName()
{
    const schema::SchemaFile &file = testSchema();
    const schema::OptionValues values(file.catalog, file.catalog.versions.min(), {});
    const OutsideOptions options = outsideOptions(file, values, file.catalog.versions.min());
    OutsideAnswer answer;
    answer.known = true;
    answer.values.resize(2);
    answer.globalShortcuts = {
        {.name = "a:b", .description = "Fine"},
        {.name = "a\"b", .description = "A name that the format does not take"},
        {.name = "c:d", .description = "A\x01 control character"},
    };
    const OutsideReading reading = readOutside(m_module, file, values, options.asked, answer);
    QCOMPARE(reading.globalShortcuts.size(), std::size_t{1});
    QCOMPARE(reading.globalShortcuts[0].name, "a:b");
    answer.known = false;
    QVERIFY(readOutside(m_module, file, values, options.asked, answer).globalShortcuts.empty());
}

void OutsideValuesTest::onlyDevicesThatTheFormatTakes()
{
    using Kind = InputDevice::Kind;
    const schema::SchemaFile &file = testSchema();
    const schema::OptionValues values(file.catalog, file.catalog.versions.min(), {});
    const OutsideOptions options = outsideOptions(file, values, file.catalog.versions.min());
    OutsideAnswer answer;
    answer.known = true;
    answer.values.resize(2);
    answer.inputDevices = {
        {.name = "A Mouse", .kind = Kind::Mouse}, // Hyprland never has such a name
        {.name = "a-touchpad", .kind = Kind::Touchpad},
        {.name = "", .kind = Kind::Keyboard},
        {.name = "a\nb", .kind = Kind::Keyboard},
    };
    const std::vector<InputDevice> expected = {{.name = "a-touchpad", .kind = Kind::Touchpad}};
    QCOMPARE(readOutside(m_module, file, values, options.asked, answer).inputDevices, expected);
    answer.known = false;
    QVERIFY(readOutside(m_module, file, values, options.asked, answer).inputDevices.empty());
}

} // namespace

QTEST_GUILESS_MAIN(OutsideValuesTest)
#include "tst_outsidevalues.moc"
