#include "core/valueedit.h"

#include "core/groupfields.h"
#include "core/scalarcheck.h"
#include "core/scalarschema.h"
#include "core/schemastorage.h"
#include "core/valuecheck.h"

#include <algorithm>
#include <iterator>
#include <optional>
#include <span>
#include <string_view>
#include <utility>

namespace hyprconfig::core::schema {

namespace {

using Kind = ValueSchema::Kind;
using Issues = std::vector<Issue>;
using Result = std::variant<json::Value, Issues>;
using Steps = std::span<const ValuePathStep>;

Issues refused(IssueCode code, Steps at)
{
    Issues issues;
    issues.push_back({.code = code, .path = {at.begin(), at.end()}, .optionId = {}});
    return issues;
}

ValuePath below(Steps path, ValuePathStep step)
{
    ValuePath result(path.begin(), path.end());
    result.push_back(std::move(step));
    return result;
}

std::vector<json::Value> copyOf(std::span<const json::Value> items)
{
    std::vector<json::Value> copies;
    copies.reserve(items.size() + 1);
    for (const json::Value &item : items) {
        copies.push_back(item.clone());
    }
    return copies;
}

std::vector<json::Member> copyOf(std::span<const json::Member> members)
{
    std::vector<json::Member> copies;
    copies.reserve(members.size() + 1);
    for (const json::Member &member : members) {
        copies.push_back({.key = member.key, .value = member.value.clone()});
    }
    return copies;
}

// The keys always differ: they come from one object, or were looked up in it first.
json::Value objectOf(std::vector<json::Member> members)
{
    std::optional<json::Value> object = json::Value::fromMembers(std::move(members));
    return object ? std::move(*object) : json::Value();
}

// The part of `value` at `path`, or null.
const json::Value *partAt(const json::Value *value, Steps path)
{
    for (const ValuePathStep &step : path) {
        if (value == nullptr) {
            return nullptr;
        }
        if (const auto *key = std::get_if<std::string>(&step)) {
            value = value->find(*key);
        } else if (const auto *index = std::get_if<std::size_t>(&step)) {
            const auto items = value->items();
            value = *index < items.size() ? &items[*index] : nullptr;
        }
    }
    return value;
}

// A copy of `parent` with `child` at `step`: an item that is there, or a member, new or not.
json::Value withChild(const json::Value &parent, const ValuePathStep &step, json::Value child)
{
    if (const auto *index = std::get_if<std::size_t>(&step)) {
        std::vector<json::Value> items = copyOf(parent.items());
        items[*index] = std::move(child);
        return json::Value::fromItems(std::move(items));
    }
    const auto &key = std::get<std::string>(step);
    std::vector<json::Member> members = copyOf(parent.members());
    const auto member = std::ranges::find(members, key, &json::Member::key);
    if (member != members.end()) {
        member->value = std::move(child);
    } else {
        members.push_back({.key = key, .value = std::move(child)});
    }
    return objectOf(std::move(members));
}

// The node of a member of a group or a map, or null for a field the group does not list.
const ValueSchema *memberNode(const ValueSchema &shape, std::string_view key)
{
    if (shape.kind == Kind::Map) {
        return shape.entries.get();
    }
    const Field *field = shape.findField(key);
    return field != nullptr ? field->schema.get() : nullptr;
}

bool isObject(const ValueSchema &shape)
{
    return shape.kind == Kind::Group || shape.kind == Kind::Map;
}

// Whether `value` sets a command field.
// NOLINTNEXTLINE(misc-no-recursion): bounded by the schema's nesting limit.
bool setsCommand(const ValueSchema &node, const json::Value &value)
{
    const ValueSchema &shape = resolved(node);
    if (shape.executes || shape.scalar.executes) {
        return true;
    }
    if (shape.kind == Kind::List) {
        for (const json::Value &item : value.items()) { // NOLINT(readability-use-anyofallof)
            if (setsCommand(*shape.items, item)) {
                return true;
            }
        }
    }
    if (isObject(shape)) {
        for (const json::Member &member : value.members()) {
            const ValueSchema *child = memberNode(shape, member.key);
            if (child != nullptr && setsCommand(*child, member.value)) {
                return true;
            }
        }
    }
    return false;
}

// A copy of `value` without the fields that its groups do not list.
// NOLINTNEXTLINE(misc-no-recursion): bounded by the schema's nesting limit.
json::Value onlyKnown(const ValueSchema &node, const json::Value &value)
{
    const ValueSchema &shape = resolved(node);
    if (shape.kind == Kind::List && value.kind() == json::Kind::Array) {
        std::vector<json::Value> items;
        for (const json::Value &item : value.items()) {
            items.push_back(onlyKnown(*shape.items, item));
        }
        return json::Value::fromItems(std::move(items));
    }
    if (isObject(shape) && value.kind() == json::Kind::Object) {
        std::vector<json::Member> members;
        for (const json::Member &member : value.members()) {
            if (const ValueSchema *child = memberNode(shape, member.key)) {
                members.push_back({.key = member.key, .value = onlyKnown(*child, member.value)});
            }
        }
        return objectOf(std::move(members));
    }
    return value.clone();
}

constexpr std::size_t kOpaqueLength = 7; // #RRGGBB

// A color with its alpha channel (§9.3).
std::string fullColor(std::string_view color)
{
    return std::string(color) + (color.size() == kOpaqueLength ? "FF" : "");
}

bool isColorNode(const ScalarSchema &scalar)
{
    return scalar.string.format == Format::Color;
}

bool sameScalar(const ScalarSchema &scalar, const json::Value &a, const json::Value &b)
{
    if (a.kind() == json::Kind::String && b.kind() == json::Kind::String) {
        if (isColorNode(scalar)) {
            return equalIgnoringAsciiCase(fullColor(a.string()), fullColor(b.string()));
        }
        if (scalar.enumCaseInsensitive) {
            return equalIgnoringAsciiCase(a.string(), b.string());
        }
    }
    return a == b;
}

// Whether `given`, from the user, says the same as `old`. Fields of `old` that the schema does not
// know do not count: the user does not see them.
// NOLINTNEXTLINE(misc-no-recursion): bounded by the schema's nesting limit.
bool sameMeaning(const ValueSchema &node, const json::Value &old, const json::Value &given)
{
    const ValueSchema &shape = resolved(node);
    if (shape.kind == Kind::Scalar) {
        return sameScalar(shape.scalar, old, given);
    }
    if (old.kind() != given.kind()) {
        return false;
    }
    if (shape.kind == Kind::List) {
        const auto oldItems = old.items();
        const auto items = given.items();
        if (oldItems.size() != items.size()) {
            return false;
        }
        for (std::size_t i = 0; i < items.size(); ++i) {
            if (!sameMeaning(*shape.items, oldItems[i], items[i])) {
                return false;
            }
        }
        return true;
    }
    const auto known = std::ranges::count_if(old.members(), [&shape](const json::Member &member) {
        return memberNode(shape, member.key) != nullptr;
    });
    if (known != std::ssize(given.members())) {
        return false;
    }
    for (const json::Member &member : given.members()) { // NOLINT(readability-use-anyofallof)
        const ValueSchema *child = memberNode(shape, member.key);
        const json::Value *before = old.find(member.key);
        if (child == nullptr || before == nullptr || !sameMeaning(*child, *before, member.value)) {
            return false;
        }
    }
    return true;
}

// The values that the schema gives a part when it is new: its own default, and its place in the
// default of each part around it.
using Defaults = std::vector<const json::Value *>;

Defaults defaultsBelow(const Defaults &around, const ValuePathStep &step, const ValueSchema &node)
{
    Defaults defaults;
    if (const json::Value *own = annotations(node).defaultValue) {
        defaults.push_back(own);
    }
    for (const json::Value *value : around) {
        if (const json::Value *part = partAt(value, {&step, 1})) {
            defaults.push_back(part);
        }
    }
    return defaults;
}

// Whether the user chose nothing in `given`, a new part: it is one of its defaults or, when it has
// none, what a new part starts with (ui-bridge §7, newValue()). That is an empty list or map, the
// startingValue() of an `x-anyType`, or a group of fields that each pass this.
// NOLINTNEXTLINE(misc-no-recursion): bounded by the schema's nesting limit.
bool isDefault(const ValueSchema &node, const Defaults &defaults, const json::Value &given)
{
    if (!defaults.empty()) {
        return std::ranges::any_of(defaults, [&node, &given](const json::Value *value) {
            return sameMeaning(node, *value, given);
        });
    }
    const ValueSchema &shape = resolved(node);
    if (shape.kind == Kind::Scalar) {
        const std::optional<json::Value> start = startingValue(shape.scalar);
        return start && *start == given;
    }
    if (shape.kind != Kind::Group) {
        return given.items().empty() && given.members().empty();
    }
    for (const json::Member &member : given.members()) { // NOLINT(readability-use-anyofallof)
        const ValueSchema *child = memberNode(shape, member.key);
        if (child == nullptr ||
            !isDefault(*child, defaultsBelow({}, member.key, *child), member.value)) {
            return false;
        }
    }
    return true;
}

// Makes the value to keep from the one the user gave. Whether it is valid is checked afterwards.
class Builder
{
  public:
    // Makes the part at `path`. `old` is the value that `given` replaces, or null.
    json::Value make(const ValueSchema &node, ValuePath path, const json::Value *old,
                     const json::Value &given)
    {
        m_path = std::move(path);
        if (m_path.empty()) {
            return build(node, old, defaultsBelow({}, {}, node), given);
        }
        ValuePathStep step = std::move(m_path.back());
        m_path.pop_back();
        return buildBelow(std::move(step), node, old, {}, given);
    }

