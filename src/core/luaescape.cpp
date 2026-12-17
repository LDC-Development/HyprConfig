#include "core/luaescape.h"

namespace hyprconfig::core {

namespace {

constexpr unsigned char firstPrintableAscii = 0x20; // space
constexpr unsigned char lastPrintableAscii = 0x7E;  // '~'

// Appends `\ddd`, always with three digits.
void appendDecimalEscape(std::string &out, unsigned char byte)
{
    out += '\\';
    out += static_cast<char>('0' + (byte / 100));
    out += static_cast<char>('0' + ((byte / 10) % 10));
    out += static_cast<char>('0' + (byte % 10));
}

} // namespace

std::string luaStringLiteral(std::string_view text)
{
    std::string out;
    out.reserve(text.size() + 2);
    out += '"';

    for (const char c : text) {
        const auto byte = static_cast<unsigned char>(c);
        switch (byte) {
        case '"':
            out += R"(\")";
            break;
        case '\\':
            out += R"(\\)";
            break;
        case '\n':
            out += R"(\n)";
            break;
        case '\r':
            out += R"(\r)";
            break;
        case '\t':
            out += R"(\t)";
            break;
        default:
            if (byte >= firstPrintableAscii && byte <= lastPrintableAscii) {
                out += c;
            } else {
                appendDecimalEscape(out, byte);
            }
            break;
        }
    }

    out += '"';
    return out;
}

} // namespace hyprconfig::core
