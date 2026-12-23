// Tests for the Lua that HyprConfig writes: core/luawriter.h, and the text of hyprconfig.lua around
// it (modules/hyprland/configtext.h). No file is written.
//
// When a Lua interpreter is available (HYPRCONFIG_TEST_LUA), real Lua also loads the text, with an
// `hl.config` that prints the table it gets. It must be the values that went in.

#include "core/json.h"
#include "core/luawriter.h"
#include "luarunner.h"
#include "modules/hyprland/configtext.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <map>
#include <optional>
#include <QByteArray>
#include <QLocale>
#include <QTest>
#include <random>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

using namespace hyprconfig::core;
using hyprconfig::modules::hyprland::configText;

namespace {

constexpr std::string_view kComment = "-- Written by HyprConfig. It replaces this whole file when "
                                      "it saves, so a change made here is\n"
                                      "-- lost. Put your own settings in your own config files.\n";

json::Value parsed(std::string_view text)
{
    auto result = json::parse(text, json::schemaFileLimits);
    auto *value = std::get_if<json::Value>(&result);
    if (value == nullptr) {
        qFatal("the test's JSON is not valid: %s", std::string(text).c_str());
    }
    return std::move(*value);
}

StoredValue stored(std::vector<std::string> path, json::Value value,
                   std::optional<std::size_t> monitorAt = std::nullopt)
{
    return {
        .location = 0,
        .path = std::move(path),
        .monitorAt = monitorAt,
        .value = std::move(value),
    };
}

StoredValue stored(std::vector<std::string> path, std::string_view text,
                   std::optional<std::size_t> monitorAt = std::nullopt)
{
    return stored(std::move(path), parsed(text), monitorAt);
}

template <typename... Values> std::vector<StoredValue> list(Values... values)
{
    std::vector<StoredValue> result;
    (result.push_back(std::move(values)), ...);
    return result;
}

std::string table(const std::vector<StoredValue> &values)
{
    return luaTable(values).value_or("refused");
}

// `value` as the Lua code of luaDump() prints it. A list and an object without anything in it are
// the same table in Lua, and so are 1 and 1.0.
// NOLINTNEXTLINE(misc-no-recursion): test data
QByteArray dump(const json::Value &value)
{
    const auto hex = [](std::string_view text) {
        return QByteArray(text.data(), static_cast<qsizetype>(text.size())).toHex();
    };
    switch (value.kind()) {
    case json::Kind::Null:
        return "null";
    case json::Kind::Boolean:
        return value.boolean() ? "true" : "false";
    case json::Kind::Integer:
    case json::Kind::Number:
        return QByteArray::number(value.number(), 'e', 16);
    case json::Kind::String:
        return "'" + hex(value.string()) + "'";
    case json::Kind::Array:
    case json::Kind::Object:
        break;
    }
    QList<QByteArray> entries;
    for (std::size_t i = 0; i < value.items().size(); ++i) {
        entries.append("n" + QByteArray::number(i + 1).rightJustified(6, '0') + "=" +
                       dump(value.items()[i]) + ";");
    }
    for (const json::Member &member : value.members()) {
        entries.append("s" + hex(member.key) + "=" + dump(member.value) + ";");
    }
    std::ranges::sort(entries);
    return "{" + entries.join() + "}";
}

constexpr std::string_view kLuaDump = R"lua(
local function hex(text)
  return (text:gsub('.', function(c) return string.format('%02x', c:byte()) end))
end
local function dump(value)
  if type(value) == 'boolean' then return tostring(value) end
  if type(value) == 'number' then return string.format('%.16e', value) end
  if type(value) == 'string' then return "'" .. hex(value) .. "'" end
  if type(value) ~= 'table' then error('unexpected ' .. type(value)) end
  local entries = {}
  for key, entry in pairs(value) do
    local name = type(key) == 'number' and string.format('n%06d', key) or 's' .. hex(key)
    entries[#entries + 1] = name .. '=' .. dump(entry) .. ';'
  end
  table.sort(entries)
  return '{' .. table.concat(entries) .. '}'
end
hl = { config = function(value) io.write(dump(value), '\n') end }
)lua";

// What each of `texts`, one after the other in one script, gives to `hl.config`. Uses QVERIFY.
void loadInLua(const QByteArray &texts, QList<QByteArray> &lines)
{
    QByteArray script(luaGuard.data(), static_cast<qsizetype>(luaGuard.size()));
    script += QByteArray(kLuaDump.data(), static_cast<qsizetype>(kLuaDump.size())) + texts;
    LuaResult result;
    runLua(qEnvironmentVariable("HYPRCONFIG_TEST_LUA"), script, result);
    if (QTest::currentTestFailed()) {
        return;
    }
    QVERIFY2(result.exitCode == 0, result.standardError.constData());
    lines = result.standardOutput.split('\n');
    lines.removeLast(); // after the last newline
}

class LuaWriterTest : public QObject
{
    Q_OBJECT