    [[nodiscard]] Issues takeIssues() { return std::move(m_issues); }

  private:
    // NOLINTNEXTLINE(misc-no-recursion): bounded by the schema's nesting limit.
    json::Value build(const ValueSchema &node, const json::Value *old, const Defaults &defaults,
                      const json::Value &given)
    {
        const ValueSchema &shape = resolved(node);
        if (shape.kind == Kind::Scalar) {
            const bool keep = old != nullptr && sameScalar(shape.scalar, *old, given) &&
                              !checkValue(shape.scalar, *old);
            return keep ? old->clone() : asInSchema(shape.scalar, given);
        }
        if (shape.kind == Kind::List && given.kind() == json::Kind::Array) {
            return buildList(*shape.items, old, defaults, given.items());
        }
        if (isObject(shape) && given.kind() == json::Kind::Object) {
            return buildObject(shape, old, defaults, given);
        }
        return given.clone();
    }

    // A new scalar: an enum value as the schema spells it, a color with its alpha channel unless
    // the schema has no room for one.
    static json::Value asInSchema(const ScalarSchema &scalar, const json::Value &given)
    {
        if (given.kind() != json::Kind::String) {
            return given.clone();
        }
        for (const json::Value &value : scalar.enumValues) {
            if (sameScalar(scalar, value, given)) {
                return value.clone();
            }
        }
        if (isColorNode(scalar)) {
            const std::string full = fullColor(given.string());
            const std::string opaque = full.substr(0, kOpaqueLength);
            for (const std::string &color : {full, opaque}) {
                if (equalIgnoringAsciiCase(fullColor(color), full) &&
                    !checkString(color, scalar.string)) {
                    return json::Value::fromString(color);
                }
            }
        }
        return given.clone();
    }

