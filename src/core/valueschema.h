#pragma once

#include "core/json.h"
#include "core/scalarcheck.h"
#include "core/scalarschema.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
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
// Not here yet: `$ref` and `$defs` (next PR); the rule that property names are also Lua names when
// an option has a `lua` binding (§5.5, read with the bindings); the keywords of §4 and the text
// rules of §10 (catalog).
namespace hyprconfig::core::schema {

// §5.5: lists, groups and maps nest at most this many levels. An `x-anyType` that lists
// `array-of-string` counts as a list.
inline constexpr std::size_t kMaxNesting = 3;

// §5.5 and §13: the largest `maxProperties`.
inline constexpr std::size_t kMaxEntriesLimit = 1000;

struct ValueSchema;

// A field of a group.
struct Field
{
    std::string name;
    bool required = false;               // listed in the group's `required`
    std::unique_ptr<ValueSchema> schema; // never null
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
    };

    Kind kind = Kind::Scalar;

    // Kind::Scalar: the whole node, its annotations included.
    ScalarSchema scalar;

    // The annotations of a list, group or map. A scalar keeps its own in `scalar`.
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
    bool executes = false;    // `x-executes`, lists of strings only

    // Kind::Group: the fields in `x-order`, and their indexes in `fields` sorted by name, for
    // lookups by name.
    std::vector<Field> fields;
    std::vector<std::size_t> fieldsByName;
    std::size_t requiredFields = 0; // how many fields are required

    // Kind::Map.
    std::unique_ptr<ValueSchema> entries; // `additionalProperties`; never null for a map
    StringRules keys;                     // `propertyNames`; the format is Identifier unless set
    std::size_t minEntries = 0;           // `minProperties`
    std::size_t maxEntries = 0;           // `maxProperties`: required, at most kMaxEntriesLimit
};

// Reads a node and every node below it. An error in a child node says where it is in
// SchemaError::path.
[[nodiscard]] std::variant<ValueSchema, SchemaError> parseValueSchema(const json::Value &node,
                                                                      NodeContext context);

} // namespace hyprconfig::core::schema