  private slots:
    void writesATable();
    void theOrderDoesNotMatter();
    void numbers_data();
    void numbers();
    void onlySchemaKeysAreBareNames();
    void textNeverBecomesCode();
    void refusesPathsThatMeet();
    void refusesOtherKeys_data();
    void refusesOtherKeys();
    void refusesValuesLuaCannotHold();
    void refusesPathsThatNestTooDeep();
    void theTextOfTheFile();
    void realLuaReadsItBack();
};

void LuaWriterTest::writesATable()
{
    const auto values =
        list(stored({"general", "gaps_in"}, "5"),
             stored({"general", "col", "active_border"},
                    R"j({"colors":["rgba(33ccffee)","rgba(00ff99ee)"],"angle":45})j"),
             stored({"decoration", "blur", "enabled"}, "false"), stored({"list"}, "[]"),
             stored({"map"}, "{}"));
    QCOMPARE(table(values), R"lua({
    decoration = {
        blur = {
            enabled = false,
        },
    },
    general = {
        col = {
            active_border = { ["angle"] = 45, ["colors"] = { "rgba(33ccffee)", "rgba(00ff99ee)" } },
        },
        gaps_in = 5,
    },
    list = {},
    map = {},
})lua");
    QCOMPARE(table({}), "{}");
}

void LuaWriterTest::theOrderDoesNotMatter()
{
    auto values =
        list(stored({"b"}, R"({"y":1,"x":2})"), stored({"a", "d"}, "1"), stored({"a", "c"}, "2"));
    const std::string text = table(values);
    std::ranges::reverse(values);
    QCOMPARE(table(values), text);
    values.back() = stored({"b"}, R"({"x":2,"y":1})");
    QCOMPARE(table(values), text);
}

void LuaWriterTest::numbers_data()
{
    QTest::addColumn<double>("number");
    QTest::addColumn<QString>("text");
    QTest::newRow("zero") << 0.0 << "0";
    QTest::newRow("whole") << -12.0 << "-12";
    QTest::newRow("whole, shorter with an exponent") << 100000.0 << "100000";
    QTest::newRow("fraction") << 0.1 << "0.1";
    QTest::newRow("large") << 1e20 << "1e+20";
    QTest::newRow("small") << -2.5e-9 << "-2.5e-09";
    QTest::newRow("largest") << std::numeric_limits<double>::max() << "1.7976931348623157e+308";
}

void LuaWriterTest::numbers()
{
    QFETCH(const double, number);
    QFETCH(const QString, text);
    const std::string expected = "{\n    a = " + text.toStdString() + ",\n}";
    QCOMPARE(table(list(stored({"a"}, json::Value::fromNumber(number)))), expected);
    // The decimal separator of the user's language never gets in.
    const QLocale before;
    QLocale::setDefault(QLocale(QLocale::Portuguese, QLocale::Brazil));
    QCOMPARE(table(list(stored({"a"}, json::Value::fromNumber(number)))), expected);
    QLocale::setDefault(before);
}

