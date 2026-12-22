#include "core/schemacatalog.h"

#include "core/duplicates.h"
#include "core/schemakeywords.h"
#include "core/schematext.h"

#include <algorithm>
#include <array>
#include <functional>
#include <numeric>
#include <set>
#include <span>
#include <utility>

namespace hyprconfig::core::schema {

namespace {

using detail::error;
using detail::inChild;
using detail::memberIndex;

using Failure = std::optional<SchemaError>;

// A field of a closed object.
struct FieldRule
{
    std::string_view name;
    std::optional<json::Kind> kind = std::nullopt; // nothing: the reader of the field checks it
    bool required = false;
};

// Whether `node` is an object with only the listed fields, each of its kind, and all the required
// ones.
Failure checkObject(const json::Value &node, std::span<const FieldRule> rules)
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

// The readers below take an object whose fields checkObject() has checked, or the root of an
// option, and read one field into `out`. They leave `out` as it is when the field is absent.

Failure readText(const json::Value &object, std::string_view name, TextKind kind, std::string &out)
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

Failure readName(const json::Value &object, std::string_view name, bool (*valid)(std::string_view),
                 std::string &out)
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

Failure readVersion(const json::Value &object, std::string_view name, std::optional<Version> &out)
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

Failure readFlag(const json::Value &object, std::string_view name, bool &out)
{
    const json::Value *value = object.find(name);
    if (value == nullptr) {
        return std::nullopt;
    }
    if (value->kind() != json::Kind::Boolean) {
        return error(SchemaErrorCode::WrongKeywordType, memberIndex(object, name));
    }
    out = value->boolean();
    return std::nullopt;
}

// The keywords of an option's root (§4).

Failure readScopes(const json::Value &node, Option &option)
{
    const json::Value *scopes = node.find("x-scopes");
    if (scopes == nullptr) {
        return std::nullopt;
    }
    const std::size_t at = memberIndex(node, "x-scopes");
    if (scopes->kind() != json::Kind::Array) {
        return error(SchemaErrorCode::WrongKeywordType, at);
    }
    option.global = false;
    const auto items = scopes->items();
    if (items.empty()) {
        return error(SchemaErrorCode::BadKeywordValue, at);
    }
    for (std::size_t i = 0; i < items.size(); ++i) {
        bool *scope = nullptr;
        if (items[i].string() == "global") {
            scope = &option.global;
        } else if (items[i].string() == "monitor") {
            scope = &option.monitor;
        } else {
            return inChild(error(SchemaErrorCode::BadKeywordValue, i), at);
        }
        if (*scope) {
            return error(SchemaErrorCode::Repeated, at);
        }
        *scope = true;
    }
    return std::nullopt;
}

Failure readApply(const json::Value &node, ApplyMode &out)
{
    using Entry = std::pair<std::string_view, ApplyMode>;
    static constexpr auto modes = std::to_array<Entry>({
        {"live", ApplyMode::Live},
        {"reload", ApplyMode::Reload},
        {"restart", ApplyMode::Restart},
    });
    const json::Value *value = node.find("x-apply");
    if (value == nullptr) {
        return std::nullopt;
    }
    const std::size_t at = memberIndex(node, "x-apply");
    if (value->kind() != json::Kind::String) {
        return error(SchemaErrorCode::WrongKeywordType, at);
    }
    const auto mode = detail::lookUp<decltype(modes), ApplyMode>(modes, value->string());
    if (!mode) {
        return error(SchemaErrorCode::BadKeywordValue, at);
    }
    out = *mode;
    return std::nullopt;
}

Failure readSearchWords(const json::Value &node, std::vector<std::string> &out)
{
    const json::Value *words = node.find("x-keywords");
    if (words == nullptr) {
        return std::nullopt;
    }
    const std::size_t at = memberIndex(node, "x-keywords");
    if (words->kind() != json::Kind::Array) {
        return error(SchemaErrorCode::WrongKeywordType, at);
    }
    const auto items = words->items();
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

// §11.2: both lie inside the file's range, and `x-since` is before `x-until`.
Failure readAvailability(const json::Value &node, const VersionRange &versions, Option &option)
{
    if (auto failure = readVersion(node, "x-since", option.since)) {
        return failure;
    }
    if (auto failure = readVersion(node, "x-until", option.until)) {
        return failure;
    }
    if (option.since && !versions.contains(*option.since)) {
        return error(SchemaErrorCode::BadKeywordValue, memberIndex(node, "x-since"));
    }
    if (option.until &&
        (*option.until <= versions.min() || (versions.max() && *option.until > *versions.max()))) {
        return error(SchemaErrorCode::BadKeywordValue, memberIndex(node, "x-until"));
    }
    if (option.since && option.until && *option.since >= *option.until) {
        return error(SchemaErrorCode::BadKeywordValue, memberIndex(node, "x-since"));
    }
    return std::nullopt;
}

// The keywords that need nothing from the other options.
Failure readRootKeywords(const json::Value &node, const VersionRange &versions, Option &option)
{
    if (auto failure = readScopes(node, option)) {
        return failure;
    }
    if (auto failure = readApply(node, option.apply)) {
        return failure;
    }
    if (auto failure = readSearchWords(node, option.searchWords)) {
        return failure;
    }
    for (const auto &[name, out] : {
             std::pair{"x-advanced", &option.advanced},
             std::pair{"x-sensitive", &option.sensitive},
             std::pair{"x-defaultFromTarget", &option.defaultFromTarget},
         }) {
        if (auto failure = readFlag(node, name, *out)) {
            return failure;
        }
    }
    return readAvailability(node, versions, option);
}

std::optional<std::size_t> optionIndex(const Catalog &catalog, std::string_view id)
{
    const auto found =
        std::ranges::lower_bound(catalog.byId, id, std::less<>{}, [&catalog](std::size_t i) {
            return std::string_view(catalog.options[i].id);
        });
    if (found == catalog.byId.end() || catalog.options[*found].id != id) {
        return std::nullopt;
    }
    return *found;
}

Failure readDeprecation(const json::Value &node, const Catalog &catalog, Option &option)
{
    static constexpr auto fields = std::to_array<FieldRule>({
        {.name = "message", .kind = json::Kind::String},
        {.name = "replacement", .kind = json::Kind::String},
    });
    const json::Value *value = node.find("x-deprecation");
    if (value == nullptr) {
        return std::nullopt;
    }
    const std::size_t at = memberIndex(node, "x-deprecation");
    if (auto failure = checkObject(*value, fields)) {
        return inChild(std::move(*failure), at);
    }
    const json::Value *deprecated = node.find("deprecated");
    if (deprecated == nullptr || !deprecated->boolean()) {
        return error(SchemaErrorCode::ConflictingKeywords, at);
    }
    Deprecation deprecation;
    if (auto failure = readText(*value, "message", TextKind::Description, deprecation.message)) {
        return inChild(std::move(*failure), at);
    }
    if (const json::Value *replacement = value->find("replacement")) {
        deprecation.replacement = optionIndex(catalog, replacement->string());
        if (!deprecation.replacement) {
            return inChild(
                error(SchemaErrorCode::UnknownOption, memberIndex(*value, "replacement")), at);
        }
    }
    option.deprecation = std::move(deprecation);
    return std::nullopt;
}

// Conditions (§8).

bool hasType(const json::Value &value, ScalarType type)
{
    switch (type) {
    case ScalarType::Boolean:
        return value.kind() == json::Kind::Boolean;
    case ScalarType::Integer:
        return value.isWholeNumber();
    case ScalarType::Number:
        return detail::isNumber(value);
    case ScalarType::String:
        return value.kind() == json::Kind::String;
    }
    return false; // Only reached for a value outside the enum.
}

// Reads the value or values a leaf compares with, from its member `at`. They must have the type
// `type` and, when `allowed` (the option's `enum`) is not empty, be in it.
Failure readComparedValues(const json::Value &node, std::size_t at, ScalarType type,
                           std::span<const json::Value> allowed, Condition &condition)
{
    const json::Value &operand = node.members()[at].value;
    std::span<const json::Value> values(&operand, 1);
    if (condition.kind == Condition::Kind::In) {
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
        condition.values.push_back(value.clone());
    }
    if (!duplicateItems(values).empty()) {
        return error(SchemaErrorCode::Repeated, at);
    }
    return std::nullopt;
}

using ParsedCondition = std::variant<Condition, SchemaError>;

// A condition without `all` or `any`. Its fields are already checked.
ParsedCondition parseLeaf(const json::Value &node, const Catalog &catalog)
{
    using Entry = std::pair<std::string_view, Condition::Kind>;
    static constexpr auto operators = std::to_array<Entry>({
        {"equals", Condition::Kind::Equals},
        {"notEquals", Condition::Kind::NotEquals},
        {"in", Condition::Kind::In},
    });
    // `option` and exactly one operator.
    const json::Value *id = node.find("option");
    if (id == nullptr || node.members().size() < 2) {
        return error(SchemaErrorCode::MissingKeyword);
    }
    if (node.members().size() > 2) {
        return error(SchemaErrorCode::ConflictingKeywords);
    }
    const std::optional<std::size_t> index = optionIndex(catalog, id->string());
    if (!index) {
        return error(SchemaErrorCode::UnknownOption);
    }
    const Option &option = catalog.options[*index];
    const ValueSchema &shape = resolved(option.value);
    const std::optional<ScalarType> type =
        shape.kind == ValueSchema::Kind::Scalar ? shape.scalar.type : std::nullopt;
    if (!type || option.defaultFromTarget) {
        return error(SchemaErrorCode::BadConditionOption);
    }
    const std::size_t at = node.members()[0].key == "option" ? 1 : 0;
    const auto kind =
        detail::lookUp<decltype(operators), Condition::Kind>(operators, node.members()[at].key);
    if (!kind) { // cannot happen: parseCondition() has refused any other field
        return error(SchemaErrorCode::UnknownKeyword, at);
    }
    Condition condition;
    condition.kind = *kind;
    condition.option = *index;
    if (auto failure = readComparedValues(node, at, *type, shape.scalar.enumValues, condition)) {
        return std::move(*failure);
    }
    return condition;
}

// NOLINTNEXTLINE(misc-no-recursion): at most kMaxConditionLevels deep.
ParsedCondition parseCondition(const json::Value &node, const Catalog &catalog, std::size_t level)
{
    static constexpr auto fields = std::to_array<FieldRule>({
        {.name = "option", .kind = json::Kind::String},
        {.name = "equals"},
        {.name = "notEquals"},
        {.name = "in"},
        {.name = "all", .kind = json::Kind::Array},
        {.name = "any", .kind = json::Kind::Array},
    });
    if (auto failure = checkObject(node, fields)) {
        return std::move(*failure);
    }
    if (level > kMaxConditionLevels) {
        return error(SchemaErrorCode::TooDeep);
    }
    const json::Value *all = node.find("all");
    const json::Value *any = node.find("any");
    if (all == nullptr && any == nullptr) {
        return parseLeaf(node, catalog);
    }
    if (node.members().size() != 1) {
        return error(SchemaErrorCode::ConflictingKeywords);
    }
    const auto items = (all != nullptr ? all : any)->items();
    if (items.empty()) {
        return error(SchemaErrorCode::BadKeywordValue, 0);
    }
    Condition condition;
    condition.kind = all != nullptr ? Condition::Kind::All : Condition::Kind::Any;
    for (std::size_t i = 0; i < items.size(); ++i) {
        ParsedCondition child = parseCondition(items[i], catalog, level + 1);
        if (auto *failure = std::get_if<SchemaError>(&child)) {
            return inChild(inChild(std::move(*failure), i), 0);
        }
        condition.children.push_back(std::move(std::get<Condition>(child)));
    }
    return condition;
}

// Adds every option the condition compares, once for each leaf.
// NOLINTNEXTLINE(misc-no-recursion): at most kMaxConditionLevels deep.
void collectOptions(const Condition &condition, std::vector<std::size_t> &out)
{
    if (condition.children.empty()) {
        out.push_back(condition.option);
        return;
    }
    for (const Condition &child : condition.children) {
        collectOptions(child, out);
    }
}

// The first option, in file order, that is part of a cycle of conditions or depends on one. Takes
// away the options that wait for nothing until none is left; what stays needs a cycle.
std::optional<std::size_t> firstInCycle(const std::vector<Option> &options)
{
    std::vector<std::size_t> waitsFor(options.size(), 0);
    std::vector<std::vector<std::size_t>> dependents(options.size());
    for (std::size_t i = 0; i < options.size(); ++i) {
        if (const std::optional<Condition> &when = options[i].when) {
            std::vector<std::size_t> needed;
            collectOptions(*when, needed);
            waitsFor[i] = needed.size();
            for (const std::size_t other : needed) {
                dependents[other].push_back(i);
            }
        }
    }
    std::vector<std::size_t> free;
    for (std::size_t i = 0; i < options.size(); ++i) {
        if (waitsFor[i] == 0) {
            free.push_back(i);
        }
    }
    while (!free.empty()) {
        const std::size_t done = free.back();
        free.pop_back();
        for (const std::size_t i : dependents[done]) {
            if (--waitsFor[i] == 0) {
                free.push_back(i);
            }
        }
    }
    const auto stuck = std::ranges::find_if(waitsFor, [](std::size_t n) { return n > 0; });
    if (stuck == waitsFor.end()) {
        return std::nullopt;
    }
    return static_cast<std::size_t>(stuck - waitsFor.begin());
}

// The keywords that name other options, once every option is known. Errors are in the `options`
// object.
Failure readReferences(const json::Value &options, Catalog &catalog)
{
    const auto all = options.members();
    for (std::size_t i = 0; i < all.size(); ++i) {
        const json::Value &node = all[i].value;
        if (auto failure = readDeprecation(node, catalog, catalog.options[i])) {
            return inChild(std::move(*failure), i);
        }
        if (const json::Value *when = node.find("x-when")) {
            ParsedCondition parsed = parseCondition(*when, catalog, 1);
            if (auto *failure = std::get_if<SchemaError>(&parsed)) {
                return inChild(inChild(std::move(*failure), memberIndex(node, "x-when")), i);
            }
            catalog.options[i].when = std::move(std::get<Condition>(parsed));
        }
    }
    if (const std::optional<std::size_t> stuck = firstInCycle(catalog.options)) {
        return inChild(
            error(SchemaErrorCode::ConditionCycle, memberIndex(all[*stuck].value, "x-when")),
            *stuck);
    }
    return std::nullopt;
}

// Reads every option but the keywords that name other options. Errors are in the `options` object.
Failure readOptions(const json::Value &options, Catalog &catalog)
{
    const auto all = options.members();
    catalog.options.reserve(all.size());
    for (std::size_t i = 0; i < all.size(); ++i) {
        if (!isId(all[i].key)) {
            return error(SchemaErrorCode::BadKeywordValue, i);
        }
        auto parsed =
            parseValueSchema(all[i].value, NodeContext{.optionRoot = true}, catalog.definitions);
        if (auto *failure = std::get_if<SchemaError>(&parsed)) {
            return inChild(std::move(*failure), i);
        }
        Option option;
        option.id = all[i].key;
        option.value = std::move(std::get<ValueSchema>(parsed));
        if (auto failure = readRootKeywords(all[i].value, catalog.versions, option)) {
            return inChild(std::move(*failure), i);
        }
        catalog.options.push_back(std::move(option));
    }
    catalog.byId.resize(catalog.options.size());
    std::iota(catalog.byId.begin(), catalog.byId.end(), std::size_t{0});
    std::ranges::sort(catalog.byId, std::less<>{}, [&catalog](std::size_t i) {
        return std::string_view(catalog.options[i].id);
    });
    return std::nullopt;
}

// Pages and sections (§6).

using ParsedSection = std::variant<Section, SchemaError>;
using ParsedPage = std::variant<Page, SchemaError>;

// `placed` says which options are already in a section.
ParsedSection parseSection(const json::Value &node, const Catalog &catalog,
                           std::vector<bool> &placed)
{
    static constexpr auto fields = std::to_array<FieldRule>({
        {.name = "id", .kind = json::Kind::String, .required = true},
        {.name = "title", .kind = json::Kind::String},
        {.name = "description", .kind = json::Kind::String},
        {.name = "options", .kind = json::Kind::Array, .required = true},
    });
    if (auto failure = checkObject(node, fields)) {
        return std::move(*failure);
    }
    Section section;
    if (auto failure = readName(node, "id", isId, section.id)) {
        return std::move(*failure);
    }
    if (auto failure = readText(node, "title", TextKind::Title, section.title)) {
        return std::move(*failure);
    }
    if (auto failure = readText(node, "description", TextKind::Description, section.description)) {
        return std::move(*failure);
    }
    const std::size_t at = memberIndex(node, "options");
    const auto items = node.members()[at].value.items();
    if (items.empty()) {
        return error(SchemaErrorCode::BadKeywordValue, at);
    }
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (items[i].kind() != json::Kind::String) {
            return inChild(error(SchemaErrorCode::WrongKeywordType, i), at);
        }
        const std::optional<std::size_t> index = optionIndex(catalog, items[i].string());
        if (!index) {
            return inChild(error(SchemaErrorCode::UnknownOption, i), at);
        }
        if (placed[*index]) {
            return inChild(error(SchemaErrorCode::Repeated, i), at);
        }
        placed[*index] = true;
        section.options.push_back(*index);
    }
    return section;
}

ParsedPage parsePage(const json::Value &node, const Catalog &catalog, std::vector<bool> &placed)
{
    static constexpr auto fields = std::to_array<FieldRule>({
        {.name = "id", .kind = json::Kind::String, .required = true},
        {.name = "title", .kind = json::Kind::String, .required = true},
        {.name = "description", .kind = json::Kind::String},
        {.name = "icon", .kind = json::Kind::String},
        {.name = "sections", .kind = json::Kind::Array, .required = true},
    });
    if (auto failure = checkObject(node, fields)) {
        return std::move(*failure);
    }
    Page page;
    if (auto failure = readName(node, "id", isId, page.id)) {
        return std::move(*failure);
    }
    if (auto failure = readText(node, "title", TextKind::Title, page.title)) {
        return std::move(*failure);
    }
    if (auto failure = readText(node, "description", TextKind::Description, page.description)) {
        return std::move(*failure);
    }
    if (auto failure = readName(node, "icon", isIdSegment, page.icon)) {
        return std::move(*failure);
    }
    const std::size_t at = memberIndex(node, "sections");
    const auto items = node.members()[at].value.items();
    if (items.empty()) {
        return error(SchemaErrorCode::BadKeywordValue, at);
    }
    std::set<std::string, std::less<>> ids;
    for (std::size_t i = 0; i < items.size(); ++i) {
        ParsedSection parsed = parseSection(items[i], catalog, placed);
        if (auto *failure = std::get_if<SchemaError>(&parsed)) {
            return inChild(inChild(std::move(*failure), i), at);
        }
        auto &section = std::get<Section>(parsed);
        if (!ids.insert(section.id).second) {
            return inChild(error(SchemaErrorCode::Repeated, i), at);
        }
        page.sections.push_back(std::move(section));
    }
    return page;
}

// Errors are in the document.
Failure readPages(const json::Value &document, Catalog &catalog)
{
    const std::size_t at = memberIndex(document, "groups");
    const auto items = document.members()[at].value.items();
    std::vector<bool> placed(catalog.options.size(), false);
    std::set<std::string, std::less<>> ids;
    for (std::size_t i = 0; i < items.size(); ++i) {
        ParsedPage parsed = parsePage(items[i], catalog, placed);
        if (auto *failure = std::get_if<SchemaError>(&parsed)) {
            return inChild(inChild(std::move(*failure), i), at);
        }
        auto &page = std::get<Page>(parsed);
        if (!ids.insert(page.id).second) {
            return inChild(error(SchemaErrorCode::Repeated, i), at);
        }
        catalog.pages.push_back(std::move(page));
    }
    const auto missing = std::ranges::find(placed, false);
    if (missing != placed.end()) {
        return inChild(error(SchemaErrorCode::NotInASection,
                             static_cast<std::size_t>(missing - placed.begin())),
                       memberIndex(document, "options"));
    }
    return std::nullopt;
}

// The top of the document (§2).

Failure checkDocument(const json::Value &document)
{
    static constexpr auto fields = std::to_array<FieldRule>({
        {.name = "hyprconfigSchema", .required = true},
        {.name = "target", .kind = json::Kind::String, .required = true},
        {.name = "title", .kind = json::Kind::String, .required = true},
        {.name = "versions", .kind = json::Kind::Object, .required = true},
        {.name = "$defs", .kind = json::Kind::Object},
        {.name = "groups", .kind = json::Kind::Array, .required = true},
        {.name = "options", .kind = json::Kind::Object, .required = true},
        {.name = "storage", .kind = json::Kind::Object, .required = true},
    });
    // First: a file of another format version may have fields this one does not know.
    const json::Value *format = document.find("hyprconfigSchema");
    if (format != nullptr && format->integer() != kFormatVersion) {
        return error(SchemaErrorCode::UnsupportedFormat, memberIndex(document, "hyprconfigSchema"));
    }
    return checkObject(document, fields);
}

// `versions` (§11.1). Errors are in the `versions` object.
std::variant<VersionRange, SchemaError> parseVersions(const json::Value &node)
{
    static constexpr auto fields = std::to_array<FieldRule>({
        {.name = "min", .kind = json::Kind::String, .required = true},
        {.name = "max", .required = true}, // a version or null
    });
    if (auto failure = checkObject(node, fields)) {
        return std::move(*failure);
    }
    std::optional<Version> min;
    std::optional<Version> max;
    if (auto failure = readVersion(node, "min", min)) {
        return std::move(*failure);
    }
    if (node.find("max")->kind() != json::Kind::Null) {
        if (auto failure = readVersion(node, "max", max)) {
            return std::move(*failure);
        }
    }
    const std::optional<VersionRange> range = min ? makeVersionRange(*min, max) : std::nullopt;
    if (!range) {
        return error(SchemaErrorCode::BadKeywordValue, memberIndex(node, "max"));
    }
    return *range;
}

} // namespace

const Option *Catalog::find(std::string_view id) const
{
    const std::optional<std::size_t> index = optionIndex(*this, id);
    return index ? &options[*index] : nullptr;
}

std::variant<Catalog, SchemaError> parseCatalog(const json::Value &document)
{
    if (auto failure = checkDocument(document)) {
        return std::move(*failure);
    }
    const auto versions = parseVersions(*document.find("versions"));
    if (const auto *failure = std::get_if<SchemaError>(&versions)) {
        return inChild(*failure, memberIndex(document, "versions"));
    }
    Catalog catalog{
        .target = {},
        .title = {},
        .versions = std::get<VersionRange>(versions),
        .definitions = {},
        .options = {},
        .byId = {},
        .pages = {},
    };
    if (auto failure = readName(document, "target", isId, catalog.target)) {
        return std::move(*failure);
    }
    if (auto failure = readText(document, "title", TextKind::Title, catalog.title)) {
        return std::move(*failure);
    }
    if (const json::Value *defs = document.find("$defs")) {
        auto parsed = parseDefinitions(*defs);
        if (auto *failure = std::get_if<SchemaError>(&parsed)) {
            return inChild(std::move(*failure), memberIndex(document, "$defs"));
        }
        catalog.definitions = std::move(std::get<Definitions>(parsed));
    }
    const json::Value &options = *document.find("options");
    const std::size_t optionsAt = memberIndex(document, "options");
    if (options.members().size() > kMaxOptions) {
        return error(SchemaErrorCode::BadKeywordValue, optionsAt);
    }
    if (auto failure = readOptions(options, catalog)) {
        return inChild(std::move(*failure), optionsAt);
    }
    if (auto failure = readReferences(options, catalog)) {
        return inChild(std::move(*failure), optionsAt);
    }
    if (auto failure = readPages(document, catalog)) {
        return std::move(*failure);
    }
    return catalog;
}

} // namespace hyprconfig::core::schema
