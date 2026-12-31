#pragma once

#include "core/json.h"
#include "core/scalarschema.h"
#include "core/schemasyntax.h"
#include "core/schematext.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// Internal to the schema readers (scalarschema.cpp, valueschema.cpp, schemacatalog.cpp and the
// readers of `storage` and of translations): the closed list of keywords
// (docs/contracts/schema-format.md §5.1, §5.5, §5.7, §5.8) and small helpers that read a keyword's
// value or check the fields of an object. Not part of the core's interface. The node readers share
// this one list, so a keyword is known to all node kinds or to none.
namespace hyprconfig::core::schema::detail {

// Every keyword a value schema node may have, of any kind, so that a keyword on the wrong kind is
// reported as NotForThisType rather than UnknownKeyword.
enum class Keyword : std::uint8_t
{
    Type,
    AnyType,
    Ref,
    Enum,
    Minimum,
    Maximum,
    ExclusiveMinimum,
    ExclusiveMaximum,
    MinLength,
    MaxLength,
    Format,
    MinItems,
    MaxItems,
    Ordered,
    Title,
    Description,
    Default,
    Deprecated,
    ReadOnly,
    Comment,
    Unit,
    Step,
    Alpha,
    EnumLabels,
    EnumDescriptions,
    EnumCaseInsensitive,
    Executes,
    // Composite keywords (§5.1, §5.5): never valid on a scalar node.
    Items,
    UniqueItems,
    Properties,
    Required,
    AdditionalProperties,
    PropertyNames,
    MinProperties,
    MaxProperties,
    Order,
    ItemKey,
    UniqueBy,
};

inline constexpr std::size_t kKeywordCount = static_cast<std::size_t>(Keyword::UniqueBy) + 1;

using KeywordEntry = std::pair<std::string_view, Keyword>;

inline constexpr auto kKeywords = std::to_array<KeywordEntry>({
    {"type", Keyword::Type},
    {"x-anyType", Keyword::AnyType},
    {"$ref", Keyword::Ref},
    {"enum", Keyword::Enum},
    {"minimum", Keyword::Minimum},
    {"maximum", Keyword::Maximum},
    {"exclusiveMinimum", Keyword::ExclusiveMinimum},
    {"exclusiveMaximum", Keyword::ExclusiveMaximum},
    {"minLength", Keyword::MinLength},
    {"maxLength", Keyword::MaxLength},
    {"format", Keyword::Format},
    {"minItems", Keyword::MinItems},
    {"maxItems", Keyword::MaxItems},
    {"x-ordered", Keyword::Ordered},
    {"title", Keyword::Title},
    {"description", Keyword::Description},
    {"default", Keyword::Default},
    {"deprecated", Keyword::Deprecated},
    {"readOnly", Keyword::ReadOnly},
    {"$comment", Keyword::Comment},
    {"x-unit", Keyword::Unit},
    {"x-step", Keyword::Step},
    {"x-alpha", Keyword::Alpha},
    {"x-enumLabels", Keyword::EnumLabels},
    {"x-enumDescriptions", Keyword::EnumDescriptions},
    {"x-enumCaseInsensitive", Keyword::EnumCaseInsensitive},
    {"x-executes", Keyword::Executes},
    {"items", Keyword::Items},
    {"uniqueItems", Keyword::UniqueItems},
    {"properties", Keyword::Properties},
    {"required", Keyword::Required},
    {"additionalProperties", Keyword::AdditionalProperties},
    {"propertyNames", Keyword::PropertyNames},
    {"minProperties", Keyword::MinProperties},
    {"maxProperties", Keyword::MaxProperties},
    {"x-order", Keyword::Order},
    {"x-itemKey", Keyword::ItemKey},
    {"x-uniqueBy", Keyword::UniqueBy},
});

// §5.5: also a keyword of a field of a group. The reader of the group reads it.
inline constexpr std::string_view kFieldCondition = "x-when";

// §4: the keywords only an option's root may have. The catalog reads them.
inline constexpr auto kRootOnlyKeywords = std::to_array<std::string_view>({
    "x-scopes",
    "x-apply",
    "x-tryFirst",
    "x-when",
    "x-whenHint",
    "x-keywords",
    "x-advanced",
    "x-sensitive",
    "x-defaultFromTarget",
    "x-since",
    "x-until",
    "x-deprecation",
});

template <typename Entries, typename Value>
std::optional<Value> lookUp(const Entries &entries, std::string_view name)
{
    for (const auto &[entryName, entryValue] : entries) {
        if (entryName == name) {
            return entryValue;
        }
    }
    return std::nullopt;
}

// Where each keyword is in the node: an index into node.members(), or kNoMember.
class Members
{
  public:
    explicit Members(const json::Value &node) : m_node(node) { m_index.fill(kNoMember); }