void LuaWriterTest::onlySchemaKeysAreBareNames()
{
    QCOMPARE(table(list(stored({"monitors", "DP-1", "gaps"}, R"({"end":1,"ok":2})", 1),
                        stored({"monitors", "x\"] = os.exit()", "gaps"}, "3", 1))),
             R"lua({
    monitors = {
        ["DP-1"] = {
            gaps = { ["end"] = 1, ["ok"] = 2 },
        },
        ["x\"] = os.exit()"] = {
            gaps = 3,
        },
    },
})lua");
}

void LuaWriterTest::textNeverBecomesCode()
{
    QCOMPARE(table(list(stored({"a"}, json::Value::fromString("\"} os.exit() --\n]]")))),
             "{\n    a = \"\\\"} os.exit() --\\n]]\",\n}");
}

void LuaWriterTest::refusesPathsThatMeet()
{
    QCOMPARE(table(list(stored({"a"}, "1"), stored({"a"}, "1"))), "refused");
    QCOMPARE(table(list(stored({"a"}, "1"), stored({"a", "b"}, "1"))), "refused");
    QCOMPARE(table(list(stored({"a", "b"}, "1"), stored({"a"}, "1"))), "refused");
    // A monitor and an option at the same place could be the same key.
    QCOMPARE(table(list(stored({"a", "b"}, "1"), stored({"a", "b"}, "1", 1))), "refused");
    QCOMPARE(table(list(stored({"a", "b"}, "1", 1), stored({"a", "c"}, "1"))), "refused");
}

void LuaWriterTest::refusesOtherKeys_data()
{
    QTest::addColumn<QString>("key");
    for (const char *key : {
             "",
             "end",
             "global",
             "1a",
             "a-b",
             "a b",
             "a.b",
             "a\n",
             "a=1",
             "é",
             "a] = 1",
             "--",
             "a\"",
         }) {
        QTest::addRow("%s", key) << key;
    }
}

void LuaWriterTest::refusesOtherKeys()
{
    QFETCH(const QString, key);
    QCOMPARE(table(list(stored({"a", key.toStdString()}, "1"))), "refused");
    QCOMPARE(table(list(stored({key.toStdString(), "a"}, "1"))), "refused");
}

void LuaWriterTest::refusesValuesLuaCannotHold()
{
    QCOMPARE(table(list(stored({}, "1"))), "refused");
    QCOMPARE(table(list(stored({"a"}, "null"))), "refused");
    QCOMPARE(table(list(stored({"a"}, "[1, null]"))), "refused");
    QCOMPARE(table(list(stored({"a"}, R"({"b":null})"))), "refused");
    for (const double number : {
             std::numeric_limits<double>::infinity(),
             -std::numeric_limits<double>::infinity(),
             std::numeric_limits<double>::quiet_NaN(),
         }) {
        QCOMPARE(table(list(stored({"a"}, json::Value::fromNumber(number)))), "refused");
    }
    // The table of the file counts too.
    const auto nested = [](std::size_t levels) {
        json::Value value = json::Value::fromInteger(1);
        for (std::size_t i = 0; i < levels; ++i) {
            std::vector<json::Value> items;
            items.push_back(std::move(value));
            value = json::Value::fromItems(std::move(items));
        }
        return value;
    };
    QVERIFY(table(list(stored({"a"}, nested(kMaxLuaNesting - 1)))) != "refused");
    QCOMPARE(table(list(stored({"a"}, nested(kMaxLuaNesting)))), "refused");
}

