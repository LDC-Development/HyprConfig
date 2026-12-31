// Tests for the calls that HyprConfig writes for the lists of Hyprland: the pieces they are made of
// (core/luacall.h), the calls themselves (modules/hyprland/listcalls.h), their place in
// hyprconfig.lua (configtext.h), and the text that tries them (trialrequest.h). No file is written
// and no program of Hyprland runs.
//
// The values go the way of a save: the shipped schemas check them first. When a Lua interpreter is
// available (HYPRCONFIG_TEST_LUA), real Lua also runs the text, with an `hl` that prints its calls.

#include "core/json.h"
#include "core/luacall.h"
#include "core/luawriter.h"
#include "core/ownstate.h"
#include "core/schemaloader.h"
#include "luarunner.h"
#include "modules/hyprland/configtext.h"
#include "modules/hyprland/hyprland.h"
#include "modules/hyprland/listcalls.h"
#include "modules/hyprland/trialrequest.h"

#include <algorithm>
#include <cstddef>
#include <optional>
#include <QByteArray>
#include <QList>
#include <QTest>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

using namespace hyprconfig;
using namespace hyprconfig::modules::hyprland;
using core::LuaFields;
using core::LuaText;
using core::StoredValue;
namespace json = core::json;
namespace schema = core::schema;

namespace {

const std::vector<schema::SchemaFile> &schemas()
{
    static const std::vector<schema::SchemaFile> files = [] {
        auto read = schema::loadSchemas(HYPRCONFIG_SCHEMA_DIR, kId, locations());
        auto *loaded = std::get_if<std::vector<schema::SchemaFile>>(&read);
        if (loaded == nullptr || loaded->size() != 2) {
            qFatal("the schemas of Hyprland are not valid");
        }
        return std::move(*loaded);
    }();
    return files;
}

json::Value parsed(std::string_view text)
{
    auto result = json::parse(text, json::schemaFileLimits);
    if (auto *value = std::get_if<json::Value>(&result)) {
        return std::move(*value);
    }
    qFatal("bad JSON in test: %s", std::string(text).c_str());
}

// What the module gets to write when the app's own state has these values.
std::vector<StoredValue> readyFor(const schema::SchemaFile &file, std::string_view values)
{
    return core::valuesToRender(file, locations(), file.catalog.versions.min(), "config",
                                parsed(values), {})
        .values;
}

// The text of the file, without the comment at its top.
std::string textOf(const std::vector<StoredValue> &values)
{
    const std::optional<std::string> text = configText(values);
    return text.has_value() ? text->substr(configText({}).value_or("").size()) : "refused";
}

std::string textFor(const schema::SchemaFile &file, std::string_view values)
{
    return textOf(readyFor(file, values));
}

StoredValue stored(std::vector<std::string> path, json::Value value)
{
    return {
        .location = kCallsLocation,
        .path = std::move(path),
        .monitorAt = {},
        .value = std::move(value),
    };
}

StoredValue monitors(std::string_view items)
{
    return stored({kCallsKey, "monitors"}, parsed(items));
}

std::string trialOf(const StoredValue &value)
{
    return trialRequest({&value, 1}).value_or("refused");
}

// Prints every call of a function in `hl`, one on each line, with its arguments. Those in `hl.dsp`
// give a value, which is shown where it is used.
constexpr std::string_view kLuaCalls = R"lua(
local show
local function named(path)
  return setmetatable({}, {
    __index = function(_, key) return named(path .. '.' .. key) end,
    __call = function(_, ...)
      local arguments = {}
      for i = 1, select('#', ...) do arguments[i] = show((select(i, ...))) end
      local text = path .. '(' .. table.concat(arguments, ', ') .. ')'
      if path:sub(1, 7) == 'hl.dsp.' then return setmetatable({}, { __tostring = function() return text end }) end
      io.write(text, '\n')
    end,
  })
end
function show(value)
  if type(value) == 'string' then return "'" .. value:gsub('.', function(c) return string.format('%02x', c:byte()) end) .. "'" end
  if type(value) == 'number' then return string.format('%.14g', value) end
  if type(value) ~= 'table' then return tostring(value) end
  local meta = getmetatable(value)
  if meta then return meta.__tostring(value) end
  local entries = {}
  for key, entry in pairs(value) do entries[#entries + 1] = key .. '=' .. show(entry) end
  table.sort(entries)
  return '{' .. table.concat(entries, ' ') .. '}'
end
hl = named('hl')
)lua";

// What Lua calls when it runs `text`. Uses QVERIFY.
void runInLua(const std::string &text, QList<QByteArray> &calls)
{
    QByteArray script(luaGuard.data(), static_cast<qsizetype>(luaGuard.size()));
    script += QByteArray(kLuaCalls.data(), static_cast<qsizetype>(kLuaCalls.size())) +
              QByteArray::fromStdString(text);
    LuaResult result;
    runLua(qEnvironmentVariable("HYPRCONFIG_TEST_LUA"), script, result);
    if (QTest::currentTestFailed()) {
        return;
    }
    QVERIFY2(result.exitCode == 0, result.standardError.constData());
    calls = result.standardOutput.split('\n');
    calls.removeLast(); // after the last newline
}

// A text as the Lua above shows it.
QByteArray shown(const QByteArray &text)
{
    return "'" + text.toHex() + "'";
}

class ListCallsTest : public QObject
{
    Q_OBJECT

