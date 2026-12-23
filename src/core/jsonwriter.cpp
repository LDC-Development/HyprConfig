#include "core/jsonwriter.h"

#include "core/scalarcheck.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <QByteArray>
#include <QLocale>
#include <string_view>
#include <utility>
#include <vector>

namespace hyprconfig::core::json {

namespace {

constexpr std::size_t kIndent = 4;

class Writer
{
  public:
    explicit Writer(std::size_t maxDepth) : m_maxDepth(maxDepth) {}

    // Adds `value`, which is at `depth`. False when it cannot be written.
    bool add(const Value &value, std::size_t depth) // NOLINT(misc-no-recursion)
    {
        switch (value.kind()) {
        case Kind::Null:
            m_text += "null";
            return true;
        case Kind::Boolean:
            m_text += value.boolean() ? "true" : "false";
            return true;
        case Kind::Integer:
        case Kind::Number:
            return addNumber(value);
        case Kind::String:
            return addString(value.string());
        case Kind::Array:
            return depth < m_maxDepth && addItems(value, depth + 1);
        case Kind::Object:
            return depth < m_maxDepth && addMembers(value, depth + 1);
        }
        return false;
    }

    std::string m_text;

  private:
    void startLine(std::size_t depth) { m_text.append(depth * kIndent, ' '); }

    void endLine(bool last) { m_text += last ? "\n" : ",\n"; }

    bool addItems(const Value &value, std::size_t depth) // NOLINT(misc-no-recursion)
    {
        m_text += "[\n";
        for (const Value &item : value.items()) {
            startLine(depth);
            if (!add(item, depth)) {
                return false;
            }
            endLine(&item == &value.items().back());
        }
        startLine(depth - 1);
        m_text += ']';
        return true;
    }

    bool addMembers(const Value &value, std::size_t depth) // NOLINT(misc-no-recursion)
    {
        std::vector<const Member *> sorted;
        sorted.reserve(value.members().size());
        for (const Member &member : value.members()) {
            sorted.push_back(&member);
        }
        // By the bytes of the key, as Qt does.
        std::ranges::sort(sorted, {},
                          [](const Member *member) -> std::string_view { return member->key; });
        m_text += "{\n";
        for (const Member *member : sorted) {
            startLine(depth);
            if (!addString(member->key)) {
                return false;
            }
            m_text += ": ";
            if (!add(member->value, depth)) {
                return false;
            }
            endLine(member == sorted.back());
        }
        startLine(depth - 1);
        m_text += '}';
        return true;
    }

    bool addNumber(const Value &value)
    {
        if (const auto whole = value.integer()) {
            m_text += std::to_string(*whole);
            return true;
        }
        const double number = value.number();
        if (!std::isnormal(number)) { // zero is a whole number, so it does not get here
            return false;
        }
        // What QJsonDocument calls for a number: the same digits, the same exponent.
        const QByteArray digits = QByteArray::number(number, 'g', QLocale::FloatingPointShortest);
        m_text.append(digits.constData(), static_cast<std::size_t>(digits.size()));
        return true;
    }

    bool addString(std::string_view text)
    {
        if (!schema::codePointCount(text)) {
            return false;
        }
        m_text += '"';
        for (const char c : text) {
            if (c == '\0') {
                return false;
            }
            addCharacter(c);
        }
        m_text += '"';
        return true;
    }

    void addCharacter(char c)
    {
        switch (c) {
        case '"':
            m_text += "\\\"";
            return;
        case '\\':
            m_text += "\\\\";
            return;
        case '\b':
            m_text += "\\b";
            return;
        case '\f':
            m_text += "\\f";
            return;
        case '\n':
            m_text += "\\n";
            return;
        case '\r':
            m_text += "\\r";
            return;
        case '\t':
            m_text += "\\t";
            return;
        default:
            break;
        }
        const auto byte = static_cast<unsigned char>(c);
        if (byte >= 0x20) {
            m_text += c;
            return;
        }
        constexpr std::string_view kHex = "0123456789abcdef";
        m_text += "\\u00";
        m_text += kHex[byte >> 4U];
        m_text += kHex[byte & 0xFU];
    }

    std::size_t m_maxDepth;
};

} // namespace

std::optional<std::string> write(const Value &value, const Limits &limits)
{
    Writer writer(std::min(limits.maxDepth, maxDepthCeiling));
    if (!writer.add(value, 0)) {
        return std::nullopt;
    }
    writer.m_text += '\n';
    if (writer.m_text.size() > limits.maxBytes) {
        return std::nullopt;
    }
    return std::move(writer.m_text);
}

} // namespace hyprconfig::core::json
