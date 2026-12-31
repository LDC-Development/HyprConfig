#include "core/luacall.h"

#include "core/luawriter.h"

#include <utility>

namespace hyprconfig::core {

LuaText &LuaText::add(LuaCode code)
{
    if (m_text.has_value()) {
        *m_text += code.text();
    }
    return *this;
}

LuaText &LuaText::add(const json::Value &value)
{
    const std::optional<std::string> text = luaValue(value);
    if (m_text.has_value() && text.has_value()) {
        *m_text += *text;
    } else {
        m_text.reset();
    }
    return *this;
}

LuaText &LuaText::add(const LuaText &other)
{
    if (m_text.has_value() && other.m_text.has_value()) {
        *m_text += *other.m_text;
    } else {
        m_text.reset();
    }
    return *this;
}

LuaFields &LuaFields::add(LuaCode name, const json::Value &value)
{
    return add(name, LuaText().add(value));
}

LuaFields &LuaFields::add(LuaCode name, const LuaText &value)
{
    if (!std::exchange(m_isEmpty, false)) {
        m_inside.add(", ");
    }
    m_inside.add(name).add(" = ").add(value);
    return *this;
}

LuaFields &LuaFields::add(const LuaFields &others)
{
    if (!others.m_isEmpty) {
        if (!std::exchange(m_isEmpty, false)) {
            m_inside.add(", ");
        }
        m_inside.add(others.m_inside);
    }
    return *this;
}

LuaText LuaFields::table() const
{
    return m_isEmpty ? LuaText().add("{}") : LuaText().add("{ ").add(m_inside).add(" }");
}

} // namespace hyprconfig::core