    // NOLINTNEXTLINE(misc-no-recursion)
    json::Value buildList(const ValueSchema &node, const json::Value *old, const Defaults &defaults,
                          std::span<const json::Value> given)
    {
        const std::span<const json::Value> before =
            old != nullptr ? old->items() : std::span<const json::Value>{};
        const bool readOnly = annotations(node).readOnly;
        std::vector<json::Value> items;
        items.reserve(given.size());
        for (std::size_t i = 0; i < given.size(); ++i) {
            const bool keeps =
                i < before.size() && (readOnly || sameMeaning(node, before[i], given[i]));
            items.push_back(buildBelow(i, node, keeps ? &before[i] : nullptr, defaults, given[i]));
        }
        for (std::size_t i = given.size(); readOnly && i < before.size(); ++i) {
            report(IssueCode::ReadOnly, i);
        }
        return json::Value::fromItems(std::move(items));
    }

    // What was there keeps its order; what is new comes after it.
    // NOLINTNEXTLINE(misc-no-recursion)
    json::Value buildObject(const ValueSchema &shape, const json::Value *old,
                            const Defaults &defaults, const json::Value &given)
    {
        std::vector<json::Member> members;
        const auto add = [&](const std::string &key, json::Value value) {
            members.push_back({.key = key, .value = std::move(value)});
        };
        const std::span<const json::Member> before =
            old != nullptr ? old->members() : std::span<const json::Member>{};
        for (const auto &[key, was] : before) {
            const ValueSchema *node = memberNode(shape, key);
            const json::Value *value = given.find(key);
            if (node == nullptr) {
                add(key, was.clone());
            } else if (value != nullptr) {
                add(key, buildBelow(key, *node, &was, defaults, *value));
            } else if (annotations(*node).readOnly) {
                report(IssueCode::ReadOnly, key);
            }
        }
        for (const auto &[key, value] : given.members()) {
            const ValueSchema *node = memberNode(shape, key);
            if (node == nullptr) {
                report(IssueCode::BadKey, key);
            } else if (old == nullptr || old->find(key) == nullptr) {
                add(key, buildBelow(key, *node, nullptr, defaults, value));
            }
        }
        return objectOf(std::move(members));
    }