    void set(Keyword keyword, std::size_t index) { m_index.at(slot(keyword)) = index; }
    [[nodiscard]] bool has(Keyword keyword) const { return index(keyword) != kNoMember; }
    [[nodiscard]] std::size_t index(Keyword keyword) const { return m_index.at(slot(keyword)); }
    [[nodiscard]] const json::Value *value(Keyword keyword) const
    {
        return has(keyword) ? &m_node.members()[index(keyword)].value : nullptr;
    }

  private:
    static std::size_t slot(Keyword keyword) { return static_cast<std::size_t>(keyword); }

    const json::Value &m_node;
    std::array<std::size_t, kKeywordCount> m_index{};
};

[[nodiscard]] SchemaError error(SchemaErrorCode code, std::size_t member = kNoMember,
                                std::optional<IssueCode> valueIssue = std::nullopt);

// The error of a child node as its parent reports it: the child is member `step` of the parent, or
// item `step` when the parent is an array.
[[nodiscard]] SchemaError inChild(SchemaError failure, std::size_t step);

// The index in node.members() of the member called `key`, or kNoMember.
[[nodiscard]] std::size_t memberIndex(const json::Value &node, std::string_view key);

[[nodiscard]] bool isNumber(const json::Value &value);

// A field of a closed object that is not a value schema node.
struct FieldRule
{
    std::string_view name;
    std::optional<json::Kind> kind = std::nullopt; // nothing: the reader of the field checks it
    bool required = false;
};

// Whether `node` is an object with only the listed fields, each of its kind, and all the required
// ones.
[[nodiscard]] std::optional<SchemaError> checkObject(const json::Value &node,
                                                     std::span<const FieldRule> rules);

// Read one field of such an object into `out`; `out` is left as it is when the field is absent.
// readText() and readName() take a field that checkObject() has found to be a string.
[[nodiscard]] std::optional<SchemaError> readText(const json::Value &object, std::string_view name,
                                                  TextKind kind, std::string &out);
[[nodiscard]] std::optional<SchemaError> readName(const json::Value &object, std::string_view name,
                                                  bool (*valid)(std::string_view),
                                                  std::string &out);
// Reads `words`, the member `at` of its object, as search words (§8): a list of texts.
[[nodiscard]] std::optional<SchemaError> readSearchWords(const json::Value &words, std::size_t at,
                                                         std::vector<std::string> &out);
[[nodiscard]] std::optional<SchemaError>
readVersion(const json::Value &object, std::string_view name, std::optional<Version> &out);

// Read a keyword's value into `out` when the node has the keyword; `out` is left as it is when it
// does not. A value of the wrong JSON type is WrongKeywordType.
[[nodiscard]] std::optional<SchemaError> readBoolean(const Members &members, Keyword keyword,
                                                     bool &out);
// A text (§10): a string that breaks the text rules is BadText.
[[nodiscard]] std::optional<SchemaError> readText(const Members &members, Keyword keyword,
                                                  TextKind kind, std::string &out);
// A non-negative whole number (a length or a count). As in JSON Schema, 3.0 counts as 3.
[[nodiscard]] std::optional<SchemaError> readCount(const Members &members, Keyword keyword,
                                                   std::optional<std::size_t> &out);

// Reads the value that a condition (§5.5, §8) compares with, or with `isList` the list of them,
// from the member `at` of `node`. Each one must have the type `type` and, when `allowed`, an
// `enum`, is not empty, be in it.
[[nodiscard]] std::optional<SchemaError> readComparedValues(const json::Value &node, std::size_t at,
                                                            bool isList, ScalarType type,
                                                            std::span<const json::Value> allowed,
                                                            std::vector<json::Value> &out);

// Finds every keyword of the node. A key that is no keyword is UnknownKeyword, except a root-only
// keyword at an option's root, which the catalog reads, and kFieldCondition on a field.
[[nodiscard]] std::optional<SchemaError> findKeywords(const json::Value &node, NodeContext context,
                                                      Members &members);

} // namespace hyprconfig::core::schema::detail
