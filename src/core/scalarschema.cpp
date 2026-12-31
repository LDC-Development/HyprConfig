#include "core/scalarschema.h"

#include "core/commandtext.h"
#include "core/schemakeywords.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <span>
#include <string_view>
#include <utility>

namespace hyprconfig::core::schema {

namespace {

using detail::error;
using detail::findKeywords;
using detail::inChild;
using detail::isNumber;
using detail::Keyword;
using detail::kKeywordCount;
using detail::lookUp;
using detail::Members;
using detail::readBoolean;
using detail::readCount;
using detail::readText;

constexpr auto kScalarTypes = std::to_array<std::pair<std::string_view, ScalarType>>({
    {"boolean", ScalarType::Boolean},
    {"integer", ScalarType::Integer},
    {"number", ScalarType::Number},
    {"string", ScalarType::String},
});

constexpr auto kAnyTypeNames = std::to_array<std::pair<std::string_view, AnyTypeName>>({
    {"boolean", AnyTypeName::Boolean},
    {"integer", AnyTypeName::Integer},
    {"number", AnyTypeName::Number},
    {"string", AnyTypeName::String},
    {"array-of-string", AnyTypeName::ArrayOfString},
});

constexpr auto kUnits = std::to_array<std::pair<std::string_view, Unit>>({
    {"px", Unit::Px},
    {"pt", Unit::Pt},
    {"ms", Unit::Ms},
    {"s", Unit::S},
    {"min", Unit::Min},
    {"percent", Unit::Percent},
    {"degrees", Unit::Degrees},
    {"hz", Unit::Hz},
});

std::optional<SchemaError> readBound(const Members &members, Keyword keyword,
                                     std::optional<double> &out)
{
    if (const json::Value *value = members.value(keyword)) {
        if (!isNumber(*value)) {
            return error(SchemaErrorCode::WrongKeywordType, members.index(keyword));
        }
        if (!std::isfinite(value->number())) {
            return error(SchemaErrorCode::BadKeywordValue, members.index(keyword));
        }
        out = value->number();
    }
    return std::nullopt;
}

// Whether an integer within ±(2^53 - 1) fits the bounds. A bound need not be whole (minimum 1.5
// means 2), as in JSON Schema.
bool hasIntegerValue(const NumberRules &rules)
{
    const auto safe = static_cast<double>(kMaxSafeInteger);
    double low = -safe;
    double high = safe;
    if (rules.minimum) {
        low = std::max(low, std::ceil(*rules.minimum));
    }
    if (rules.exclusiveMinimum) {
        low = std::max(low, std::floor(*rules.exclusiveMinimum) + 1);
    }
    if (rules.maximum) {
        high = std::min(high, std::floor(*rules.maximum));
    }
    if (rules.exclusiveMaximum) {
        high = std::min(high, std::ceil(*rules.exclusiveMaximum) - 1);
    }
    return low <= high;
}

// The smallest and the largest double the bounds allow. An exclusive bound gives the next double
// inward, so two adjacent doubles as exclusive bounds leave an empty range.
std::pair<double, double> doubleRange(const NumberRules &rules)
{
    constexpr double infinity = std::numeric_limits<double>::infinity();
    double low = -std::numeric_limits<double>::max();
    double high = std::numeric_limits<double>::max();
    if (rules.minimum) {
        low = *rules.minimum;
    } else if (rules.exclusiveMinimum) {
        low = std::nextafter(*rules.exclusiveMinimum, infinity);
    }
    if (rules.maximum) {
        high = *rules.maximum;
    } else if (rules.exclusiveMaximum) {
        high = std::nextafter(*rules.exclusiveMaximum, -infinity);
    }
    return {low, high};
}

// Whether any finite double fits the bounds.
bool hasNumberValue(const NumberRules &rules)
{
    const auto [low, high] = doubleRange(rules);
    return low <= high;
}

// Whether a double with a fractional part fits the bounds. Only doubles of magnitude below 2^52
// can have one.
bool hasFractionalValue(const NumberRules &rules)
{
    constexpr double edge = 4503599627370496.0; // 2^52
    auto [low, high] = doubleRange(rules);
    low = std::max(low, std::nextafter(-edge, 0.0));
    high = std::min(high, std::nextafter(edge, 0.0));
    // Past an integer `low`, the next double up is already fractional.
    return low <= high && (low != std::floor(low) || low < high);
}

// Whether the bounds leave at least one valid value (§5.1). With x-anyType listing both integer
// and number, a whole value is checked as an integer (§5.8), so it must be within ±(2^53 - 1);
// only a value with a fractional part is checked as a number.
bool boundsLeaveAValue(const NumberRules &rules, bool integer, bool number)
{
    if (integer && hasIntegerValue(rules)) {
        return true;
    }
    if (number) {
        return integer ? hasFractionalValue(rules) : hasNumberValue(rules);
    }
    return !integer;
}

bool lists(const std::vector<AnyTypeName> &names, AnyTypeName name)
{
    return std::ranges::find(names, name) != names.end();
}

// Which keywords may appear on a node of this type (§5.1, §5.7, §5.8).
bool allowed(Keyword keyword, const ScalarSchema &schema)
{
    switch (keyword) {
    case Keyword::Type:
        return schema.type.has_value();
    case Keyword::AnyType:
        return !schema.anyTypes.empty();
    case Keyword::Title:
    case Keyword::Description:
    case Keyword::Default:
    case Keyword::Deprecated:
    case Keyword::ReadOnly:
    case Keyword::Comment:
        return true;
    default:
        break;
    }

    const bool anyType = !schema.anyTypes.empty();
    const bool numeric = schema.type == ScalarType::Integer || schema.type == ScalarType::Number ||
                         lists(schema.anyTypes, AnyTypeName::Integer) ||
                         lists(schema.anyTypes, AnyTypeName::Number);
    const bool string = schema.type == ScalarType::String;
    const bool arrayOfString = lists(schema.anyTypes, AnyTypeName::ArrayOfString);
    const bool textual = string || lists(schema.anyTypes, AnyTypeName::String) || arrayOfString;
    const bool enumerable = schema.type == ScalarType::String || schema.type == ScalarType::Integer;

    switch (keyword) {
    case Keyword::Minimum:
    case Keyword::Maximum:
    case Keyword::ExclusiveMinimum:
    case Keyword::ExclusiveMaximum:
    case Keyword::Unit:
    case Keyword::Step:
        return numeric;
    case Keyword::MinLength:
    case Keyword::MaxLength:
        return textual;
    case Keyword::Format:
    case Keyword::Alpha:
        return string;
    case Keyword::MinItems:
    case Keyword::MaxItems:
    case Keyword::Ordered:
        return arrayOfString;
    case Keyword::Enum:
    case Keyword::EnumLabels:
    case Keyword::EnumDescriptions:
        return enumerable;
    case Keyword::EnumCaseInsensitive:
        return string;
    case Keyword::Executes:
        // A string, or an x-anyType that lists only string and array-of-string (§5.7).
        return string || (anyType && std::ranges::all_of(schema.anyTypes, [](AnyTypeName name) {
                              return name == AnyTypeName::String ||
                                     name == AnyTypeName::ArrayOfString;
                          }));
    default:
        return false; // Ref and the composite keywords
    }
}

std::optional<SchemaError> readTypeName(const json::Value &type, std::size_t at,
                                        ScalarSchema &schema)
{
    if (type.kind() != json::Kind::String) {
        return error(SchemaErrorCode::WrongKeywordType, at);
    }
    const std::string_view name = type.string();
    if (name == "array" || name == "object") {
        return error(SchemaErrorCode::NotSupportedYet, at);
    }
    schema.type = lookUp<decltype(kScalarTypes), ScalarType>(kScalarTypes, name);
    if (!schema.type) {
        return error(SchemaErrorCode::BadKeywordValue, at); // `null` is not a type (§5.2)
    }
    schema.number.integer = schema.type == ScalarType::Integer;
    return std::nullopt;
}

// §5.8: 2 to 5 distinct names from the closed list, kept in the schema's order.
std::optional<SchemaError> readAnyType(const json::Value &anyType, std::size_t at,
                                       ScalarSchema &schema)
{
    if (anyType.kind() != json::Kind::Array) {
        return error(SchemaErrorCode::WrongKeywordType, at);
    }
    const auto items = anyType.items();
    if (items.size() < 2 || items.size() > 5) {
        return error(SchemaErrorCode::BadKeywordValue, at);
    }
    for (const json::Value &item : items) {
        if (item.kind() != json::Kind::String) {
            return error(SchemaErrorCode::WrongKeywordType, at);
        }
        const std::optional<AnyTypeName> name =
            lookUp<decltype(kAnyTypeNames), AnyTypeName>(kAnyTypeNames, item.string());
        if (!name || lists(schema.anyTypes, *name)) {
            return error(SchemaErrorCode::BadKeywordValue, at);
        }
        schema.anyTypes.push_back(*name);
    }
    return std::nullopt;
}

std::optional<SchemaError> readType(const Members &members, ScalarSchema &schema)
{
    if (members.has(Keyword::Ref)) {
        return error(SchemaErrorCode::NotSupportedYet, members.index(Keyword::Ref));
    }
    const json::Value *type = members.value(Keyword::Type);
    const json::Value *anyType = members.value(Keyword::AnyType);
    if (type != nullptr && anyType != nullptr) {
        return error(SchemaErrorCode::ConflictingKeywords, members.index(Keyword::AnyType));
    }
    if (type != nullptr) {
        return readTypeName(*type, members.index(Keyword::Type), schema);
    }
    if (anyType != nullptr) {
        return readAnyType(*anyType, members.index(Keyword::AnyType), schema);
    }
    return error(SchemaErrorCode::MissingKeyword);
}

std::optional<SchemaError> readNumbers(const Members &members, ScalarSchema &schema)
{
    for (const auto &[keyword, out] : {
             std::pair{Keyword::Minimum, &schema.number.minimum},
             std::pair{Keyword::Maximum, &schema.number.maximum},
             std::pair{Keyword::ExclusiveMinimum, &schema.number.exclusiveMinimum},
             std::pair{Keyword::ExclusiveMaximum, &schema.number.exclusiveMaximum},
         }) {
        if (auto failure = readBound(members, keyword, *out)) {
            return failure;
        }
    }
    if (schema.number.minimum && schema.number.exclusiveMinimum) {
        return error(SchemaErrorCode::ConflictingKeywords,
                     members.index(Keyword::ExclusiveMinimum));
    }
    if (schema.number.maximum && schema.number.exclusiveMaximum) {
        return error(SchemaErrorCode::ConflictingKeywords,
                     members.index(Keyword::ExclusiveMaximum));
    }
    const bool integer =
        schema.type == ScalarType::Integer || lists(schema.anyTypes, AnyTypeName::Integer);
    const bool number =
        schema.type == ScalarType::Number || lists(schema.anyTypes, AnyTypeName::Number);
    if (!boundsLeaveAValue(schema.number, integer, number)) {
        return error(SchemaErrorCode::NoValidValue);
    }

    if (const json::Value *unit = members.value(Keyword::Unit)) {
        if (unit->kind() != json::Kind::String) {
            return error(SchemaErrorCode::WrongKeywordType, members.index(Keyword::Unit));
        }
        schema.unit = lookUp<decltype(kUnits), Unit>(kUnits, unit->string());
        if (!schema.unit) {
            return error(SchemaErrorCode::BadKeywordValue, members.index(Keyword::Unit));
        }
    }
    if (auto failure = readBound(members, Keyword::Step, schema.step)) {
        return failure;
    }
    if (schema.step && !(*schema.step > 0)) {
        return error(SchemaErrorCode::BadKeywordValue, members.index(Keyword::Step));
    }
    return std::nullopt;
}

std::optional<SchemaError> readStrings(const Members &members, ScalarSchema &schema)
{
    std::optional<std::size_t> minLength;
    std::optional<std::size_t> maxLength;
    if (auto failure = readCount(members, Keyword::MinLength, minLength)) {
        return failure;
    }
    if (auto failure = readCount(members, Keyword::MaxLength, maxLength)) {
        return failure;
    }
    if (maxLength && *maxLength > kMaxStringLength) {
        return error(SchemaErrorCode::BadKeywordValue, members.index(Keyword::MaxLength));
    }
    schema.string.minLength = minLength.value_or(0);
    schema.string.maxLength = maxLength.value_or(kMaxStringLength);

    if (const json::Value *format = members.value(Keyword::Format)) {
        if (format->kind() != json::Kind::String) {
            return error(SchemaErrorCode::WrongKeywordType, members.index(Keyword::Format));
        }
        schema.string.format = parseFormat(format->string());
        if (!schema.string.format) {
            return error(SchemaErrorCode::BadKeywordValue, members.index(Keyword::Format));
        }
    }
    if (schema.string.format == Format::Command) {
        // Nothing at all is no command, and the user has to be able to read it whole.
        schema.string.minLength = std::max<std::size_t>(schema.string.minLength, 1);
        schema.string.maxLength = std::min(schema.string.maxLength, kMaxCommandLength);
    }
    if (schema.string.minLength > schema.string.maxLength) {
        return error(SchemaErrorCode::NoValidValue);
    }
    if (members.has(Keyword::Alpha) && schema.string.format != Format::Color) {
        return error(SchemaErrorCode::NotForThisType, members.index(Keyword::Alpha));
    }
    return readBoolean(members, Keyword::Alpha, schema.string.alpha);
}

std::optional<SchemaError> readItems(const Members &members, ScalarSchema &schema)
{
    if (!lists(schema.anyTypes, AnyTypeName::ArrayOfString)) {
        return std::nullopt;
    }
    std::optional<std::size_t> minItems;
    std::optional<std::size_t> maxItems;
    if (auto failure = readCount(members, Keyword::MinItems, minItems)) {
        return failure;
    }
    if (auto failure = readCount(members, Keyword::MaxItems, maxItems)) {
        return failure;
    }
    if (!maxItems) {
        return error(SchemaErrorCode::MissingKeyword); // required with array-of-string (§5.8)
    }
    if (*maxItems > kMaxItemsLimit) {
        return error(SchemaErrorCode::BadKeywordValue, members.index(Keyword::MaxItems));
    }
    schema.minItems = minItems.value_or(0);
    schema.maxItems = *maxItems;
    if (schema.minItems > schema.maxItems) {
        return error(SchemaErrorCode::NoValidValue);
    }
    return readBoolean(members, Keyword::Ordered, schema.ordered);
}

std::optional<SchemaError> readTexts(const json::Value &array, std::size_t at, std::size_t count,
                                     TextKind kind, std::vector<std::string> &out)
{
    if (array.kind() != json::Kind::Array) {
        return error(SchemaErrorCode::WrongKeywordType, at);
    }
    for (const json::Value &item : array.items()) {
        if (item.kind() != json::Kind::String) {
            return error(SchemaErrorCode::WrongKeywordType, at);
        }
    }
    if (array.items().size() != count) {
        return error(SchemaErrorCode::LengthMismatch, at);
    }
    for (std::size_t i = 0; i < count; ++i) {
        const std::string_view text = array.items()[i].string();
        if (checkText(text, kind)) {
            return inChild(error(SchemaErrorCode::BadText, i), at);
        }
        out.emplace_back(text);
    }
    return std::nullopt;
}

// Each value must match the type and the node's other keywords, and differ from the others
// (§5.4). The node has no enum yet, so checkValue() checks exactly those keywords.
std::optional<SchemaError> checkEnumValues(std::span<const json::Value> items, std::size_t at,
                                           const ScalarSchema &schema)
{
    for (std::size_t i = 0; i < items.size(); ++i) {
        const json::Value &item = items[i];
        if (const std::optional<IssueCode> issue = checkValue(schema, item)) {
            return error(SchemaErrorCode::BadEnumValue, at, issue);
        }
        for (std::size_t j = 0; j < i; ++j) {
            const json::Value &other = items[j];
            const bool sameCaseFolded =
                schema.enumCaseInsensitive && equalIgnoringAsciiCase(item.string(), other.string());
            if (item == other || sameCaseFolded) {
                return error(SchemaErrorCode::BadEnumValue, at);
            }
        }
    }
    return std::nullopt;
}

std::optional<SchemaError> readEnumTexts(const Members &members, std::size_t at, std::size_t count,
                                         ScalarSchema &schema)
{
    const json::Value *labels = members.value(Keyword::EnumLabels);
    if (labels == nullptr) {
        return error(SchemaErrorCode::MissingKeyword, at); // required with enum (§5.4)
    }
    if (auto failure = readTexts(*labels, members.index(Keyword::EnumLabels), count,
                                 TextKind::Title, schema.enumLabels)) {
        return failure;
    }
    if (const json::Value *descriptions = members.value(Keyword::EnumDescriptions)) {
        return readTexts(*descriptions, members.index(Keyword::EnumDescriptions), count,
                         TextKind::Description, schema.enumDescriptions);
    }
    return std::nullopt;
}

std::optional<SchemaError> readEnum(const Members &members, ScalarSchema &schema)
{
    const json::Value *values = members.value(Keyword::Enum);
    if (values == nullptr) {
        for (const Keyword keyword :
             {Keyword::EnumLabels, Keyword::EnumDescriptions, Keyword::EnumCaseInsensitive}) {
            if (members.has(keyword)) {
                return error(SchemaErrorCode::MissingKeyword, members.index(keyword));
            }
        }
        return std::nullopt;
    }
    const std::size_t at = members.index(Keyword::Enum);
    if (values->kind() != json::Kind::Array) {
        return error(SchemaErrorCode::WrongKeywordType, at);
    }
    const auto items = values->items();
    if (items.empty()) {
        return error(SchemaErrorCode::NoValidValue, at);
    }
    if (items.size() > kMaxEnumValues) {
        return error(SchemaErrorCode::BadKeywordValue, at);
    }
    if (auto failure =
            readBoolean(members, Keyword::EnumCaseInsensitive, schema.enumCaseInsensitive)) {
        return failure;
    }
    if (auto failure = checkEnumValues(items, at, schema)) {
        return failure;
    }
    if (auto failure = readEnumTexts(members, at, items.size(), schema)) {
        return failure;
    }
    for (const json::Value &item : items) {
        schema.enumValues.push_back(item.clone());
    }
    return std::nullopt;
}

std::optional<SchemaError> readAnnotations(const Members &members, ScalarSchema &schema)
{
    if (auto failure = readText(members, Keyword::Title, TextKind::Title, schema.title)) {
        return failure;
    }
    for (const auto &[keyword, out] : {
             std::pair{Keyword::Description, &schema.description},
             std::pair{Keyword::Comment, &schema.comment},
         }) {
        if (auto failure = readText(members, keyword, TextKind::Description, *out)) {
            return failure;
        }
    }
    for (const auto &[keyword, out] : {
             std::pair{Keyword::Deprecated, &schema.deprecated},
             std::pair{Keyword::ReadOnly, &schema.readOnly},
             std::pair{Keyword::Executes, &schema.executes},
         }) {
        if (auto failure = readBoolean(members, keyword, *out)) {
            return failure;
        }
    }
    return std::nullopt;
}

std::optional<SchemaError> readDefault(const Members &members, NodeContext context,
                                       ScalarSchema &schema)
{
    if (context.optionRoot) {
        for (const Keyword keyword : {Keyword::Title, Keyword::Default}) {
            if (!members.has(keyword)) {
                return error(SchemaErrorCode::MissingKeyword); // required at the root (§4)
            }
        }
    }
    if (const json::Value *value = members.value(Keyword::Default)) {
        if (const std::optional<IssueCode> issue = checkValue(schema, *value)) {
            return error(SchemaErrorCode::BadDefault, members.index(Keyword::Default), issue);
        }
        schema.defaultValue = value->clone();
    }
    return std::nullopt;
}

// The type a value is checked as: `type`, or the x-anyType name its JSON type picks (§5.8).
std::optional<AnyTypeName> checkedAs(const ScalarSchema &schema, const json::Value &value)
{
    if (schema.type) {
        switch (*schema.type) {
        case ScalarType::Boolean:
            return AnyTypeName::Boolean;
        case ScalarType::Integer:
            return AnyTypeName::Integer;
        case ScalarType::Number:
            return AnyTypeName::Number;
        case ScalarType::String:
            return AnyTypeName::String;
        }
        return std::nullopt;
    }
    const auto pick = [&schema](AnyTypeName name) {
        return lists(schema.anyTypes, name) ? std::optional<AnyTypeName>(name) : std::nullopt;
    };
    switch (value.kind()) {
    case json::Kind::Boolean:
        return pick(AnyTypeName::Boolean);
    case json::Kind::Integer:
    case json::Kind::Number:
        if (value.isWholeNumber() && lists(schema.anyTypes, AnyTypeName::Integer)) {
            return AnyTypeName::Integer;
        }
        return pick(AnyTypeName::Number);
    case json::Kind::String:
        return pick(AnyTypeName::String);
    case json::Kind::Array:
        return pick(AnyTypeName::ArrayOfString);
    case json::Kind::Null:
    case json::Kind::Object:
        break;
    }
    return std::nullopt;
}

std::optional<IssueCode> checkArrayOfString(const ScalarSchema &schema, const json::Value &value)
{
    for (const json::Value &item : value.items()) {
        if (item.kind() != json::Kind::String) {
            return IssueCode::WrongType;
        }
        if (auto issue = checkString(item.string(), schema.string)) {
            return issue;
        }
    }
    if (value.items().size() < schema.minItems) {
        return IssueCode::TooFewItems;
    }
    if (value.items().size() > schema.maxItems) {
        return IssueCode::TooManyItems;
    }
    return std::nullopt;
}

std::optional<IssueCode> checkAs(AnyTypeName as, const ScalarSchema &schema,
                                 const json::Value &value)
{
    switch (as) {
    case AnyTypeName::Boolean:
        return value.kind() == json::Kind::Boolean ? std::nullopt
                                                   : std::optional<IssueCode>(IssueCode::WrongType);
    case AnyTypeName::Integer:
    case AnyTypeName::Number: {
        NumberRules rules = schema.number;
        rules.integer = as == AnyTypeName::Integer;
        return checkNumber(value, rules);
    }
    case AnyTypeName::String:
        return value.kind() == json::Kind::String ? checkString(value.string(), schema.string)
                                                  : std::optional<IssueCode>(IssueCode::WrongType);
    case AnyTypeName::ArrayOfString:
        return value.kind() == json::Kind::Array ? checkArrayOfString(schema, value)
                                                 : std::optional<IssueCode>(IssueCode::WrongType);
    }
    return IssueCode::WrongType; // Only reached for a value outside the enum.
}

} // namespace

bool listsArrayOfString(const ScalarSchema &schema)
{
    return lists(schema.anyTypes, AnyTypeName::ArrayOfString);
}

namespace {

// Zero, or the bound that is closest to it.
double startingNumber(const NumberRules &rules, bool whole)
{
    const std::optional<double> low = rules.minimum ? rules.minimum : rules.exclusiveMinimum;
    const std::optional<double> high = rules.maximum ? rules.maximum : rules.exclusiveMaximum;
    if (low && *low > 0) {
        return whole ? std::ceil(*low) : *low;
    }
    if (high && *high < 0) {
        return whole ? std::floor(*high) : *high;
    }
    return 0;
}

} // namespace

std::optional<json::Value> startingValue(const ScalarSchema &schema)
{
    if (schema.anyTypes.empty()) {
        return std::nullopt;
    }
    switch (schema.anyTypes.front()) {
    case AnyTypeName::Boolean:
        return json::Value::fromBoolean(false);
    case AnyTypeName::Integer:
        return json::Value::fromNumber(startingNumber(schema.number, true));
    case AnyTypeName::Number:
        return json::Value::fromNumber(startingNumber(schema.number, false));
    case AnyTypeName::String:
        return json::Value::fromString({});
    case AnyTypeName::ArrayOfString:
        return json::Value::fromItems({});
    }
    return std::nullopt;
}

std::variant<ScalarSchema, SchemaError> parseScalarSchema(const json::Value &node,
                                                          NodeContext context)
{
    if (node.kind() != json::Kind::Object) {
        return error(SchemaErrorCode::NotAnObject);
    }
    Members members(node);
    if (auto failure = findKeywords(node, context, members)) {
        return *failure;
    }

    ScalarSchema schema;
    if (auto failure = readType(members, schema)) {
        return *failure;
    }
    // The first keyword in file order that does not fit the type.
    std::size_t misplaced = kNoMember;
    for (std::size_t k = 0; k < kKeywordCount; ++k) {
        const auto keyword = static_cast<Keyword>(k);
        if (members.has(keyword) && !allowed(keyword, schema)) {
            misplaced = std::min(misplaced, members.index(keyword));
        }
    }
    if (misplaced != kNoMember) {
        return error(SchemaErrorCode::NotForThisType, misplaced);
    }
    for (auto *const read : {readNumbers, readStrings, readItems, readAnnotations, readEnum}) {
        if (auto failure = read(members, schema)) {
            return *failure;
        }
    }
    if (auto failure = readDefault(members, context, schema)) {
        return *failure;
    }
    return schema;
}

std::optional<IssueCode> checkValue(const ScalarSchema &schema, const json::Value &value)
{
    const std::optional<AnyTypeName> as = checkedAs(schema, value);
    if (!as) {
        return IssueCode::WrongType;
    }
    if (auto issue = checkAs(*as, schema, value)) {
        return issue;
    }
    if (!schema.enumValues.empty() &&
        !isEnumMember(schema.enumValues, value, schema.enumCaseInsensitive)) {
        return IssueCode::NotAllowed;
    }
    return std::nullopt;
}

} // namespace hyprconfig::core::schema