    // `around` holds the defaults of the list, group or map that the part is in.
    // NOLINTNEXTLINE(misc-no-recursion)
    json::Value buildBelow(ValuePathStep step, const ValueSchema &node, const json::Value *old,
                           const Defaults &around, const json::Value &given)
    {
        const bool readOnly = annotations(node).readOnly;
        if (readOnly && old != nullptr) {
            if (!sameMeaning(node, *old, given)) {
                report(IssueCode::ReadOnly, std::move(step));
            }
            return old->clone();
        }
        const Defaults defaults = defaultsBelow(around, step, node);
        if (readOnly && !isDefault(node, defaults, given)) {
            report(IssueCode::ReadOnly, step);
        }
        m_path.push_back(std::move(step));
        json::Value value = build(node, old, defaults, given);
        m_path.pop_back();
        return value;
    }

    void report(IssueCode code, ValuePathStep step)
    {
        if (m_issues.size() < kMaxValueIssues) {
            m_issues.push_back(
                {.code = code, .path = below(m_path, std::move(step)), .optionId = {}});
        }
    }

    ValuePath m_path;
    Issues m_issues;
};

// The rules of a list, which an `x-anyType` has too when it lists `array-of-string` (§5.8).
struct ListRules
{
    std::size_t minItems = 0;
    std::size_t maxItems = 0;
    bool uniqueItems = false;
    bool ordered = false;
};

// Nothing when no list can be there.
std::optional<ListRules> listRules(const SchemaPart &part)
{
    if (!part || part.stringItem) {
        return std::nullopt;
    }
    const ValueSchema &shape = resolved(*part.schema);
    if (shape.kind == Kind::List) {
        return ListRules{
            .minItems = shape.minItems,
            .maxItems = shape.maxItems,
            .uniqueItems = shape.uniqueItems,
            .ordered = shape.ordered,
        };
    }
    if (shape.kind == Kind::Scalar && listsArrayOfString(shape.scalar)) {
        return ListRules{
            .minItems = shape.scalar.minItems,
            .maxItems = shape.scalar.maxItems,
            .ordered = shape.scalar.ordered,
        };
    }
    return std::nullopt;
}

// Why nothing can change the part, or make, remove or move what is in it.
std::optional<IssueCode> lockOf(const SchemaPart &part)
{
    if (part.executes) {
        return IssueCode::Command;
    }
    if (detail::ContentsReader().read(*part.schema).hasCommand) {
        return IssueCode::CommandInside;
    }
    return part.readOnly ? std::optional(IssueCode::ReadOnly) : std::nullopt;
}

class Editor
{
  public:
    Editor(const ValueSchema &schema, const CurrentValue &current)
        : m_schema(schema), m_value(current.set)
    {
        if (m_value == nullptr && current.inherited != nullptr) {
            m_made = onlyKnown(schema, *current.inherited);
            m_value = &*m_made;
        }
    }
    ~Editor() = default;
    Editor(const Editor &) = delete; // `m_value` may point into it
    Editor &operator=(const Editor &) = delete;
    Editor(Editor &&) = delete;
    Editor &operator=(Editor &&) = delete;

