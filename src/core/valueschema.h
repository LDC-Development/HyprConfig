#pragma once

#include "core/json.h"
#include "core/scalarcheck.h"
#include "core/scalarschema.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

// Reading a value schema node of any kind (docs/contracts/schema-format.md §5.5): a scalar, read by
// parseScalarSchema(), or a list, a group or a map, whose child nodes are read the same way.
//
// The format is closed (§13, rule 1), as for scalars. Where the contract does not say, this parser
// refuses rather than guesses: a `required` or `x-order` name that is not a property, a repeated
// one, an `x-order` that leaves a property out (also with one property), `uniqueItems` on a list
// whose items are not scalars, `minProperties` or `maxProperties` on a group, an empty
// `properties`, and a group `default` that sets a field the group does not list.
//
// What `x-when` on a field and `x-uniqueBy` mean for a value is in core/groupfields.h.
//
// `$ref` (§5.6) points into the file's `$defs`, read once by parseDefinitions() and shared by every
// node that points to it. Next to `$ref` only the annotations are allowed (and, at an option's
// root, the keywords of §4); a definition never holds a `$ref`; levels of nesting are counted after
// the `$ref` is resolved.
//
// Not here: the rule that property names are also Lua names when an option has a `lua` binding
// (§5.5, core/schemabindings.h); the keywords of §4 (core/schemacatalog.h).
namespace hyprconfig::core::schema {

// §5.5: lists, groups and maps nest at most this many levels. An `x-anyType` that lists
// `array-of-string` counts as a list.
inline constexpr std::size_t kMaxNesting = 3;

// §5.5 and §13: the largest `maxProperties`.
inline constexpr std::size_t kMaxEntriesLimit = 1000;

// §5.5: the most fields that `x-uniqueBy` names.
inline constexpr std::size_t kMaxUniqueBy = 4;

struct ValueSchema;

// `x-when` on a field of a group (§5.5): the field only counts for some values of another one.
struct FieldCondition
{
    std::size_t field = 0; // index in ValueSchema::fields, of one that comes earlier
    std::vector<json::Value> values;
    bool isIn = true; // the other field has one of `values`, or, when this is false, none of them
};

// A field of a group.
struct Field
{
    std::string name;
    bool required = false;                             // listed in the group's `required`
    std::unique_ptr<ValueSchema> schema;               // never null
    std::optional<FieldCondition> when = std::nullopt; // never set for a required field
};

// A value schema node, read and checked. Made only by parseValueSchema().
struct ValueSchema
{
    enum class Kind : std::uint8_t
    {
        Scalar, // `type` boolean, integer, number or string, or `x-anyType`
        List,   // `type` array
        Group,  // `type` object with `properties`
        Map,    // `type` object with `additionalProperties`
        Ref,    // `$ref`: the shape is `*definition`; resolved() returns it
    };

    Kind kind = Kind::Scalar;

    // Kind::Scalar: the whole node, its annotations included.
    ScalarSchema scalar;

    // The annotations of a list, group, map or `$ref`. A scalar keeps its own in `scalar`. For a
    // `$ref` they are only those set next to it: the definition keeps its own.
    std::string title;
    std::string description;
    std::string comment; // `$comment`; never shown (§5.1)
    bool deprecated = false;
    bool readOnly = false;
    std::optional<json::Value> defaultValue; // valid against this node whenever it is set

    // Kind::List.
    std::unique_ptr<ValueSchema> items; // never null for a list
    std::size_t minItems = 0;
    std::size_t maxItems = 0; // required, at most kMaxItemsLimit
    bool uniqueItems = false; // lists of scalars only
    bool ordered = false;     // `x-ordered`
    std::string itemKey;      // `x-itemKey`, lists of groups only; empty when absent
    // `x-uniqueBy`, lists of groups only: names of fields that each hold a single value.
    std::vector<std::string> uniqueBy;
    bool executes = false; // `x-executes`, lists of strings only

    // Kind::Group: the fields in `x-order`, and their indexes in `fields` sorted by name, for
    // lookups by name.
    std::vector<Field> fields;
    std::vector<std::size_t> fieldsByName;
    std::size_t requiredFields = 0; // how many fields are required

