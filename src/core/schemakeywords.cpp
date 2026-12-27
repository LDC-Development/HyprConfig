#include "core/schemakeywords.h"

#include "core/duplicates.h"
#include "core/scalarcheck.h"

#include <algorithm>
#include <limits>
#include <utility>

namespace hyprconfig::core::schema::detail {

SchemaError error(SchemaErrorCode code, std::size_t member, std::optional<IssueCode> valueIssue)
{
    SchemaError failure;
    failure.code = code;
    failure.member = member;
    failure.valueIssue = valueIssue;
    return failure;
}

SchemaError inChild(SchemaError failure, std::size_t step)
{
    failure.path.insert(failure.path.begin(), step);
    return failure;
}

std::size_t memberIndex(const json::Value &node, std::string_view key)
{
    const auto all = node.members();
    for (std::size_t i = 0; i < all.size(); ++i) {
        if (all[i].key == key) {
            return i;
        }
    }
    return kNoMember;
}

bool isNumber(const json::Value &value)
{
    return value.kind() == json::Kind::Integer || value.kind() == json::Kind::Number;
}

std::optional<SchemaError> checkObject(const json::Value &node, std::span<const FieldRule> rules)
{
    if (node.kind() != json::Kind::Object) {
        return error(SchemaErrorCode::NotAnObject);
    }
    const auto all = node.members();
    for (std::size_t i = 0; i < all.size(); ++i) {
        const auto rule = std::ranges::find(rules, std::string_view(all[i].key), &FieldRule::name);
        if (rule == rules.end()) {
            return error(SchemaErrorCode::UnknownKeyword, i);
        }
        if (rule->kind && all[i].value.kind() != *rule->kind) {
            return error(SchemaErrorCode::WrongKeywordType, i);
        }
    }
    for (const FieldRule &rule : rules) {
        if (rule.required && node.find(rule.name) == nullptr) {
            return error(SchemaErrorCode::MissingKeyword);
        }
    }
    return std::nullopt;
}

std::optional<SchemaError> readText(const json::Value &object, std::string_view name, TextKind kind,
                                    std::string &out)
{
    const json::Value *value = object.find(name);
    if (value == nullptr) {
        return std::nullopt;
    }
    if (checkText(value->string(), kind)) {
        return error(SchemaErrorCode::BadText, memberIndex(object, name));
    }
    out = std::string(value->string());
    return std::nullopt;
}

std::optional<SchemaError> readName(const json::Value &object, std::string_view name,
                                    bool (*valid)(std::string_view), std::string &out)
{
    const json::Value *value = object.find(name);
    if (value == nullptr) {
        return std::nullopt;
    }
    if (!valid(value->string())) {
        return error(SchemaErrorCode::BadKeywordValue, memberIndex(object, name));
    }
    out = std::string(value->string());
    return std::nullopt;
}

std::optional<SchemaError> readSearchWords(const json::Value &words, std::size_t at,
                                           std::vector<std::string> &out)
{
    if (words.kind() != json::Kind::Array) {
        return error(SchemaErrorCode::WrongKeywordType, at);
    }
    const auto items = words.items();
    if (items.size() > kMaxSearchWords) {
        return error(SchemaErrorCode::BadKeywordValue, at);
    }
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (items[i].kind() != json::Kind::String) {
            return inChild(error(SchemaErrorCode::WrongKeywordType, i), at);
        }
        if (checkText(items[i].string(), TextKind::SearchWord)) {
            return inChild(error(SchemaErrorCode::BadText, i), at);
        }
        out.emplace_back(items[i].string());
    }
    return std::nullopt;
}

std::optional<SchemaError> readVersion(const json::Value &object, std::string_view name,
                                       std::optional<Version> &out)
{
    const json::Value *value = object.find(name);
    if (value == nullptr) {
        return std::nullopt;
    }
    if (value->kind() != json::Kind::String) {
        return error(SchemaErrorCode::WrongKeywordType, memberIndex(object, name));
    }
    out = parseVersion(value->string());
    if (!out) {
        return error(SchemaErrorCode::BadKeywordValue, memberIndex(object, name));
    }
    return std::nullopt;
}