    Result operator()(const SetPart &edit) const
    {
        const SchemaPart part = schemaAt(m_schema, edit.path);
        if (const auto refusal = refusalOf(part, edit.path)) {
            return *refusal;
        }
        const json::Value *old = partAt(m_value, edit.path);
        if (edit.path.empty()) {
            return newPart(part, edit.path, old, edit.value);
        }
        const Steps around = Steps(edit.path).first(edit.path.size() - 1);
        const json::Value *parent = partAt(m_value, around);
        const ValueSchema &parentShape = resolved(*schemaAt(m_schema, around).schema);
        const bool newField = parentShape.kind == Kind::Group && parent != nullptr &&
                              parent->kind() == json::Kind::Object;
        if (old == nullptr && !newField) {
            return refused(IssueCode::BadPath, edit.path);
        }
        Result made = newPart(part, edit.path, old, edit.value);
        auto *value = std::get_if<json::Value>(&made);
        if (value == nullptr) {
            return made;
        }
        if (parentShape.uniqueItems && repeats(parent->items(), old, *value)) {
            return refused(IssueCode::DuplicateItem, edit.path);
        }
        return unlessRepeated(edit.path, replaced(edit.path, std::move(*value)));
    }

    Result operator()(const InsertItem &edit) const
    {
        const SchemaPart part = schemaAt(m_schema, edit.list);
        const std::optional<ListRules> rules = listRules(part);
        const json::Value *list = listAt(edit.list);
        if (const auto refusal = refusalOf(part, edit.list)) {
            return *refusal;
        }
        if (!rules || list == nullptr) {
            return refused(IssueCode::BadPath, edit.list);
        }
        const auto items = list->items();
        const ValuePath at = below(edit.list, edit.index);
        if (edit.index > items.size()) {
            return refused(IssueCode::BadPath, at);
        }
        if (items.size() >= rules->maxItems) {
            return refused(IssueCode::TooManyItems, edit.list);
        }
        Result made = newPart(schemaAt(m_schema, at), at, nullptr, edit.value);
        auto *item = std::get_if<json::Value>(&made);
        if (item == nullptr) {
            return made;
        }
        if (rules->uniqueItems && repeats(items, nullptr, *item)) {
            return refused(IssueCode::DuplicateItem, at);
        }
        std::vector<json::Value> changed = copyOf(items);
        changed.insert(changed.begin() + static_cast<std::ptrdiff_t>(edit.index), std::move(*item));
        return unlessRepeated(at, replaced(edit.list, json::Value::fromItems(std::move(changed))));
    }