void LuaWriterTest::refusesPathsThatNestTooDeep()
{
    const auto path = [](std::size_t keys) { return std::vector<std::string>(keys, "a"); };
    QVERIFY(table(list(stored(path(kMaxLuaNesting), "1"))) != "refused");
    for (const std::size_t keys : {kMaxLuaNesting + 1, std::size_t{100'000}}) {
        QCOMPARE(table(list(stored(path(keys), "1"))), "refused");
    }
}

void LuaWriterTest::theTextOfTheFile()
{
    QCOMPARE(configText({}).value_or("refused"), std::string(kComment));
    QCOMPARE(configText(list(stored({"general", "gaps_in"}, "5"))).value_or("refused"),
             std::string(kComment) +
                 "\nhl.config({\n    general = {\n        gaps_in = 5,\n    },\n})\n");
    QVERIFY(!configText(list(stored({"a"}, "null"))).has_value());
}

// Random values of every kind, with the texts that would do harm if one got out of its string.
class RandomValues
{
  public:
    json::Value next(int depth) // NOLINT(misc-no-recursion): bounded by `depth`
    {
        switch (below(depth > 0 ? 6 : 4)) {
        case 0:
            return json::Value::fromBoolean(below(2) == 0);
        case 1:
            return json::Value::fromInteger(
                std::uniform_int_distribution<std::int64_t>(-1'000'000, 1'000'000)(m_random));
        case 2:
            return json::Value::fromNumber(
                std::uniform_real_distribution<double>(-1e6, 1e6)(m_random));
        case 3:
            return json::Value::fromString(text());
        case 4: {
            std::vector<json::Value> items;
            for (int i = below(4); i > 0; --i) {
                items.push_back(next(depth - 1));
            }
            return json::Value::fromItems(std::move(items));
        }
        default: {
            std::map<std::string, json::Value> members;
            for (int i = below(4); i > 0; --i) {
                members.insert_or_assign(text(), next(depth - 1));
            }
            std::vector<json::Member> list;
            list.reserve(members.size());
            for (auto &[key, value] : members) {
                list.push_back({.key = key, .value = std::move(value)});
            }
            return json::Value::fromMembers(std::move(list)).value_or(json::Value());
        }
        }
    }

  private:
    int below(int limit) { return std::uniform_int_distribution(0, limit - 1)(m_random); }

    std::string text()
    {
        const std::vector<std::string> parts{
            "\"", "\\",  "]]", "--", "\n", "} os.exit() --",     "]=1",  "\r",
            "é",  "end", "1",  " ",  "a",  std::string(1, '\0'), "\xFF",
        };
        std::string result;
        for (int i = below(6); i > 0; --i) {
            result += parts[static_cast<std::size_t>(below(static_cast<int>(parts.size())))];
        }
        return result;
    }

    // NOLINTNEXTLINE(bugprone-random-generator-seed,cert-msc32-c,cert-msc51-cpp): the same each run
    std::mt19937 m_random{20261223};
};

void LuaWriterTest::realLuaReadsItBack()
{
    if (qEnvironmentVariable("HYPRCONFIG_TEST_LUA").isEmpty()) {
        QSKIP("No Lua interpreter configured (HYPRCONFIG_TEST_LUA is not set)");
    }
    QByteArray texts;
    QList<QByteArray> expected;
    RandomValues random;
    constexpr int kCount = 500;
    for (int i = 0; i < kCount; ++i) {
        const json::Value first = random.next(3);
        const json::Value second = random.next(3);
        const auto values =
            list(stored({"one", "two"}, first.clone()), stored({"DP-1", "x"}, second.clone(), 0));
        // The names at the top cannot be mixed, so each value goes in a call of its own.
        for (const StoredValue &value : values) {
            const auto text = configText({&value, 1});
            QVERIFY(text.has_value());
            texts += QByteArray::fromStdString(text.value_or(""));
        }
        expected.append("{s" + QByteArray("one").toHex() + "={s" + QByteArray("two").toHex() + "=" +
                        dump(first) + ";};}");
        expected.append("{s" + QByteArray("DP-1").toHex() + "={s" + QByteArray("x").toHex() + "=" +
                        dump(second) + ";};}");
    }
    // Loading the file without values calls nothing.
    texts += QByteArray::fromStdString(configText({}).value_or("refused"));
    QList<QByteArray> lines;
    loadInLua(texts, lines);
    if (QTest::currentTestFailed()) {
        return;
    }
    QCOMPARE(lines.size(), expected.size());
    for (qsizetype i = 0; i < lines.size(); ++i) {
        QCOMPARE(lines.at(i), expected.at(i));
    }
}

} // namespace

QTEST_GUILESS_MAIN(LuaWriterTest)
#include "tst_luawriter.moc"