std::optional<SchemaError> readBoolean(const Members &members, Keyword keyword, bool &out)
{
    if (const json::Value *value = members.value(keyword)) {
        if (value->kind() != json::Kind::Boolean) {
            return error(SchemaErrorCode::WrongKeywordType, members.index(keyword));
        }
        out = value->boolean();
    }
    return std::nullopt;
}

std::optional<SchemaError> readText(const Members &members, Keyword keyword, TextKind kind,
                                    std::string &out)
{
    if (const json::Value *value = members.value(keyword)) {
        if (value->kind() != json::Kind::String) {
            return error(SchemaErrorCode::WrongKeywordType, members.index(keyword));
        }
        if (checkText(value->string(), kind)) {
            return error(SchemaErrorCode::BadText, members.index(keyword));
        }
        out = std::string(value->string());
    }
    return std::nullopt;
}

std::optional<SchemaError> readCount(const Members &members, Keyword keyword,
                                     std::optional<std::size_t> &out)
{
    if (const json::Value *value = members.value(keyword)) {
        if (!isNumber(*value)) {
            return error(SchemaErrorCode::WrongKeywordType, members.index(keyword));
        }
        const std::optional<std::int64_t> whole = value->integer();
        if (!value->isWholeNumber() || !whole || *whole < 0) {
            return error(SchemaErrorCode::BadKeywordValue, members.index(keyword));
        }
        // Saturates where std::size_t is narrower than std::int64_t; any count that large is
        // over every limit anyway.
        out = std::cmp_greater(*whole, std::numeric_limits<std::size_t>::max())
                  ? std::numeric_limits<std::size_t>::max()
                  : static_cast<std::size_t>(*whole);
    }
    return std::nullopt;
}

namespace {

bool hasType(const json::Value &value, ScalarType type)
{
    switch (type) {
    case ScalarType::Boolean:
        return value.kind() == json::Kind::Boolean;
    case ScalarType::Integer:
        return value.isWholeNumber();
    case ScalarType::Number:
        return isNumber(value);
    case ScalarType::String:
        return value.kind() == json::Kind::String;
    }
    return false; // Only reached for a value outside the enum.
}

} // namespace

std::optional<SchemaError> readComparedValues(const json::Value &node, std::size_t at, bool isList,
                                              ScalarType type, std::span<const json::Value> allowed,
                                              std::vector<json::Value> &out)
{
    const json::Value &operand = node.members()[at].value;
    std::span<const json::Value> values(&operand, 1);
    if (isList) {
        if (operand.kind() != json::Kind::Array) {
            return error(SchemaErrorCode::WrongKeywordType, at);
        }
        values = operand.items();
        if (values.empty()) {
            return error(SchemaErrorCode::BadKeywordValue, at);
        }
        // More values than the `enum` has: one is not in it, or is repeated. Said before comparing
        // each one with the whole `enum`, so a long list costs nothing.
        if (!allowed.empty() && values.size() > allowed.size()) {
            return error(SchemaErrorCode::BadConditionValue, at);
        }
    }
    for (const json::Value &value : values) {
        if (!hasType(value, type) || (!allowed.empty() && !isEnumMember(allowed, value, false))) {
            return error(SchemaErrorCode::BadConditionValue, at);
        }
        out.push_back(value.clone());
    }
    if (!duplicateItems(values).empty()) {
        return error(SchemaErrorCode::Repeated, at);
    }
    return std::nullopt;
}

std::optional<SchemaError> findKeywords(const json::Value &node, NodeContext context,
                                        Members &members)
{
    const auto all = node.members();
    for (std::size_t i = 0; i < all.size(); ++i) {
        const std::string_view key = all[i].key;
        if (const std::optional<Keyword> keyword =
                lookUp<decltype(kKeywords), Keyword>(kKeywords, key)) {
            members.set(*keyword, i);
        } else if (context.field && key == kFieldCondition) {
            continue;
        } else if (!context.optionRoot ||
                   std::ranges::find(kRootOnlyKeywords, key) == kRootOnlyKeywords.end()) {
            return error(SchemaErrorCode::UnknownKeyword, i);
        }
    }
    return std::nullopt;
}

} // namespace hyprconfig::core::schema::detail