    Result operator()(const RemovePart &edit) const
    {
        const SchemaPart part = schemaAt(m_schema, edit.path);
        if (const auto refusal = refusalOf(part, edit.path)) {
            return *refusal;
        }
        if (edit.path.empty() || partAt(m_value, edit.path) == nullptr) {
            return refused(IssueCode::BadPath, edit.path);
        }
        const Steps around = Steps(edit.path).first(edit.path.size() - 1);
        const json::Value &parent = *partAt(m_value, around);
        const SchemaPart parentPart = schemaAt(m_schema, around);
        if (const auto *index = std::get_if<std::size_t>(&edit.path.back())) {
            const std::optional<ListRules> rules = listRules(parentPart);
            if (rules && parent.items().size() <= rules->minItems) {
                return refused(IssueCode::TooFewItems, around);
            }
            std::vector<json::Value> items = copyOf(parent.items());
            items.erase(items.begin() + static_cast<std::ptrdiff_t>(*index));
            return replaced(around, json::Value::fromItems(std::move(items)));
        }
        const auto &key = std::get<std::string>(edit.path.back());
        const ValueSchema &shape = resolved(*parentPart.schema);
        if (shape.kind == Kind::Group && shape.findField(key)->required) {
            return refused(IssueCode::MissingField, edit.path);
        }
        if (shape.kind == Kind::Map && parent.members().size() <= shape.minEntries) {
            return refused(IssueCode::TooFewEntries, around);
        }
        std::vector<json::Member> members = copyOf(parent.members());
        std::erase_if(members, [&key](const json::Member &member) { return member.key == key; });
        return unlessRepeated(around, replaced(around, objectOf(std::move(members))));
    }

    Result operator()(const MoveItem &edit) const
    {
        const SchemaPart part = schemaAt(m_schema, edit.list);
        const std::optional<ListRules> rules = listRules(part);
        const json::Value *list = listAt(edit.list);
        if (const auto refusal = refusalOf(part, edit.list)) {
            return *refusal;
        }
        if (!rules || list == nullptr) {
            return refused(IssueCode::BadPath, edit.list);
        }
        if (!rules->ordered) {
            return refused(IssueCode::NotOrdered, edit.list);
        }
        for (const std::size_t index : {edit.from, edit.to}) {
            if (index >= list->items().size()) {
                return refused(IssueCode::BadPath, below(edit.list, index));
            }
        }
        std::vector<json::Value> items = copyOf(list->items());
        json::Value item = std::move(items[edit.from]);
        items.erase(items.begin() + static_cast<std::ptrdiff_t>(edit.from));
        items.insert(items.begin() + static_cast<std::ptrdiff_t>(edit.to), std::move(item));
        return replaced(edit.list, json::Value::fromItems(std::move(items)));
    }

    Result operator()(const AddEntry &edit) const
    {
        const SchemaPart part = schemaAt(m_schema, edit.map);
        const json::Value *map = mapAt(part, edit.map);
        if (const auto refusal = refusalOf(part, edit.map)) {
            return *refusal;
        }
        if (map == nullptr) {
            return refused(IssueCode::BadPath, edit.map);
        }
        const ValueSchema &shape = resolved(*part.schema);
        const ValuePath at = below(edit.map, edit.key);
        if (map->find(edit.key) != nullptr) {
            return refused(IssueCode::DuplicateKey, at);
        }
        if (map->members().size() >= shape.maxEntries) {
            return refused(IssueCode::TooManyEntries, edit.map);
        }
        if (checkString(edit.key, shape.keys)) {
            return refused(IssueCode::BadKey, at);
        }
        Result made = newPart(schemaAt(m_schema, at), at, nullptr, edit.value);
        auto *value = std::get_if<json::Value>(&made);
        return value != nullptr ? replaced(at, std::move(*value)) : std::move(made);
    }

    Result operator()(const RenameKey &edit) const
    {
        const SchemaPart part = schemaAt(m_schema, edit.map);
        const json::Value *map = mapAt(part, edit.map);
        if (const auto refusal = refusalOf(part, edit.map)) {
            return *refusal;
        }
        if (map == nullptr) {
            return refused(IssueCode::BadPath, edit.map);
        }
        const ValuePath entry = below(edit.map, edit.oldKey);
        if (map->find(edit.oldKey) == nullptr) {
            return refused(IssueCode::BadPath, entry);
        }
        if (schemaAt(m_schema, entry).readOnly) { // the old key would lose its value
            return refused(IssueCode::ReadOnly, entry);
        }
        std::vector<json::Member> members = copyOf(map->members());
        if (edit.newKey != edit.oldKey) {
            if (map->find(edit.newKey) != nullptr) {
                return refused(IssueCode::DuplicateKey, below(edit.map, edit.newKey));
            }
            if (checkString(edit.newKey, resolved(*part.schema).keys)) {
                return refused(IssueCode::BadKey, below(edit.map, edit.newKey));
            }
            std::ranges::find(members, edit.oldKey, &json::Member::key)->key = edit.newKey;
        }
        return replaced(edit.map, objectOf(std::move(members)));
    }

