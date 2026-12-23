#include "core/storedcolor.h"

#include "core/characters.h"
#include "core/scalarcheck.h"

#include <algorithm>
#include <cstddef>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace hyprconfig::core::schema {

namespace {

using Kind = ValueSchema::Kind;
using ChangeText = std::function<std::string(std::string_view)>;

constexpr std::size_t kOpaqueLength = 7; // #RRGGBB
constexpr std::size_t kAlphaLength = 2;
constexpr std::string_view kRgbaStart = "rgba(";
constexpr std::string_view kRgbaEnd = ")";

// `value` with `change` applied to the text of every color.
// NOLINTNEXTLINE(misc-no-recursion): bounded by the schema's nesting limit.
json::Value changeColors(const ValueSchema &node, const json::Value &value,
                         const ChangeText &change)
{
    const ValueSchema &shape = resolved(node);
    if (shape.kind == Kind::Scalar && value.kind() == json::Kind::String &&
        shape.scalar.string.format == Format::Color) {
        return json::Value::fromString(change(value.string()));
    }
    if (shape.kind == Kind::List && value.kind() == json::Kind::Array) {
        std::vector<json::Value> items;
        items.reserve(value.items().size());
        for (const json::Value &item : value.items()) {
            items.push_back(changeColors(*shape.items, item, change));
        }
        return json::Value::fromItems(std::move(items));
    }
    if ((shape.kind == Kind::Group || shape.kind == Kind::Map) &&
        value.kind() == json::Kind::Object) {
        std::vector<json::Member> members;
        members.reserve(value.members().size());
        for (const json::Member &member : value.members()) {
            const Field *field = shape.findField(member.key);
            const ValueSchema *child = field != nullptr ? field->schema.get() : shape.entries.get();
            members.push_back({
                .key = member.key,
                .value = child != nullptr ? changeColors(*child, member.value, change)
                                          : member.value.clone(),
            });
        }
        // The keys are those of an object, so none repeats.
        return json::Value::fromMembers(std::move(members)).value_or(json::Value());
    }
    return value.clone();
}

std::string readColor(std::string_view text, ColorEncoding encoding)
{
    switch (encoding) {
    case ColorEncoding::HexRgba:
    case ColorEncoding::HexRgb:
        break;
    case ColorEncoding::HexArgb:
        if (isColor(text, true) && text.size() > kOpaqueLength) {
            const std::string_view digits = text.substr(1);
            return "#" + std::string(digits.substr(kAlphaLength)) +
                   std::string(digits.substr(0, kAlphaLength));
        }
        break;
    case ColorEncoding::HyprRgba:
        if (text.starts_with(kRgbaStart) && text.ends_with(kRgbaEnd)) {
            text.remove_prefix(kRgbaStart.size());
            std::string color = "#" + std::string(text.substr(0, text.size() - kRgbaEnd.size()));
            if (isColor(color, true) && color.size() > kOpaqueLength) {
                return color;
            }
            return std::string(kRgbaStart) + std::string(text);
        }
        break;
    }
    return std::string(text);
}

std::string writeColor(std::string_view text, ColorEncoding encoding)
{
    if (!isColor(text, true)) {
        return std::string(text);
    }
    const std::string color(text.substr(1, kOpaqueLength - 1));
    const std::string alpha(text.size() > kOpaqueLength ? text.substr(kOpaqueLength) : "FF");
    switch (encoding) {
    case ColorEncoding::HexRgba:
        break;
    case ColorEncoding::HexArgb:
        return "#" + alpha + color;
    case ColorEncoding::HexRgb:
        return "#" + color;
    case ColorEncoding::HyprRgba:
        return std::string(kRgbaStart) + color + alpha + std::string(kRgbaEnd);
    }
    return "#" + color + alpha;
}

} // namespace

json::Value readColors(const ValueSchema &schema, const json::Value &stored, ColorEncoding encoding)
{
    return changeColors(schema, stored,
                        [encoding](std::string_view text) { return readColor(text, encoding); });
}

json::Value writeColors(const ValueSchema &schema, const json::Value &value, ColorEncoding encoding,
                        const json::Value *stored)
{
    std::map<std::string, std::string, std::less<>> asStored;
    if (stored != nullptr) {
        // Only to visit the colors: the copy it makes is not used.
        const json::Value visited =
            changeColors(schema, *stored, [&asStored, encoding](std::string_view text) {
                asStored.try_emplace(readColor(text, encoding), text);
                return std::string();
            });
    }
    return changeColors(schema, value, [&asStored, encoding](std::string_view text) {
        const auto found = asStored.find(text);
        return found != asStored.end() ? found->second : writeColor(text, encoding);
    });
}

} // namespace hyprconfig::core::schema
