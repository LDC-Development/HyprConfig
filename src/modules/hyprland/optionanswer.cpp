#include "modules/hyprland/optionanswer.h"

#include "core/json.h"
#include "core/schemasyntax.h"

#include <algorithm>
#include <array>
#include <bit>
#include <charconv>
#include <memory>
#include <system_error>
#include <utility>
#include <variant>
#include <vector>

namespace hyprconfig::modules::hyprland {

namespace json = core::json;
namespace schema = core::schema;
using Value = core::OutsideAnswer::Value;
using Kind = schema::ValueSchema::Kind;

namespace {

// An object with one array in it at most.
constexpr json::Limits kLimits{.maxBytes = kMaxAnswerBytes, .maxDepth = 2};

// What Hyprland has inside for a text that nobody set. It reads this as the empty text too.
constexpr std::string_view kEmptyText = "[[EMPTY]]";

constexpr std::array<const char *, 4> kSides = {"top", "right", "bottom", "left"};

// The names that Hyprland gives a value, one for each of its types.
constexpr std::array<std::string_view, 9> kTypeNames = {
    "int", "bool", "float", "vec2", "str", "custom", "css", "gradient", "font_weight",
};

bool isScalar(const schema::ValueSchema &node, schema::ScalarType type)
{
    return node.kind == Kind::Scalar && node.scalar.type == type;
}

bool isColor(const schema::ValueSchema &node)
{
    return isScalar(node, schema::ScalarType::String) &&
           node.scalar.string.format == schema::Format::Color;
}

bool isNumber(const json::Value &value)
{
    return value.kind() == json::Kind::Integer || value.kind() == json::Kind::Number;
}

// The whole of `text` as a number, without a sign other than `-`, a space or anything after it.
template <typename Number> std::optional<Number> wholeNumber(std::string_view text, int base = 10)
{
    Number number{};
    const char *const first = text.data();
    const char *const last = first + text.size();
    const auto [stop, error] = std::from_chars(first, last, number, base);
    if (error != std::errc() || stop != last) {
        return std::nullopt;
    }
    return number;
}

// The parts of `text` between single spaces.
std::vector<std::string_view> wordsOf(std::string_view text)
{
    std::vector<std::string_view> words;
    for (std::size_t space = text.find(' '); space != std::string_view::npos;
         space = text.find(' ')) {
        words.push_back(text.substr(0, space));
        text.remove_prefix(space + 1);
    }
    words.push_back(text);
    return words;
}

// `#RRGGBBAA` from a color as Hyprland keeps it, 0xAARRGGBB.
json::Value colorFrom(std::uint32_t argb)
{
    constexpr std::string_view kDigits = "0123456789ABCDEF";
    const std::uint32_t rgba = std::rotl(argb, 8);
    std::string text = "#";
    for (int shift = 28; shift >= 0; shift -= 4) {
        text += kDigits[(rgba >> static_cast<unsigned>(shift)) & 0xFU];
    }
    return json::Value::fromString(std::move(text));
}

std::optional<json::Value> gapsValue(std::string_view text)
{
    const std::vector<std::string_view> words = wordsOf(text);
    if (words.size() != kSides.size()) {
        return std::nullopt;
    }
    std::vector<json::Member> sides;
    for (std::size_t i = 0; i < kSides.size(); ++i) {
        const auto side = wholeNumber<std::int64_t>(words[i]);
        if (!side.has_value()) {
            return std::nullopt;
        }
        sides.push_back({.key = kSides.at(i), .value = json::Value::fromInteger(*side)});
    }
    return json::Value::fromMembers(std::move(sides));
}

// Such as `ff33ccff 0 45deg`: each color as AARRGGBB in hexadecimal, without leading zeros.
std::optional<json::Value> gradientValue(std::string_view text, bool withAngle)
{
    constexpr std::string_view kUnit = "deg";
    std::vector<std::string_view> words = wordsOf(text);
    std::string_view last = words.back();
    words.pop_back();
    if (words.empty() || !last.ends_with(kUnit)) {
        return std::nullopt;
    }
    last.remove_suffix(kUnit.size());
    const auto angle = wholeNumber<std::int64_t>(last);
    if (!angle.has_value()) {
        return std::nullopt;
    }
    std::vector<json::Value> colors;
    for (const std::string_view word : words) {
        const auto color = wholeNumber<std::uint32_t>(word, 16);
        if (!color.has_value()) {
            return std::nullopt;
        }
        colors.push_back(colorFrom(*color));
    }
    std::vector<json::Member> members;
    members.push_back({.key = "colors", .value = json::Value::fromItems(std::move(colors))});
    if (withAngle) {
        members.push_back({.key = "angle", .value = json::Value::fromInteger(*angle)});
    }
    return json::Value::fromMembers(std::move(members));
}

std::optional<json::Value> copyIf(bool fits, const json::Value &given)
{
    return fits ? std::optional(given.clone()) : std::nullopt;
}

std::optional<json::Value> colorValue(const json::Value &given)
{
    const std::optional<std::int64_t> color = given.integer();
    if (!color.has_value() || !std::in_range<std::uint32_t>(*color)) {
        return std::nullopt;
    }
    return colorFrom(static_cast<std::uint32_t>(*color));
}

std::optional<json::Value> pairValue(const json::Value &given)
{
    return copyIf(given.items().size() == 2 && std::ranges::all_of(given.items(), isNumber), given);
}

std::optional<json::Value> weightValue(std::string_view text)
{
    const auto weight = wholeNumber<std::int64_t>(text);
    return weight.has_value() ? std::optional(json::Value::fromInteger(*weight)) : std::nullopt;
}

json::Value textValue(std::string_view text)
{
    return json::Value::fromString(text == kEmptyText ? std::string() : std::string(text));
}

// The value in HyprConfig's form. `type` is the name that Hyprland gives it.
std::optional<json::Value> convert(std::string_view type, const json::Value &given, AnswerForm form)
{
    // What the types that come as text have in it.
    const std::optional<std::string_view> text =
        given.kind() == json::Kind::String ? std::optional<std::string_view>(given.string())
                                           : std::nullopt;
    switch (form) {
    case AnswerForm::Boolean:
        return copyIf(type == "bool" && given.kind() == json::Kind::Boolean, given);
    case AnswerForm::Integer:
        if (type == "font_weight" && text.has_value()) {
            return weightValue(*text);
        }
        return copyIf(type == "int" && given.kind() == json::Kind::Integer, given);
    case AnswerForm::Number:
        return copyIf(type == "float" && isNumber(given), given);
    case AnswerForm::Color:
        return type == "int" ? colorValue(given) : std::nullopt;
    case AnswerForm::Pair:
        return type == "vec2" ? pairValue(given) : std::nullopt;
    case AnswerForm::Text:
        return type == "str" && text.has_value() ? std::optional(textValue(*text)) : std::nullopt;
    case AnswerForm::Gaps:
        return type == "css" && text.has_value() ? gapsValue(*text) : std::nullopt;
    case AnswerForm::Gradient:
    case AnswerForm::GradientNoAngle:
        return type == "gradient" && text.has_value()
                   ? gradientValue(*text, form == AnswerForm::Gradient)
                   : std::nullopt;
    }
    return std::nullopt;
}

std::optional<AnswerForm> groupForm(const schema::ValueSchema &node)
{
    const bool hasSides =
        std::ranges::all_of(kSides, [&node](const char *side) { return node.findField(side); });
    if (hasSides && node.fields.size() == kSides.size()) {
        return AnswerForm::Gaps;
    }
    const schema::Field *colors = node.findField("colors");
    if (colors == nullptr) {
        return std::nullopt;
    }
    const schema::ValueSchema &list = schema::resolved(*colors->schema);
    if (list.kind != Kind::List || !isColor(schema::resolved(*list.items))) {
        return std::nullopt;
    }
    if (node.fields.size() == 1) {
        return AnswerForm::GradientNoAngle;
    }
    return node.fields.size() == 2 && node.findField("angle") != nullptr
               ? std::optional(AnswerForm::Gradient)
               : std::nullopt;
}

} // namespace

std::optional<AnswerForm> answerForm(const schema::ValueSchema &schema)
{
    const schema::ValueSchema &node = schema::resolved(schema);
    if (node.kind == Kind::Group) {
        return groupForm(node);
    }
    if (node.kind == Kind::List) {
        return node.minItems == 2 && node.maxItems == 2 &&
                       isScalar(schema::resolved(*node.items), schema::ScalarType::Number)
                   ? std::optional(AnswerForm::Pair)
                   : std::nullopt;
    }
    if (node.kind != Kind::Scalar || !node.scalar.type.has_value()) {
        return std::nullopt;
    }
    switch (*node.scalar.type) {
    case schema::ScalarType::Boolean:
        return AnswerForm::Boolean;
    case schema::ScalarType::Integer:
        return AnswerForm::Integer;
    case schema::ScalarType::Number:
        return AnswerForm::Number;
    case schema::ScalarType::String:
        break;
    }
    return isColor(node) ? AnswerForm::Color : AnswerForm::Text;
}

std::optional<std::string> optionName(std::span<const std::string> path)
{
    if (path.empty() || !std::ranges::all_of(path, schema::isLuaPathSegment)) {
        return std::nullopt;
    }
    std::string name;
    for (const std::string &key : path) {
        name += name.empty() ? "" : ".";
        name += key;
    }
    return name;
}

Value readOptionAnswer(std::string_view output, std::string_view name,
                       std::optional<AnswerForm> form)
{
    // Hyprland does not escape text. So a `\` belongs to it, as in a regular expression, but JSON
    // would read `\b` as another character.
    if (output.find('\\') != std::string_view::npos) {
        return {};
    }
    const auto parsed = json::parse(output, kLimits);
    const auto *root = std::get_if<json::Value>(&parsed);
    if (root == nullptr || root->members().size() != 3) {
        return {};
    }
    const json::Value *option = root->find("option");
    const json::Value *set = root->find("set");
    const auto given = std::ranges::find_if(root->members(), [](const json::Member &member) {
        return std::ranges::find(kTypeNames, member.key) != kTypeNames.end();
    });
    if (option == nullptr || option->kind() != json::Kind::String || option->string() != name ||
        set == nullptr || set->kind() != json::Kind::Boolean || given == root->members().end()) {
        return {};
    }
    if (!set->boolean()) {
        return {.state = Value::State::NotSet, .value = nullptr};
    }
    std::optional<json::Value> value =
        form.has_value() ? convert(given->key, given->value, *form) : std::nullopt;
    if (!value.has_value()) {
        return {};
    }
    return {
        .state = Value::State::Set,
        .value = std::make_shared<const json::Value>(*std::move(value)),
    };
}

bool saysNoErrors(std::string_view output)
{
    const auto parsed = json::parse(output, kLimits);
    const auto *root = std::get_if<json::Value>(&parsed);
    // Without errors, Hyprland answers with one empty text.
    return root != nullptr && root->kind() == json::Kind::Array &&
           std::ranges::all_of(root->items(), [](const json::Value &line) {
               return line.kind() == json::Kind::String && line.string().empty();
           });
}

} // namespace hyprconfig::modules::hyprland