  private:
    [[nodiscard]] const json::Value *listAt(Steps path) const
    {
        const json::Value *list = partAt(m_value, path);
        return list != nullptr && list->kind() == json::Kind::Array ? list : nullptr;
    }

    [[nodiscard]] const json::Value *mapAt(const SchemaPart &part, Steps path) const
    {
        const json::Value *map = partAt(m_value, path);
        const bool isMap = part && !part.stringItem && resolved(*part.schema).kind == Kind::Map;
        return isMap && map != nullptr && map->kind() == json::Kind::Object ? map : nullptr;
    }

    // What every edit asks first: that the schema has the part, and that nothing locks it.
    [[nodiscard]] static std::optional<Issues> refusalOf(const SchemaPart &part, Steps path)
    {
        const std::optional<IssueCode> code = part ? lockOf(part) : IssueCode::BadPath;
        return code ? std::optional(refused(*code, path)) : std::nullopt;
    }

    // The part to keep for `given`, checked, or its problems.
    [[nodiscard]] static Result newPart(const SchemaPart &part, const ValuePath &path,
                                        const json::Value *old, const json::Value &given)
    {
        if (part.stringItem) { // no node of its own, see SchemaPart
            const std::optional<IssueCode> code =
                given.kind() == json::Kind::String
                    ? checkString(given.string(), resolved(*part.schema).scalar.string)
                    : IssueCode::WrongType;
            return code ? Result(refused(*code, path)) : Result(given.clone());
        }
        Builder builder;
        json::Value value = builder.make(*part.schema, path, old, given);
        Issues issues = builder.takeIssues();
        for (Issue &issue : validateValue(*part.schema, value)) {
            issue.path.insert(issue.path.begin(), path.begin(), path.end());
            issues.push_back(std::move(issue));
        }
        return issues.empty() ? Result(std::move(value)) : Result(std::move(issues));
    }

    // Whether an item other than `old`, which `item` replaces, equals `item` (§5.2).
    [[nodiscard]] static bool repeats(std::span<const json::Value> items, const json::Value *old,
                                      const json::Value &item)
    {
        return std::ranges::any_of(items, [old, &item](const json::Value &other) {
            return &other != old && other == item;
        });
    }

    // `result`, the whole value after a change at `path`, unless the change made an item that the
    // path goes through the same thing as another one of its list (`x-uniqueBy`, §5.5).
    [[nodiscard]] Result unlessRepeated(Steps path, Result result) const
    {
        const auto *whole = std::get_if<json::Value>(&result);
        for (std::size_t i = 0; whole != nullptr && i < path.size(); ++i) {
            const auto *index = std::get_if<std::size_t>(&path[i]);
            const ValueSchema &list = resolved(*schemaAt(m_schema, path.first(i)).schema);
            if (index == nullptr || list.uniqueBy.empty()) {
                continue;
            }
            const auto items = partAt(whole, path.first(i))->items();
            const auto identity = identityOf(list, items[*index]);
            for (std::size_t other = 0; identity.has_value() && other < items.size(); ++other) {
                if (other != *index && identityOf(list, items[other]) == identity) {
                    return refused(IssueCode::DuplicateItem, path.first(i + 1));
                }
            }
        }
        return result;
    }

    // The whole value, with `part` at `path`.
    [[nodiscard]] Result replaced(Steps path, json::Value part) const
    {
        for (std::size_t length = path.size(); length > 0; --length) {
            part = withChild(*partAt(m_value, path.first(length - 1)), path[length - 1],
                             std::move(part));
        }
        if (m_made) {
            if (setsCommand(m_schema, part)) {
                return refused(IssueCode::CommandInside, path);
            }
            if (Issues issues = validateValue(m_schema, part); !issues.empty()) {
                return issues;
            }
        }
        return part;
    }

