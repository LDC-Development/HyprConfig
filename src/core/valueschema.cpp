#include "core/valueschema.h"

#include "core/schemakeywords.h"
#include "core/schemasyntax.h"

#include <algorithm>
#include <cmath>
#include <compare>
#include <cstdint>
#include <functional>
#include <numeric>
#include <span>
#include <string_view>
#include <utility>

namespace hyprconfig::core::schema {

namespace {

using detail::error;
using detail::findKeywords;
using detail::Keyword;
using detail::kKeywordCount;
using detail::Members;
using detail::readBoolean;
using detail::readCount;
using detail::readString;

using Kind = ValueSchema::Kind;
using Parsed = std::variant<ValueSchema, SchemaError>;

constexpr NodeContext kChild{.optionRoot = false};

// What a `$ref` may point to where a node is read: the file's definitions (null when the file has
// none), or nothing at all inside a definition (§5.6).
struct Refs
{
    const Definitions *definitions = nullptr;
    bool inDefinition = false;
};

constexpr std::string_view kRefPrefix = "#/$defs/";

// The error of a child node as its parent reports it: the child is member `step` of the parent.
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

// The `type` of a list, group or map node; nothing for any other node.
std::optional<std::string_view> compositeType(const json::Value &node)
{
    if (node.kind() != json::Kind::Object) {
        return std::nullopt;
    }
    const json::Value *type = node.find("type");
    if (type == nullptr || type->kind() != json::Kind::String) {
        return std::nullopt;
    }
    if (type->string() == "array" || type->string() == "object") {
        return type->string();
    }
    return std::nullopt;
}

// Which keywords a list, group or map may have (§5.1, §5.5, §5.7). Some list keywords also depend
// on the items: their readers check that.
bool allowedOn(Keyword keyword, Kind kind)
{
    switch (keyword) {
    case Keyword::Type:
    case Keyword::Title:
    case Keyword::Description:
    case Keyword::Default:
    case Keyword::Deprecated:
    case Keyword::ReadOnly:
    case Keyword::Comment:
        return true;
    case Keyword::Items:
    case Keyword::MinItems:
    case Keyword::MaxItems:
    case Keyword::UniqueItems:
    case Keyword::Ordered:
    case Keyword::ItemKey:
    case Keyword::Executes:
        return kind == Kind::List;
    case Keyword::Properties:
    case Keyword::Required:
    case Keyword::Order:
        return kind == Kind::Group;
    case Keyword::AdditionalProperties:
    case Keyword::PropertyNames:
    case Keyword::MinProperties:
    case Keyword::MaxProperties:
        return kind == Kind::Map;
    default:
        return false; // the scalar keywords
    }
}

// The first keyword, in file order, that the kind does not allow.
std::optional<SchemaError> checkPlacement(const Members &members, Kind kind)
{
    std::size_t misplaced = kNoMember;
    for (std::size_t k = 0; k < kKeywordCount; ++k) {
        const auto keyword = static_cast<Keyword>(k);
        if (members.has(keyword) && !allowedOn(keyword, kind)) {
            misplaced = std::min(misplaced, members.index(keyword));
        }
    }
    if (misplaced != kNoMember) {
        return error(SchemaErrorCode::NotForThisType, misplaced);
    }
    return std::nullopt;
}

std::optional<SchemaError> readKind(const Members &members, bool array, ValueSchema &schema)
{
    if (array) {
        schema.kind = Kind::List;
        return std::nullopt;
    }
    const bool group = members.has(Keyword::Properties);
    const bool map = members.has(Keyword::AdditionalProperties);
    if (group && map) {
        return error(SchemaErrorCode::ConflictingKeywords,
                     std::max(members.index(Keyword::Properties),
                              members.index(Keyword::AdditionalProperties)));
    }
    if (!group && !map) {
        return error(SchemaErrorCode::MissingKeyword); // `properties` or `additionalProperties`
    }
    schema.kind = map ? Kind::Map : Kind::Group;
    return std::nullopt;
}

std::optional<SchemaError> readAnnotations(const Members &members, ValueSchema &schema)
{
    for (const auto &[keyword, out] : {
             std::pair{Keyword::Title, &schema.title},
             std::pair{Keyword::Description, &schema.description},
             std::pair{Keyword::Comment, &schema.comment},
         }) {
        if (auto failure = readString(members, keyword, *out)) {
            return failure;
        }
    }
    if (auto failure = readBoolean(members, Keyword::Deprecated, schema.deprecated)) {
        return failure;
    }
    return readBoolean(members, Keyword::ReadOnly, schema.readOnly);
}

// Reads `min` and `max` (required, at most `limit`) into `low` and `high`.
std::optional<SchemaError> readBounds(const Members &members, Keyword min, Keyword max,
                                      std::size_t limit, std::size_t &low, std::size_t &high)
{
    std::optional<std::size_t> minimum;
    std::optional<std::size_t> maximum;
    if (auto failure = readCount(members, min, minimum)) {
        return failure;
    }
    if (auto failure = readCount(members, max, maximum)) {
        return failure;
    }
    if (!maximum) {
        return error(SchemaErrorCode::MissingKeyword);
    }
    if (*maximum > limit) {
        return error(SchemaErrorCode::BadKeywordValue, members.index(max));
    }
    low = minimum.value_or(0);
    high = *maximum;
    if (low > high) {
        return error(SchemaErrorCode::NoValidValue);
    }
    return std::nullopt;
}

bool listsArrayOfString(const ScalarSchema &scalar)
{
    return std::ranges::find(scalar.anyTypes, AnyTypeName::ArrayOfString) != scalar.anyTypes.end();
}

// §5.5: how many lists, groups and maps a node holds on its deepest path, itself included. Bounded
// by the nesting limit.
// NOLINTNEXTLINE(misc-no-recursion)
std::size_t nestingLevels(const ValueSchema &schema)
{
    switch (schema.kind) {
    case Kind::Scalar:
        return listsArrayOfString(schema.scalar) ? 1 : 0;
    case Kind::List:
        return 1 + nestingLevels(*schema.items);
    case Kind::Group: {
        std::size_t deepest = 0;
        for (const Field &field : schema.fields) {
            deepest = std::max(deepest, nestingLevels(*field.schema));
        }
        return 1 + deepest;
    }
    case Kind::Map:
        return 1 + nestingLevels(*schema.entries);
    case Kind::Ref:
        return nestingLevels(*schema.definition);
    }
    return 0; // Only reached for a kind outside the enum.
}

// Sorts the indexes of a group's fields by name, for fieldIndex(). Lookups stay O(log n), so a
// group with many fields cannot make the checks below take quadratic time.
void indexFields(ValueSchema &group)
{
    group.fieldsByName.resize(group.fields.size());
    std::iota(group.fieldsByName.begin(), group.fieldsByName.end(), std::size_t{0});
    std::ranges::sort(group.fieldsByName, std::less<>{},
                      [&group](std::size_t i) { return std::string_view(group.fields[i].name); });
}

// The index in `fields` of the field called `name`.
std::optional<std::size_t> fieldIndex(const ValueSchema &group, std::string_view name)
{
    const auto found =
        std::ranges::lower_bound(group.fieldsByName, name, std::less<>{}, [&group](std::size_t i) {
            return std::string_view(group.fields[i].name);
        });
    if (found == group.fieldsByName.end() || group.fields[*found].name != name) {
        return std::nullopt;
    }
    return *found;
}

// §5.5: `uniqueItems` only on a list of scalars.
std::optional<SchemaError> readUniqueItems(const Members &members, ValueSchema &schema)
{
    if (!members.has(Keyword::UniqueItems)) {
        return std::nullopt;
    }
    const ValueSchema &items = resolved(*schema.items);
    if (items.kind != Kind::Scalar || listsArrayOfString(items.scalar)) {
        return error(SchemaErrorCode::NotForThisType, members.index(Keyword::UniqueItems));
    }
    return readBoolean(members, Keyword::UniqueItems, schema.uniqueItems);
}

// §5.5: `x-itemKey` only on a list of groups, naming a required string or integer field.
std::optional<SchemaError> readItemKey(const Members &members, ValueSchema &schema)
{
    const json::Value *key = members.value(Keyword::ItemKey);
    if (key == nullptr) {
        return std::nullopt;
    }
    const std::size_t at = members.index(Keyword::ItemKey);
    const ValueSchema &items = resolved(*schema.items);
    if (items.kind != Kind::Group) {
        return error(SchemaErrorCode::NotForThisType, at);
    }
    if (key->kind() != json::Kind::String) {
        return error(SchemaErrorCode::WrongKeywordType, at);
    }
    const std::optional<std::size_t> index = fieldIndex(items, key->string());
    if (!index) {
        return error(SchemaErrorCode::BadKeywordValue, at);
    }
    const Field &field = items.fields[*index];
    const ValueSchema &keySchema = resolved(*field.schema);
    if (!field.required || keySchema.kind != Kind::Scalar ||
        (keySchema.scalar.type != ScalarType::String &&
         keySchema.scalar.type != ScalarType::Integer)) {
        return error(SchemaErrorCode::BadKeywordValue, at);
    }
    schema.itemKey = std::string(key->string());
    return std::nullopt;
}

// §5.7: `x-executes` on a list only when its items are strings.
std::optional<SchemaError> readListExecutes(const Members &members, ValueSchema &schema)
{
    if (!members.has(Keyword::Executes)) {
        return std::nullopt;
    }
    const ValueSchema &items = resolved(*schema.items);
    if (items.kind != Kind::Scalar || items.scalar.type != ScalarType::String) {
        return error(SchemaErrorCode::NotForThisType, members.index(Keyword::Executes));
    }
    return readBoolean(members, Keyword::Executes, schema.executes);
}

// §5.5: every `required` name is a property, listed once.
std::optional<SchemaError> readRequired(const Members &members, ValueSchema &schema)
{
    const json::Value *required = members.value(Keyword::Required);
    if (required == nullptr) {
        return std::nullopt;
    }
    const std::size_t at = members.index(Keyword::Required);
    if (required->kind() != json::Kind::Array) {
        return error(SchemaErrorCode::WrongKeywordType, at);
    }
    for (const json::Value &name : required->items()) {
        if (name.kind() != json::Kind::String) {
            return error(SchemaErrorCode::WrongKeywordType, at);
        }
        const std::optional<std::size_t> index = fieldIndex(schema, name.string());
        if (!index || schema.fields[*index].required) {
            return error(SchemaErrorCode::BadKeywordValue, at); // not a property, or repeated
        }
        schema.fields[*index].required = true;
        ++schema.requiredFields;
    }
    return std::nullopt;
}

// §5.5: `x-order` lists every property once, and is required with two or more. The fields are
// put in its order.
std::optional<SchemaError> readOrder(const Members &members, ValueSchema &schema)
{
    const json::Value *order = members.value(Keyword::Order);
    if (order == nullptr) {
        return schema.fields.size() >= 2 ? std::optional(error(SchemaErrorCode::MissingKeyword))
                                         : std::nullopt;
    }
    const std::size_t at = members.index(Keyword::Order);
    if (order->kind() != json::Kind::Array) {
        return error(SchemaErrorCode::WrongKeywordType, at);
    }
    std::vector<std::size_t> positions;
    std::vector<bool> listed(schema.fields.size(), false);
    for (const json::Value &name : order->items()) {
        if (name.kind() != json::Kind::String) {
            return error(SchemaErrorCode::WrongKeywordType, at);
        }
        const std::optional<std::size_t> index = fieldIndex(schema, name.string());
        if (!index || listed[*index]) {
            return error(SchemaErrorCode::BadKeywordValue, at); // not a property, or repeated
        }
        listed[*index] = true;
        positions.push_back(*index);
    }
    if (positions.size() != schema.fields.size()) {
        return error(SchemaErrorCode::BadKeywordValue, at);
    }
    std::vector<Field> ordered;
    ordered.reserve(positions.size());
    for (const std::size_t position : positions) {
        ordered.push_back(std::move(schema.fields[position]));
    }
    schema.fields = std::move(ordered);
    indexFields(schema);
    return std::nullopt;
}

// §5.5: `propertyNames` holds only `format` (identifier, monitor, workspace or hyprland-option),
// `minLength` and `maxLength`. Errors are inside the `propertyNames` node.
std::optional<SchemaError> readKeyRulesIn(const json::Value &node, StringRules &keys)
{
    Members members(node);
    if (auto failure = findKeywords(node, kChild, members)) {
        return failure;
    }
    std::size_t misplaced = kNoMember;
    for (std::size_t k = 0; k < kKeywordCount; ++k) {
        const auto keyword = static_cast<Keyword>(k);
        if (members.has(keyword) && keyword != Keyword::Format && keyword != Keyword::MinLength &&
            keyword != Keyword::MaxLength) {
            misplaced = std::min(misplaced, members.index(keyword));
        }
    }
    if (misplaced != kNoMember) {
        return error(SchemaErrorCode::NotForThisType, misplaced);
    }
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
    keys.minLength = minLength.value_or(0);
    keys.maxLength = maxLength.value_or(kMaxStringLength);
    if (keys.minLength > keys.maxLength) {
        return error(SchemaErrorCode::NoValidValue);
    }
    if (const json::Value *format = members.value(Keyword::Format)) {
        const std::size_t at = members.index(Keyword::Format);
        if (format->kind() != json::Kind::String) {
            return error(SchemaErrorCode::WrongKeywordType, at);
        }
        keys.format = parseFormat(format->string());
        if (keys.format != Format::Identifier && keys.format != Format::Monitor &&
            keys.format != Format::Workspace && keys.format != Format::HyprlandOption) {
            return error(SchemaErrorCode::BadKeywordValue, at);
        }
    }
    return std::nullopt;
}

std::optional<SchemaError> readKeyRules(const Members &members, StringRules &keys)
{
    keys.format = Format::Identifier; // without `propertyNames` or its `format` (§5.5)
    const json::Value *names = members.value(Keyword::PropertyNames);
    if (names == nullptr) {
        return std::nullopt;
    }
    const std::size_t at = members.index(Keyword::PropertyNames);
    if (names->kind() != json::Kind::Object) {
        return error(SchemaErrorCode::WrongKeywordType, at);
    }
    if (auto failure = readKeyRulesIn(*names, keys)) {
        return inChild(std::move(*failure), at);
    }
    return std::nullopt;
}

// Why a default is invalid: the value check's code, or none when a group default sets a field the
// group does not list.
struct Fault
{
    std::optional<IssueCode> issue;
};

std::optional<Fault> fault(IssueCode code)
{
    return Fault{code};
}

// An exact order on the scalar values of a list with `uniqueItems`: booleans, then numbers by
// mathematical value, then strings by bytes (the same order as code points). Values that are
// equal as in §5.2 compare equal, so a sort puts duplicates next to each other.
int scalarClass(const json::Value &value)
{
    switch (value.kind()) {
    case json::Kind::Boolean:
        return 0;
    case json::Kind::Integer:
    case json::Kind::Number:
        return 1;
    case json::Kind::String:
        return 2;
    case json::Kind::Null:
    case json::Kind::Array:
    case json::Kind::Object:
        break;
    }
    return 3; // never in a checked list of scalars
}

// Compares an integer with a double exactly, without rounding the integer to a double.
std::strong_ordering compareExact(std::int64_t integer, double number)
{
    constexpr double edge = 9223372036854775808.0; // 2^63
    if (number >= edge) {
        return std::strong_ordering::less;
    }
    if (number < -edge) {
        return std::strong_ordering::greater;
    }
    const double whole = std::trunc(number);
    const auto wholeInteger = static_cast<std::int64_t>(whole); // exact: |whole| < 2^63
    if (integer != wholeInteger) {
        return integer <=> wholeInteger;
    }
    const double fraction = number - whole;
    if (fraction > 0) {
        return std::strong_ordering::less;
    }
    return fraction < 0 ? std::strong_ordering::greater : std::strong_ordering::equal;
}

std::strong_ordering compareNumbers(const json::Value &lhs, const json::Value &rhs)
{
    const bool lhsInteger = lhs.kind() == json::Kind::Integer;
    const bool rhsInteger = rhs.kind() == json::Kind::Integer;
    if (lhsInteger && rhsInteger) {
        return lhs.integer().value_or(0) <=> rhs.integer().value_or(0);
    }
    if (lhsInteger) {
        return compareExact(lhs.integer().value_or(0), rhs.number());
    }
    if (rhsInteger) {
        const std::strong_ordering reversed = compareExact(rhs.integer().value_or(0), lhs.number());
        if (std::is_lt(reversed)) {
            return std::strong_ordering::greater;
        }
        return std::is_gt(reversed) ? std::strong_ordering::less : std::strong_ordering::equal;
    }
    // Finite doubles (the item check refused anything else); -0.0 and 0.0 are equal.
    const double a = lhs.number();
    const double b = rhs.number();
    if (a < b) {
        return std::strong_ordering::less;
    }
    return a > b ? std::strong_ordering::greater : std::strong_ordering::equal;
}

bool scalarLess(const json::Value *lhs, const json::Value *rhs)
{
    const int lhsClass = scalarClass(*lhs);
    const int rhsClass = scalarClass(*rhs);
    if (lhsClass != rhsClass) {
        return lhsClass < rhsClass;
    }
    switch (lhsClass) {
    case 0:
        return !lhs->boolean() && rhs->boolean();
    case 1:
        return std::is_lt(compareNumbers(*lhs, *rhs));
    case 2:
        return lhs->string() < rhs->string();
    default:
        return false;
    }
}

// Whether two items of a checked list of scalars are equal (§5.2). Sorting keeps this
// O(n log n), however many lists a value holds.
bool hasDuplicate(std::span<const json::Value> items)
{
    std::vector<const json::Value *> sorted;
    sorted.reserve(items.size());
    for (const json::Value &item : items) {
        sorted.push_back(&item);
    }
    std::ranges::sort(sorted, scalarLess);
    for (std::size_t i = 1; i < sorted.size(); ++i) {
        if (*sorted[i - 1] == *sorted[i]) {
            return true;
        }
    }
    return false;
}

std::optional<Fault> checkDefault(const ValueSchema &schema, const json::Value &value);

// NOLINTNEXTLINE(misc-no-recursion)
std::optional<Fault> checkList(const ValueSchema &schema, const json::Value &value)
{
    if (value.kind() != json::Kind::Array) {
        return fault(IssueCode::WrongType);
    }
    // The count first, so a huge value is refused before its items are read.
    const auto items = value.items();
    if (items.size() < schema.minItems) {
        return fault(IssueCode::TooFewItems);
    }
    if (items.size() > schema.maxItems) {
        return fault(IssueCode::TooManyItems);
    }
    for (const json::Value &item : items) {
        if (auto failure = checkDefault(*schema.items, item)) {
            return failure;
        }
    }
    if (schema.uniqueItems && hasDuplicate(items)) {
        return fault(IssueCode::DuplicateItem);
    }
    return std::nullopt;
}

// NOLINTNEXTLINE(misc-no-recursion)
std::optional<Fault> checkGroup(const ValueSchema &schema, const json::Value &value)
{
    if (value.kind() != json::Kind::Object) {
        return fault(IssueCode::WrongType);
    }
    // Keys are unique (the JSON reader refuses duplicates), so each member is a different field.
    std::size_t requiredSeen = 0;
    for (const json::Member &member : value.members()) {
        const std::optional<std::size_t> index = fieldIndex(schema, member.key);
        if (!index) {
            return Fault{std::nullopt};
        }
        const Field &field = schema.fields[*index];
        if (auto failure = checkDefault(*field.schema, member.value)) {
            return failure;
        }
        requiredSeen += field.required ? 1 : 0;
    }
    if (requiredSeen < schema.requiredFields) {
        return fault(IssueCode::MissingField);
    }
    return std::nullopt;
}

// NOLINTNEXTLINE(misc-no-recursion)
std::optional<Fault> checkMap(const ValueSchema &schema, const json::Value &value)
{
    if (value.kind() != json::Kind::Object) {
        return fault(IssueCode::WrongType);
    }
    // The count first, so a huge value is refused before its entries are read.
    const auto entries = value.members();
    if (entries.size() < schema.minEntries) {
        return fault(IssueCode::TooFewEntries);
    }
    if (entries.size() > schema.maxEntries) {
        return fault(IssueCode::TooManyEntries);
    }
    for (const json::Member &entry : entries) {
        if (checkString(entry.key, schema.keys)) {
            return fault(IssueCode::BadKey);
        }
        if (auto failure = checkDefault(*schema.entries, entry.value)) {
            return failure;
        }
    }
    return std::nullopt;
}

// The first problem of a default against its node, children included. Stricter than a value from
// the target's file: a group default may only set the fields the group lists. Bounded by the
// nesting limit.
// NOLINTNEXTLINE(misc-no-recursion)
std::optional<Fault> checkDefault(const ValueSchema &schema, const json::Value &value)
{
    switch (schema.kind) {
    case Kind::Scalar:
        if (const auto issue = checkValue(schema.scalar, value)) {
            return Fault{issue};
        }
        return std::nullopt;
    case Kind::List:
        return checkList(schema, value);
    case Kind::Group:
        return checkGroup(schema, value);
    case Kind::Map:
        return checkMap(schema, value);
    case Kind::Ref:
        return checkDefault(*schema.definition, value);
    }
    return fault(IssueCode::WrongType); // Only reached for a kind outside the enum.
}

std::optional<SchemaError> readDefault(const Members &members, NodeContext context,
                                       ValueSchema &schema)
{
    if (context.optionRoot && (!members.has(Keyword::Title) || !members.has(Keyword::Default))) {
        return error(SchemaErrorCode::MissingKeyword); // required at the root (§4)
    }
    if (const json::Value *value = members.value(Keyword::Default)) {
        if (const std::optional<Fault> failure = checkDefault(schema, *value)) {
            return error(SchemaErrorCode::BadDefault, members.index(Keyword::Default),
                         failure->issue);
        }
        schema.defaultValue = value->clone();
    }
    return std::nullopt;
}

Parsed parseNode(const json::Value &node, NodeContext context, std::size_t depth, const Refs &refs);

// Reads a child node at member `at` of a node that is `depth` levels deep.
std::variant<std::unique_ptr<ValueSchema>, SchemaError>
// NOLINTNEXTLINE(misc-no-recursion)
readChild(const json::Value &child, std::size_t at, std::size_t depth, const Refs &refs)
{
    Parsed parsed = parseNode(child, kChild, depth + 1, refs);
    if (auto *failure = std::get_if<SchemaError>(&parsed)) {
        return inChild(std::move(*failure), at);
    }
    return std::make_unique<ValueSchema>(std::move(std::get<ValueSchema>(parsed)));
}

// NOLINTNEXTLINE(misc-no-recursion)
std::optional<SchemaError> readList(const Members &members, std::size_t depth, const Refs &refs,
                                    ValueSchema &schema)
{
    const json::Value *items = members.value(Keyword::Items);
    if (items == nullptr) {
        return error(SchemaErrorCode::MissingKeyword);
    }
    const std::size_t at = members.index(Keyword::Items);
    if (items->kind() != json::Kind::Object) {
        return error(SchemaErrorCode::WrongKeywordType, at);
    }
    auto child = readChild(*items, at, depth, refs);
    if (auto *failure = std::get_if<SchemaError>(&child)) {
        return std::move(*failure);
    }
    schema.items = std::move(std::get<std::unique_ptr<ValueSchema>>(child));
    if (auto failure = readBounds(members, Keyword::MinItems, Keyword::MaxItems, kMaxItemsLimit,
                                  schema.minItems, schema.maxItems)) {
        return failure;
    }
    for (auto *const read : {readUniqueItems, readItemKey, readListExecutes}) {
        if (auto failure = read(members, schema)) {
            return failure;
        }
    }
    return readBoolean(members, Keyword::Ordered, schema.ordered);
}

// NOLINTNEXTLINE(misc-no-recursion)
std::optional<SchemaError> readGroup(const Members &members, std::size_t depth, const Refs &refs,
                                     ValueSchema &schema)
{
    const json::Value *properties = members.value(Keyword::Properties);
    if (properties == nullptr) {
        return error(SchemaErrorCode::MissingKeyword);
    }
    const std::size_t at = members.index(Keyword::Properties);
    if (properties->kind() != json::Kind::Object) {
        return error(SchemaErrorCode::WrongKeywordType, at);
    }
    const auto all = properties->members();
    if (all.empty()) {
        return error(SchemaErrorCode::BadKeywordValue, at);
    }
    for (std::size_t i = 0; i < all.size(); ++i) {
        // §5.5 and §9.2: property names use the path segment syntax.
        if (!isPathSegment(all[i].key)) {
            return inChild(error(SchemaErrorCode::BadKeywordValue, i), at);
        }
        auto child = readChild(all[i].value, i, depth, refs);
        if (auto *failure = std::get_if<SchemaError>(&child)) {
            return inChild(std::move(*failure), at);
        }
        schema.fields.push_back(Field{
            .name = all[i].key,
            .required = false,
            .schema = std::move(std::get<std::unique_ptr<ValueSchema>>(child)),
        });
    }
    indexFields(schema);
    if (auto failure = readRequired(members, schema)) {
        return failure;
    }
    return readOrder(members, schema);
}

// NOLINTNEXTLINE(misc-no-recursion)
std::optional<SchemaError> readMap(const Members &members, std::size_t depth, const Refs &refs,
                                   ValueSchema &schema)
{
    const json::Value *entries = members.value(Keyword::AdditionalProperties);
    if (entries == nullptr) {
        return error(SchemaErrorCode::MissingKeyword);
    }
    const std::size_t at = members.index(Keyword::AdditionalProperties);
    if (entries->kind() != json::Kind::Object) {
        return error(SchemaErrorCode::WrongKeywordType, at); // a schema, never a boolean (§5.1)
    }
    auto child = readChild(*entries, at, depth, refs);
    if (auto *failure = std::get_if<SchemaError>(&child)) {
        return std::move(*failure);
    }
    schema.entries = std::move(std::get<std::unique_ptr<ValueSchema>>(child));
    if (auto failure = readKeyRules(members, schema.keys)) {
        return failure;
    }
    return readBounds(members, Keyword::MinProperties, Keyword::MaxProperties, kMaxEntriesLimit,
                      schema.minEntries, schema.maxEntries);
}

// A list, group or map that is `depth` levels deep: below `depth` other lists, groups or maps.
// NOLINTNEXTLINE(misc-no-recursion)
Parsed parseComposite(const json::Value &node, NodeContext context, std::size_t depth, bool array,
                      const Refs &refs)
{
    Members members(node);
    if (auto failure = findKeywords(node, context, members)) {
        return *failure;
    }
    if (members.has(Keyword::AnyType)) {
        return error(SchemaErrorCode::ConflictingKeywords, members.index(Keyword::AnyType));
    }
    // Before the kind, so a fourth level is TooDeep however incomplete it is.
    if (depth >= kMaxNesting) {
        return error(SchemaErrorCode::TooDeep, members.index(Keyword::Type));
    }
    ValueSchema schema;
    if (auto failure = readKind(members, array, schema)) {
        return *failure;
    }
    if (auto failure = checkPlacement(members, schema.kind)) {
        return *failure;
    }
    if (auto failure = readAnnotations(members, schema)) {
        return *failure;
    }
    std::optional<SchemaError> failure;
    switch (schema.kind) {
    case Kind::List:
        failure = readList(members, depth, refs, schema);
        break;
    case Kind::Group:
        failure = readGroup(members, depth, refs, schema);
        break;
    case Kind::Map:
        failure = readMap(members, depth, refs, schema);
        break;
    case Kind::Scalar:
    case Kind::Ref:
        break;
    }
    if (failure) {
        return *failure;
    }
    if (auto bad = readDefault(members, context, schema)) {
        return *bad;
    }
    return schema;
}

// §5.6: which keywords may stand next to `$ref`. The root-only keywords of §4 are left to the
// catalog by findKeywords().
bool allowedNextToRef(Keyword keyword)
{
    switch (keyword) {
    case Keyword::Ref:
    case Keyword::Title:
    case Keyword::Description:
    case Keyword::Default:
    case Keyword::Deprecated:
    case Keyword::ReadOnly:
    case Keyword::Comment:
        return true;
    default:
        return false;
    }
}

// The `$defs` entry a `$ref` value names, or null when it is malformed or names none.
const Definition *referenced(const json::Value &value, const Refs &refs)
{
    if (value.kind() != json::Kind::String || !value.string().starts_with(kRefPrefix) ||
        refs.definitions == nullptr) {
        return nullptr;
    }
    const std::string_view name = value.string().substr(kRefPrefix.size());
    return isId(name) ? refs.definitions->find(name) : nullptr;
}

// A node with `$ref` that is `depth` levels deep.
Parsed parseRef(const json::Value &node, NodeContext context, std::size_t depth, const Refs &refs)
{
    // Before any other check, so a `$ref` inside `$defs` is always reported as such.
    if (refs.inDefinition) {
        return error(SchemaErrorCode::NestedReference, memberIndex(node, "$ref"));
    }
    Members members(node);
    if (auto failure = findKeywords(node, context, members)) {
        return *failure;
    }
    const std::size_t at = members.index(Keyword::Ref);
    for (const Keyword shape : {Keyword::Type, Keyword::AnyType}) {
        if (members.has(shape)) {
            return error(SchemaErrorCode::ConflictingKeywords, members.index(shape));
        }
    }
    std::size_t misplaced = kNoMember;
    for (std::size_t k = 0; k < kKeywordCount; ++k) {
        const auto keyword = static_cast<Keyword>(k);
        if (members.has(keyword) && !allowedNextToRef(keyword)) {
            misplaced = std::min(misplaced, members.index(keyword));
        }
    }
    if (misplaced != kNoMember) {
        return error(SchemaErrorCode::NotForThisType, misplaced);
    }
    const json::Value &value = *members.value(Keyword::Ref);
    if (value.kind() != json::Kind::String) {
        return error(SchemaErrorCode::WrongKeywordType, at);
    }
    const Definition *definition = referenced(value, refs);
    if (definition == nullptr) {
        return error(SchemaErrorCode::BadReference, at);
    }
    // §5.5: levels are counted after the `$ref` is resolved.
    if (depth + definition->levels > kMaxNesting) {
        return error(SchemaErrorCode::TooDeep, at);
    }
    ValueSchema schema;
    schema.kind = Kind::Ref;
    schema.ref = definition->name;
    schema.definition = definition->schema;
    if (auto failure = readAnnotations(members, schema)) {
        return *failure;
    }
    if (auto bad = readDefault(members, context, schema)) {
        return *bad;
    }
    return schema;
}

// NOLINTNEXTLINE(misc-no-recursion)
Parsed parseNode(const json::Value &node, NodeContext context, std::size_t depth, const Refs &refs)
{
    if (node.kind() == json::Kind::Object && node.find("$ref") != nullptr) {
        return parseRef(node, context, depth, refs);
    }
    if (const std::optional<std::string_view> type = compositeType(node)) {
        return parseComposite(node, context, depth, *type == "array", refs);
    }
    auto scalar = parseScalarSchema(node, context);
    if (auto *failure = std::get_if<SchemaError>(&scalar)) {
        return std::move(*failure);
    }
    ValueSchema schema;
    schema.scalar = std::move(std::get<ScalarSchema>(scalar));
    // §5.5: an x-anyType that lists array-of-string counts as a list.
    if (listsArrayOfString(schema.scalar) && depth >= kMaxNesting) {
        return error(SchemaErrorCode::TooDeep, memberIndex(node, "x-anyType"));
    }
    return schema;
}

} // namespace

// The result is the argument or a definition it shares, so it lives as long as the argument.
const ValueSchema &resolved(const ValueSchema &schema)
{
    // NOLINTNEXTLINE(bugprone-return-const-ref-from-parameter)
    return schema.kind == Kind::Ref ? *schema.definition : schema;
}

const Definition *Definitions::find(std::string_view name) const
{
    const auto found = std::ranges::lower_bound(byName, name, std::less<>{}, [this](std::size_t i) {
        return std::string_view(entries[i].name);
    });
    if (found == byName.end() || entries[*found].name != name) {
        return nullptr;
    }
    return &entries[*found];
}

std::variant<Definitions, SchemaError> parseDefinitions(const json::Value &defs)
{
    if (defs.kind() != json::Kind::Object) {
        return error(SchemaErrorCode::NotAnObject);
    }
    Definitions definitions;
    const auto all = defs.members();
    definitions.entries.reserve(all.size());
    for (std::size_t i = 0; i < all.size(); ++i) {
        if (!isId(all[i].key)) { // §5.6: `$defs` names use the id syntax (§3)
            return error(SchemaErrorCode::BadKeywordValue, i);
        }
        Parsed parsed =
            parseNode(all[i].value, kChild, 0, Refs{.definitions = nullptr, .inDefinition = true});
        if (auto *failure = std::get_if<SchemaError>(&parsed)) {
            return inChild(std::move(*failure), i);
        }
        auto schema = std::make_shared<const ValueSchema>(std::move(std::get<ValueSchema>(parsed)));
        const std::size_t levels = nestingLevels(*schema);
        definitions.entries.push_back(
            Definition{.name = all[i].key, .schema = std::move(schema), .levels = levels});
    }
    definitions.byName.resize(definitions.entries.size());
    std::iota(definitions.byName.begin(), definitions.byName.end(), std::size_t{0});
    std::ranges::sort(definitions.byName, std::less<>{}, [&definitions](std::size_t i) {
        return std::string_view(definitions.entries[i].name);
    });
    return definitions;
}

std::variant<ValueSchema, SchemaError>
parseValueSchema(const json::Value &node, NodeContext context, const Definitions &definitions)
{
    return parseNode(node, context, 0, Refs{.definitions = &definitions, .inDefinition = false});
}

std::variant<ValueSchema, SchemaError> parseValueSchema(const json::Value &node,
                                                        NodeContext context)
{
    return parseNode(node, context, 0, Refs{});
}

} // namespace hyprconfig::core::schema