  private slots:
    void piecesOfACall();
    void aValueThatLuaCannotHold();
    void everyListOfTheSchemas();
    void otherListsAreRefused();
    void twoMonitors();
    void aMonitorIsOnUnlessItSaysOtherwise();
    void wrongMonitorsAreNotWritten_data();
    void wrongMonitorsAreNotWritten();
    void afterTheOptions();
    void aTrialMakesTheSameCalls();
    void aTrialNeverHasASlash();
    void aTrialIsNeverAFullPiece();
    void textNeverBecomesCode();
    void realLuaRunsTheMonitors();
};

void ListCallsTest::piecesOfACall()
{
    QCOMPARE(LuaText().text(), std::optional<std::string>(""));
    QCOMPARE(LuaFields().table().text(), std::optional<std::string>("{}"));
    QVERIFY(LuaFields().isEmpty());

    LuaFields inside;
    inside.add("ok", json::Value::fromBoolean(true)).add("size", parsed("[1, 2.5]"));
    LuaFields fields;
    fields.add("text", json::Value::fromString("a\"}\n--"))
        .add("inside", inside.table())
        .add("call", LuaText().add("f(").add(json::Value::fromInteger(3)).add(")"));
    QVERIFY(!fields.isEmpty());
    QCOMPARE(
        LuaText().add("g(").add(fields.table()).add(")").text().value_or("refused"),
        R"lua(g({ text = "a\"}\n--", inside = { ok = true, size = { 1, 2.5 } }, call = f(3) }))lua");
}

void ListCallsTest::aValueThatLuaCannotHold()
{
    LuaText text;
    text.add("f(").add(json::Value()).add(")");
    QVERIFY(!text.text().has_value());
    // And nothing that it is part of.
    QVERIFY(!LuaText().add(text).text().has_value());
    QVERIFY(!text.add(LuaText()).text().has_value());
    LuaFields fields;
    fields.add("a", text).add("b", json::Value::fromInteger(1));
    QVERIFY(!fields.table().text().has_value());
}

// A list that the schemas have and the module does not know could never be saved.
void ListCallsTest::everyListOfTheSchemas()
{
    for (const schema::SchemaFile &file : schemas()) {
        std::size_t lists = 0;
        for (std::size_t i = 0; i < file.bindings.size(); ++i) {
            const std::optional<schema::Place> &place = file.bindings[i].global;
            if (!place.has_value()) {
                QFAIL("Hyprland's options are for all monitors");
            }
            QCOMPARE(place->joins, place->location == kCallsLocation);
            if (place->location != kCallsLocation) {
                QVERIFY(place->path.front() != kCallsKey);
                continue;
            }
            ++lists;
            const json::Value *value =
                schema::annotations(file.catalog.options[i].value).defaultValue;
            QVERIFY2(value != nullptr, file.catalog.options[i].id.c_str());
            const StoredValue one = stored(place->path, value->clone());
            QVERIFY2(listCalls({&one, 1}).has_value(), file.catalog.options[i].id.c_str());
        }
        QVERIFY(lists > 0);
    }
}

