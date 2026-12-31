#include "core/groupfields.h"

#include "core/scalarcheck.h"
#include "core/scalarschema.h"
#include "core/valueedit.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <set>
#include <string_view>
#include <system_error>
#include <utility>

namespace hyprconfig::core::schema {

namespace {

using Kind = ValueSchema::Kind;

std::string foldCase(std::string_view text)
{
    std::string folded(text);
    std::ranges::transform(folded, folded.begin(), [](char c) {
        return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
    });
    return folded;
}

// The same text for the same number, however it is held: 1 and 1.0 are equal (§5.2).
std::string numberText(const json::Value &value)
{
    std::array<char, 32> buffer{};
    const std::optional<std::int64_t> whole = value.integer();
    const auto result =
        whole.has_value()
            ? std::to_chars(buffer.data(), buffer.data() + buffer.size(), *whole)
            : std::to_chars(buffer.data(), buffer.data() + buffer.size(), value.number());
    return {buffer.data(), result.ptr};
}

// A single value as a text that no value of another type has. Nothing for anything else.
std::optional<std::string> textOf(const ScalarSchema &scalar, const json::Value &value)
{
    switch (value.kind()) {
    case json::Kind::Boolean:
        return value.boolean() ? "true" : "false";
    case json::Kind::Integer:
    case json::Kind::Number:
        return std::isfinite(value.number()) ? std::optional('#' + numberText(value))
                                             : std::nullopt;
    case json::Kind::String: {
        const bool folds =
            scalar.enumCaseInsensitive || scalar.string.format == Format::KeyCombination;
        return '"' + (folds ? foldCase(value.string()) : std::string(value.string()));
    }
    case json::Kind::Null:
    case json::Kind::Array:
    case json::Kind::Object:
        break;
    }
    return std::nullopt;
}

} // namespace

const json::Value *valueOfField(const Field &field, const json::Value &group)
{
    const json::Value *value = group.find(field.name);
    return value != nullptr ? value : annotations(*field.schema).defaultValue;
}

// NOLINTNEXTLINE(misc-no-recursion): a condition only names an earlier field.
bool fieldCounts(const ValueSchema &shape, std::size_t index, const json::Value &group)
{
    const std::optional<FieldCondition> &when = shape.fields[index].when;
    if (!when.has_value()) {
        return true;
    }
    const Field &other = shape.fields[when->field];
    const json::Value *value = valueOfField(other, group);
    if (value == nullptr || !fieldCounts(shape, when->field, group)) {
        return false;
    }
    const bool ignoresCase = resolved(*other.schema).scalar.enumCaseInsensitive;
    return isEnumMember(when->values, *value, ignoresCase) == when->isIn;
}

// NOLINTNEXTLINE(misc-no-recursion): bounded by the schema's nesting limit.
json::Value withCountingFields(const ValueSchema &schema, const json::Value &value)
{
    const ValueSchema &shape = resolved(schema);
    if (shape.kind == Kind::List) {
        std::vector<json::Value> items;
        items.reserve(value.items().size());
        for (const json::Value &item : value.items()) {
            items.push_back(withCountingFields(*shape.items, item));
        }
        return json::Value::fromItems(std::move(items));
    }
    std::vector<json::Member> members;
    if (shape.kind == Kind::Group) {
        for (std::size_t i = 0; i < shape.fields.size(); ++i) {
            const Field &field = shape.fields[i];
            const json::Value *part = valueOfField(field, value);
            // What the item has holds no command: the app writes none (isRendered()).
            if (part != nullptr && fieldCounts(shape, i, value) &&
                sameCommands(*field.schema, nullptr, part)) {
                members.push_back(
                    {.key = field.name, .value = withCountingFields(*field.schema, *part)});
            }
        }
    } else if (shape.kind == Kind::Map) {
        for (const json::Member &entry : value.members()) {
            members.push_back(
                {.key = entry.key, .value = withCountingFields(*shape.entries, entry.value)});
        }
    } else {
        return value.clone();
    }
    // The keys come from an object, or are the names of the fields of one group.
    return json::Value::fromMembers(std::move(members)).value_or(json::Value());
}

std::optional<std::string> identityOf(const ValueSchema &list, const json::Value &item)
{
    if (list.uniqueBy.empty() || item.kind() != json::Kind::Object) {
        return std::nullopt;
    }
    const ValueSchema &group = resolved(*list.items);
    std::string identity;
    for (const std::string &name : list.uniqueBy) {
        const Field &field = *group.findField(name);
        const json::Value *value = valueOfField(field, item);
        const std::optional<std::string> text =
            value != nullptr ? textOf(resolved(*field.schema).scalar, *value) : "";
        if (!text.has_value()) {
            return std::nullopt;
        }
        // With its length, so that two texts never run into each other.
        identity += std::to_string(text->size()) + ':' + *text;
    }
    return identity;
}

std::vector<std::size_t> repeatedItems(const ValueSchema &list, std::span<const json::Value> items)
{
    std::vector<std::size_t> repeated;
    std::set<std::string> seen;
    for (std::size_t i = 0; i < items.size() && !list.uniqueBy.empty(); ++i) {
        std::optional<std::string> identity = identityOf(list, items[i]);
        if (identity.has_value() && !seen.insert(*std::move(identity)).second) {
            repeated.push_back(i);
        }
    }
    return repeated;
}

} // namespace hyprconfig::core::schema