    const ValueSchema &m_schema;
    std::optional<json::Value> m_made; // the start of a value the scope does not have yet
    const json::Value *m_value;        // what the edit changes, or null
};

} // namespace

std::variant<json::Value, std::vector<Issue>>
applyEdit(const ValueSchema &schema, const CurrentValue &current, const ValueEdit &edit)
{
    return std::visit(Editor(schema, current), edit);
}

// NOLINTNEXTLINE(misc-no-recursion): bounded by the schema's nesting limit.
bool givesBack(const ValueSchema &schema, const json::Value &saved, const json::Value &value)
{
    const ValueSchema &shape = resolved(schema);
    if (shape.kind == Kind::Scalar) {
        return saved == value ||
               (sameScalar(shape.scalar, saved, value) && !checkValue(shape.scalar, saved));
    }
    const auto items = value.items();
    const auto members = value.members();
    // A part that no edit touched may have the wrong type, and then no node for what is in it.
    const bool fits = shape.kind == Kind::List ? value.kind() == json::Kind::Array
                                               : value.kind() == json::Kind::Object;
    if (!fits || saved.kind() != value.kind() || saved.items().size() != items.size() ||
        saved.members().size() != members.size()) {
        return saved == value;
    }
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (!givesBack(*shape.items, saved.items()[i], items[i])) {
            return false;
        }
    }
    // NOLINTNEXTLINE(misc-no-recursion): bounded by the schema's nesting limit.
    return std::ranges::all_of(members, [&shape, &saved](const json::Member &member) {
        const ValueSchema *node = memberNode(shape, member.key);
        const json::Value *before = saved.find(member.key);
        return before != nullptr && (node != nullptr ? givesBack(*node, *before, member.value)
                                                     : *before == member.value);
    });
}

namespace {

// sameCommands() for each member of `from`, which can be null, and the one of `other` with its key.
// NOLINTNEXTLINE(misc-no-recursion): bounded by the schema's nesting limit.
bool sameCommandMembers(const ValueSchema &shape, const json::Value *from, const json::Value *other)
{
    const auto members = from != nullptr ? from->members() : std::span<const json::Member>();
    // NOLINTNEXTLINE(misc-no-recursion): bounded by the schema's nesting limit.
    return std::ranges::all_of(members, [&shape, other](const json::Member &member) {
        const ValueSchema *node = memberNode(shape, member.key);
        const json::Value *counterpart = other != nullptr ? other->find(member.key) : nullptr;
        return node == nullptr || sameCommands(*node, &member.value, counterpart);
    });
}

} // namespace

// NOLINTNEXTLINE(misc-no-recursion): bounded by the schema's nesting limit.
bool sameCommands(const ValueSchema &schema, const json::Value *a, const json::Value *b)
{
    const ValueSchema &shape = resolved(schema);
    if (!detail::ContentsReader().read(shape).hasCommand) {
        return true;
    }
    const auto expected = shape.kind == Kind::List ? json::Kind::Array : json::Kind::Object;
    const auto fits = [expected](const json::Value *value) {
        return value == nullptr || value->kind() == expected;
    };
    // A command, or a value of the wrong type: nothing says what in it the target would run.
    if (shape.kind == Kind::Scalar || shape.executes || !fits(a) || !fits(b)) {
        return a == nullptr || b == nullptr ? a == b : *a == *b;
    }
    if (shape.kind != Kind::List) {
        return sameCommandMembers(shape, a, b) && sameCommandMembers(shape, b, a);
    }
    const auto itemAt = [](const json::Value *list, std::size_t index) {
        return list != nullptr && index < list->items().size() ? &list->items()[index] : nullptr;
    };
    for (std::size_t i = 0;; ++i) {
        const json::Value *itemA = itemAt(a, i);
        const json::Value *itemB = itemAt(b, i);
        if (itemA == nullptr && itemB == nullptr) {
            return true;
        }
        if (!sameCommands(*shape.items, itemA, itemB)) {
            return false;
        }
    }
}

} // namespace hyprconfig::core::schema