void ListCallsTest::otherListsAreRefused()
{
    for (const std::vector<std::string> &path : {
             std::vector<std::string>{kCallsKey, "monitor"},
             std::vector<std::string>{kCallsKey, "monitors", "one"},
             std::vector<std::string>{kCallsKey, "one", "monitors"},
             std::vector<std::string>{kCallsKey},
             std::vector<std::string>{"monitors"},
             std::vector<std::string>{"other", "monitors"},
             std::vector<std::string>{},
         }) {
        const StoredValue value = stored(path, parsed("[]"));
        QVERIFY(!listCalls({&value, 1}).has_value());
        QVERIFY(!configText({&value, 1}).has_value());
        QVERIFY(!trialRequest({&value, 1}).has_value());
    }
}

void ListCallsTest::twoMonitors()
{
    for (const schema::SchemaFile &file : schemas()) {
        QCOMPARE(textFor(file, R"({"calls": {"monitors": [
                     {
                       "bit_depth": 10, "monitor": "DP-1", "mode": "2560x1440@143.97",
                       "position": "-1920x0", "scale": 1.25, "rotation": 1, "vrr": 2
                     },
                     {"monitor": "HDMI-A-1", "enabled": false, "mirror": "DP-1"}
                   ]}})"),
                 R"lua(
hl.monitor({ output = "DP-1", disabled = false, mode = "2560x1440@143.97", position = "-1920x0", scale = 1.25, transform = 1, vrr = 2, bitdepth = 10 })
hl.monitor({ output = "HDMI-A-1", disabled = true, mirror = "DP-1" })
)lua");
        QCOMPARE(textFor(file, R"({"calls": {"monitors": []}})"), "");
    }
}

// Also when the core left the default out, by mistake: a monitor is never turned off by accident.
void ListCallsTest::aMonitorIsOnUnlessItSaysOtherwise()
{
    const StoredValue one = monitors(R"([{"monitor": "DP-1"}])");
    QCOMPARE(textOf([&one] {
                 std::vector<StoredValue> values;
                 values.push_back(stored(one.path, one.value.clone()));
                 return values;
             }()),
             "\nhl.monitor({ output = \"DP-1\", disabled = false })\n");
}

void ListCallsTest::wrongMonitorsAreNotWritten_data()
{
    QTest::addColumn<QByteArray>("items");
    QTest::newRow("no name") << QByteArray(R"([{"mode": "preferred"}])");
    QTest::newRow("a wrong mode") << QByteArray(R"([{"monitor": "DP-1", "mode": "best"}])");
    QTest::newRow("a wrong place") << QByteArray(R"([{"monitor": "DP-1", "position": "left"}])");
    QTest::newRow("too small") << QByteArray(R"([{"monitor": "DP-1", "scale": 0.4}])");
    QTest::newRow("no such rotation") << QByteArray(R"([{"monitor": "DP-1", "rotation": 8}])");
    QTest::newRow("a name with more in it")
        << QByteArray(R"([{"monitor": "DP-1\" }) os.exit() --"}])");
    QTest::newRow("a field of Hyprland") << QByteArray(R"([{"monitor": "DP-1", "icc": "x"}])");
    QTest::newRow("twice the same")
        << QByteArray(R"([{"monitor": "DP-1"}, {"monitor": "DP-1", "scale": 2}])");
    QTest::newRow("no list") << QByteArray(R"({"monitor": "DP-1"})");
}

// None of the list then, and the state keeps it: the core never writes a part of a wrong value.
void ListCallsTest::wrongMonitorsAreNotWritten()
{
    QFETCH(const QByteArray, items);
    for (const schema::SchemaFile &file : schemas()) {
        QCOMPARE(textFor(file, R"({"calls": {"monitors": )" + items.toStdString() + "}}"), "");
    }
}

void ListCallsTest::afterTheOptions()
{
    QCOMPARE(textFor(schemas().back(), R"({
                 "calls": {"monitors": [{"monitor": "DP-1", "scale": 2}]},
                 "misc": {"vrr": 1}
               })"),
             R"lua(
hl.config({
    misc = {
        vrr = 1,
    },
})

hl.monitor({ output = "DP-1", disabled = false, scale = 2 })
)lua");
}

