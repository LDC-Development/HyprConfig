#include "core/luawriter.h"

#include "core/luaescape.h"
#include "core/schemasyntax.h"

#include <array>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <map>
#include <string_view>
#include <system_error>
#include <utility>

namespace hyprconfig::core {

namespace {

// A table on the way to the values, or a value.
struct Node
{
    // By the text of the key in Lua: a bare name, or `["…"]` for a monitor. add() refuses a table
    // with both, where `gaps` and `["gaps"]` would be the same key to Lua.
    std::map<std::string, Node> children;
    const json::Value *value = nullptr;
    bool holdsMonitors = false;
};

std::string stringKey(std::string_view key)
{
    return "[" + luaStringLiteral(key) + "]";
}

// Enough for any std::int64_t and for the shortest form of any double.
using NumberBuffer = std::array<char, 32>;

template <typename Number> std::string numberText(Number number)
{
    NumberBuffer buffer{};
    const auto [end, error] = std::to_chars(buffer.data(), buffer.data() + buffer.size(), number);
    return error == std::errc() ? std::string(buffer.data(), end) : std::string();
}

class Writer
{
  public:
    // Whether the value found its place.
    bool add(const StoredValue &stored)
    {
        // Each key is one table deeper.
        if (stored.path.empty() || stored.path.size() > kMaxLuaNesting) {
            return false;
        }
        Node *node = &m_root;
        for (std::size_t i = 0; i < stored.path.size(); ++i) {
            const bool isMonitor = stored.monitorAt == i;
            if (!isMonitor && !schema::isLuaPathSegment(stored.path[i])) {
                return false;
            }
            if (node->value != nullptr ||
                (!node->children.empty() && node->holdsMonitors != isMonitor)) {
                return false;
            }
            node->holdsMonitors = isMonitor;
            node = &node->children[isMonitor ? stringKey(stored.path[i]) : stored.path[i]];
        }
        if (node->value != nullptr || !node->children.empty()) {
            return false;
        }
        node->value = &stored.value;
        return true;
    }

    std::optional<std::string> finish()
    {
        if (m_root.children.empty()) {
            return "{}";
        }
        if (!writeTable(m_root, 1)) {
            return std::nullopt;
        }
        return std::move(m_text);
    }

    std::optional<std::string> valueAlone(const json::Value &value)
    {
        return writeValue(value, 1) ? std::optional(std::move(m_text)) : std::nullopt;
    }

  private:
    // One line for each key. NOLINTNEXTLINE(misc-no-recursion): bounded by kMaxLuaNesting.
    bool writeTable(const Node &node, std::size_t depth)
    {
        if (depth > kMaxLuaNesting) {
            return false;
        }
        m_text += "{\n";
        for (const auto &[key, child] : node.children) {
            indent(depth);
            m_text += key + " = ";
            if (child.value != nullptr ? !writeValue(*child.value, depth + 1)
                                       : !writeTable(child, depth + 1)) {
                return false;
            }
            m_text += ",\n";
        }
        indent(depth - 1);
        m_text += '}';
        return true;
    }

    // On one line. NOLINTNEXTLINE(misc-no-recursion): bounded by kMaxLuaNesting.
    bool writeValue(const json::Value &value, std::size_t depth)
    {
        switch (value.kind()) {
        case json::Kind::Null:
            return false;
        case json::Kind::Boolean:
            m_text += value.boolean() ? "true" : "false";
            return true;
        case json::Kind::Integer:
        case json::Kind::Number:
            return writeNumber(value);
        case json::Kind::String:
            m_text += luaStringLiteral(value.string());
            return true;
        case json::Kind::Array:
        case json::Kind::Object:
            return writeItems(value, depth);
        }
        return false;
    }

    bool writeNumber(const json::Value &value)
    {
        // Lua reads `1e+05` as a float, and Hyprland refuses a float for an integer option. So a
        // whole number never gets an exponent, however it is held.
        if (const std::optional<std::int64_t> whole = value.integer()) {
            m_text += numberText(*whole);
            return true;
        }
        if (!std::isfinite(value.number())) {
            return false;
        }
        m_text += numberText(value.number());
        return true;
    }

    // A list or an object inside a value. NOLINTNEXTLINE(misc-no-recursion): as above.
    bool writeItems(const json::Value &value, std::size_t depth)
    {
        if (depth > kMaxLuaNesting) {
            return false;
        }
        std::string_view before = "{ ";
        for (const json::Value &item : value.items()) {
            m_text += std::exchange(before, ", ");
            if (!writeValue(item, depth + 1)) {
                return false;
            }
        }
        std::map<std::string_view, const json::Value *> members; // sorted
        for (const json::Member &member : value.members()) {
            members.emplace(member.key, &member.value);
        }
        for (const auto &[key, member] : members) {
            m_text += std::exchange(before, ", ");
            m_text += stringKey(key) + " = ";
            if (!writeValue(*member, depth + 1)) {
                return false;
            }
        }
        m_text += before == "{ " ? "{}" : " }";
        return true;
    }

    void indent(std::size_t depth)
    {
        constexpr std::size_t spaces = 4;
        m_text.append(depth * spaces, ' ');
    }

    Node m_root;
    std::string m_text;
};

} // namespace

std::optional<std::string> luaTable(std::span<const StoredValue> values)
{
    std::vector<const StoredValue *> all;
    all.reserve(values.size());
    for (const StoredValue &value : values) {
        all.push_back(&value);
    }
    return luaTable(all);
}

std::optional<std::string> luaTable(std::span<const StoredValue *const> values)
{
    Writer writer;
    for (const StoredValue *value : values) {
        if (!writer.add(*value)) {
            return std::nullopt;
        }
    }
    return writer.finish();
}

std::optional<std::string> luaValue(const json::Value &value)
{
    return Writer().valueAlone(value);
}

} // namespace hyprconfig::core
