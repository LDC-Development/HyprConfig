#pragma once

#include "core/json.h"
#include "core/luawriter.h"
#include "core/ownstate.h"
#include "core/schemaloader.h"
#include "core/valueschema.h"
#include "luarunner.h"
#include "modules/hyprland/configtext.h"
#include "modules/hyprland/hyprland.h"

#include <algorithm>
#include <initializer_list>
#include <optional>
#include <QByteArray>
#include <QList>
#include <QTest>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <variant>
#include <vector>

// What the tests of the calls for Hyprland's lists share: the schemas that ship with the app, the
// text that the module writes for some values, and a real Lua that runs it.
namespace hyprconfig::tests {

namespace json = core::json;
namespace schema = core::schema;
using core::StoredValue;
using modules::hyprland::configText;

inline const std::vector<schema::SchemaFile> &schemas()
{
    static const std::vector<schema::SchemaFile> files = [] {
        auto read = schema::loadSchemas(HYPRCONFIG_SCHEMA_DIR, modules::hyprland::kId,
                                        modules::hyprland::locations());
        auto *loaded = std::get_if<std::vector<schema::SchemaFile>>(&read);
        if (loaded == nullptr || loaded->size() != 2) {
            qFatal("the schemas of Hyprland are not valid");
        }
        return std::move(*loaded);
    }();
    return files;
}

inline json::Value parsed(std::string_view text)
{
    auto result = json::parse(text, json::schemaFileLimits);
    if (auto *value = std::get_if<json::Value>(&result)) {
        return std::move(*value);
    }
    qFatal("bad JSON in test: %s", std::string(text).c_str());
}

// What the module gets to write when the app's own state has these values.
inline std::vector<StoredValue> readyFor(const schema::SchemaFile &file, std::string_view values)
{
    return core::valuesToRender(file, modules::hyprland::locations(), file.catalog.versions.min(),
                                "config", parsed(values), {})
        .values;
}

// The text of the file, without the comment at its top.
inline std::string textOf(const std::vector<StoredValue> &values)
{
    const std::optional<std::string> text = configText(values);
    return text.has_value() ? text->substr(configText({}).value_or("").size()) : "refused";
}

inline std::string textFor(const schema::SchemaFile &file, std::string_view values)
{
    return textOf(readyFor(file, values));
}

inline StoredValue stored(std::vector<std::string> path, json::Value value)
{
    return {
        .location = modules::hyprland::kCallsLocation,
        .path = std::move(path),
        .monitorAt = {},
        .value = std::move(value),
    };
}

// Prints every call of a function in `hl`, one on each line, with its arguments. Those in `hl.dsp`
// give a value, which is shown where it is used.
inline constexpr std::string_view kLuaCalls = R"lua(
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
inline void runInLua(const std::string &text, QList<QByteArray> &calls)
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

// The enum of a field in the items of a list, in this schema.
inline std::vector<std::string> choicesOf(const schema::SchemaFile &file, const char *option,
                                          const char *field)
{
    const schema::Option *list = file.catalog.find(option);
    if (list == nullptr) {
        qFatal("no option called %s", option);
    }
    const schema::ValueSchema &group = schema::resolved(*list->value.items);
    std::vector<std::string> choices;
    for (const json::Value &choice : group.findField(field)->schema->scalar.enumValues) {
        choices.emplace_back(choice.string());
    }
    return choices;
}

// The text for one item of a list, as in the file.
inline std::string textForOne(const schema::SchemaFile &file, const char *list,
                              const std::string &item)
{
    const std::string text =
        textFor(file, R"({"calls": {")" + std::string(list) + "\": [" + item + "]}}");
    return text.empty() ? text : text.substr(1); // the empty line above it
}

// With ' in place of ", which moc does not always read well in raw strings.
inline std::string quoted(const char *text)
{
    std::string result(text);
    std::ranges::replace(result, '\'', '"');
    return result;
}

// A text as the Lua above shows it.
inline QByteArray shown(const QByteArray &text)
{
    return "'" + text.toHex() + "'";
}

// A field of an item, its value, and what the call has for it, with ' in place of ".
using FieldRow = std::tuple<const char *, const char *, const char *>;

// The names of the fields in the items of a list, or of a group inside them.
inline std::set<std::string> fieldsOf(const schema::SchemaFile &file, const char *option,
                                      const char *group = nullptr)
{
    const schema::ValueSchema *shape =
        &schema::resolved(*schema::resolved(file.catalog.find(option)->value).items);
    if (group != nullptr) {
        shape = &schema::resolved(*shape->findField(group)->schema);
    }
    std::set<std::string> names;
    for (const schema::Field &field : shape->fields) {
        names.insert(field.name);
    }
    return names;
}

inline std::set<std::string> namesIn(std::span<const FieldRow> rows,
                                     std::initializer_list<const char *> others)
{
    std::set<std::string> names(others.begin(), others.end());
    for (const auto &[field, value, call] : rows) {
        names.insert(field);
    }
    return names;
}

inline void addRows(std::span<const FieldRow> rows)
{
    QTest::addColumn<QByteArray>("field");
    QTest::addColumn<QByteArray>("call");
    for (const auto &[field, value, call] : rows) {
        QTest::addRow("%s %s", field, value)
            << QByteArray::fromStdString(quoted("'") + field + quoted("': ") + quoted(value))
            << QByteArray::fromStdString(quoted(call));
    }
}

} // namespace hyprconfig::tests