void ListCallsTest::aTrialMakesTheSameCalls()
{
    QCOMPARE(trialRequest({}), std::optional<std::string>(""));
    QCOMPARE(trialOf(monitors("[]")), "");
    QCOMPARE(trialOf(monitors(R"([{"monitor": "DP-1", "scale": 2}])")),
             R"(hl.monitor({ output = "DP-1", disabled = false, scale = 2 }))");
    QCOMPARE(trialOf(monitors(R"([{"monitor": "DP-1"}, {"monitor": "DP-2", "enabled": false}])")),
             R"(hl.monitor({ output = "DP-1", disabled = false }); )"
             R"(hl.monitor({ output = "DP-2", disabled = true }))");
}

// Hyprland and hyprctl look for one in the whole request, so it could start another one. No valid
// value of these lists has any.
void ListCallsTest::aTrialNeverHasASlash()
{
    QCOMPARE(trialOf(monitors(R"([{"monitor": "x/dispatch"}])")), "refused");
    QCOMPARE(trialOf(monitors(R"([{"monitor": "DP-1", "mode": "/--batch"}])")), "refused");
    QCOMPARE(trialOf(monitors(R"([{"monitor": "a\\b;c"}])")),
             R"(hl.monitor({ output = "a\\b;c", disabled = false }))");
}

// Hyprland 0.56 reads 1023 bytes at a time and waits for more after a full piece.
void ListCallsTest::aTrialIsNeverAFullPiece()
{
    constexpr std::size_t kPiece = 1023;
    const std::size_t before = std::string_view("/eval ").size();
    std::size_t longer = 0;
    for (std::size_t length = 1; length <= (2 * kPiece) + 5; ++length) {
        std::vector<json::Member> monitor;
        monitor.push_back(
            {.key = "monitor", .value = json::Value::fromString(std::string(length, 'x'))});
        std::vector<json::Value> items;
        items.push_back(json::Value::fromMembers(std::move(monitor)).value_or(json::Value()));
        const std::string request =
            trialOf(stored({kCallsKey, "monitors"}, json::Value::fromItems(std::move(items))));
        QVERIFY((before + request.size()) % kPiece != 0);
        longer += request.ends_with(' ') ? 1 : 0;
    }
    QCOMPARE(longer, std::size_t{2});
}

void ListCallsTest::textNeverBecomesCode()
{
    const StoredValue one = monitors(R"([{"monitor": "\" }) os.exit() --\n]]", "mode": "\\"}])");
    const auto lists = listCalls({&one, 1});
    if (!lists.has_value()) {
        QFAIL("no calls");
    }
    QCOMPARE(lists->size(), std::size_t{1});
    QCOMPARE(
        lists->front(),
        (std::vector<std::string>{
            R"(hl.monitor({ output = "\" }) os.exit() --\n]]", disabled = false, mode = "\\" }))",
        }));
}

void ListCallsTest::realLuaRunsTheMonitors()
{
    if (qEnvironmentVariable("HYPRCONFIG_TEST_LUA").isEmpty()) {
        QSKIP("No Lua interpreter configured (HYPRCONFIG_TEST_LUA is not set)");
    }
    const StoredValue odd = monitors(
        R"([{"monitor": "é\" }) os.exit() --\n]]", "mode": "\\", "scale": 1.5}, {"monitor": ""}])");
    QList<QByteArray> calls;
    // The text of the file, and the one that is tried.
    runInLua(configText({&odd, 1}).value_or("refused") + trialOf(odd), calls);
    if (QTest::currentTestFailed()) {
        return;
    }
    const QList<QByteArray> once = {
        "hl.monitor({disabled=false mode=" + shown("\\") +
            " output=" + shown("é\" }) os.exit() --\n]]") + " scale=1.5})",
        "hl.monitor({disabled=false output=''})",
    };
    QCOMPARE(calls, once + once);
}

} // namespace

QTEST_GUILESS_MAIN(ListCallsTest)
#include "tst_listcalls.moc"