    // The field of a group called `name`, or null. Always null for any other kind; for a `$ref`,
    // ask resolved(node). O(log n).
    [[nodiscard]] const Field *findField(std::string_view name) const;

    // Kind::Map.
    std::unique_ptr<ValueSchema> entries; // `additionalProperties`; never null for a map
    StringRules keys;                     // `propertyNames`; the format is Identifier unless set
    std::size_t minEntries = 0;           // `minProperties`
    std::size_t maxEntries = 0;           // `maxProperties`: required, at most kMaxEntriesLimit

    // Kind::Ref: the `$defs` name, and the definition, which holds the shape: `executes`, the
    // bounds, the fields and so on are only on resolved(node). In particular, whether a field is a
    // command (§13, rule 4) must be read from resolved(node), never from a `$ref` node itself,
    // whose `readOnly` is only what was set next to `$ref`. The definition is shared with the
    // Definitions it came from and with every other `$ref` to it. Never null for a `$ref`; never
    // itself a `$ref`.
    std::string ref;
    std::shared_ptr<const ValueSchema> definition;
};

// The node itself, or for a `$ref` the definition it points to.
[[nodiscard]] const ValueSchema &resolved(const ValueSchema &schema);
const ValueSchema &resolved(const ValueSchema &&schema) = delete; // would dangle

// §5.3: the `xkb-` formats belong together, so nodes that are together, the fields of a group or
// the options of a section, have each of them at most once, and the variants only with the layouts.
struct WrongXkbFormat
{
    std::size_t node = 0; // index in the nodes
    // ConflictingKeywords for the second one of a format, MissingKeyword for the variants alone.
    SchemaErrorCode code = SchemaErrorCode::ConflictingKeywords;
};

// The first that breaks it, or nothing.
[[nodiscard]] std::optional<WrongXkbFormat>
checkXkbFormats(std::span<const ValueSchema *const> nodes);

// What a node of any kind says about itself (§5.1). For a `$ref`, a text or a default written next
// to it takes the place of the definition's. A flag counts from both, so neither one can unlock a
// value that the other locks.
struct Annotations
{
    std::string_view title;                    // empty when absent
    std::string_view description;              // empty when absent
    const json::Value *defaultValue = nullptr; // null when absent; never null at an option's root
    bool deprecated = false;
    bool readOnly = false;
};

// The annotations of `schema`, which they point into.
[[nodiscard]] Annotations annotations(const ValueSchema &schema);
Annotations annotations(const ValueSchema &&schema) = delete; // would dangle

// A `$defs` entry, read and checked.
struct Definition
{
    std::string name;
    std::shared_ptr<const ValueSchema> schema; // never null, never a `$ref`
    std::size_t levels = 0; // lists, groups and maps nested in it, itself included (§5.5)
};

// The file's `$defs`, in file order, with an index by name. Made only by parseDefinitions().
struct Definitions
{
    std::vector<Definition> entries;
    std::vector<std::size_t> byName; // indexes into `entries`, sorted by name

    // The entry called `name`, or null.
    [[nodiscard]] const Definition *find(std::string_view name) const;
};

// Reads the value of the top-level `$defs` keyword: an object whose keys are ids (§3) and whose
// values are value schemas without `$ref` anywhere inside them. An error says where it is in
// SchemaError::path, from the `$defs` object: {entry index, ...}; an error about an entry's name
// has an empty path and the entry's index as `member`.
[[nodiscard]] std::variant<Definitions, SchemaError> parseDefinitions(const json::Value &defs);

// Reads a node and every node below it. A `$ref` must name an entry of `definitions`. An error in a
// child node says where it is in SchemaError::path.
[[nodiscard]] std::variant<ValueSchema, SchemaError>
parseValueSchema(const json::Value &node, NodeContext context, const Definitions &definitions);

// The same for a file without `$defs`: every `$ref` is BadReference.
[[nodiscard]] std::variant<ValueSchema, SchemaError> parseValueSchema(const json::Value &node,
                                                                      NodeContext context);

} // namespace hyprconfig::core::schema
