#pragma once

#include "core/issue.h"
#include "core/json.h"
#include "core/scalarcheck.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <variant>
#include <vector>

// Reading a schema node that describes a scalar value (docs/contracts/schema-format.md §5.1 to
// §5.4, §5.7 and §5.8): `type` boolean, integer, number or string, or `x-anyType`.
//
// The format is closed (§13, rule 1): a keyword the contract does not list, a keyword on a type
// it does not apply to (`minLength` on an `integer`), or a keyword value of the wrong kind makes
// the node invalid, and with it the whole file. Nothing is skipped or guessed.
//
// Lists, groups and maps are read by parseValueSchema() (core/valueschema.h), which calls this
// parser for every scalar node. Titles, descriptions, labels and `$comment` are checked against the
// text rules of §10 here (core/schematext.h). Not here: `$ref` (core/valueschema.h), and the
// keywords of §4 that only an option's root may have (read by the catalog).
namespace hyprconfig::core::schema {

enum class ScalarType : std::uint8_t
{
    Boolean,
    Integer,
    Number,
    String,
};

// The closed list of `x-anyType` names (§5.8).
enum class AnyTypeName : std::uint8_t
{
    Boolean,
    Integer,
    Number,
    String,
    ArrayOfString,
};

// The closed list of `x-unit` values (§5.7).
enum class Unit : std::uint8_t
{
    Px,
    Pt,
    Ms,
    S,
    Min,
    Percent,
    Degrees,
    Hz,
};

// §5.7 and §13: the largest `maxItems`.
inline constexpr std::size_t kMaxItemsLimit = 1000;

// §13: the most values an `enum` may have.
inline constexpr std::size_t kMaxEnumValues = 256;

// A scalar schema node, read and checked. Made only by parseScalarSchema().
struct ScalarSchema
{
    // Exactly one of these is set: `type`, or the `x-anyType` names in the order the schema lists
    // them (the first one is the type of a new value, §5.8).
    std::optional<ScalarType> type;
    std::vector<AnyTypeName> anyTypes;

    NumberRules number; // bounds, for integer and number values; `integer` is set for type integer
                        // (with x-anyType, the type a value picks decides, §5.8)
    StringRules string; // lengths, `format` and `x-alpha`, for strings and array-of-string items
    std::size_t minItems = 0; // array-of-string only
    std::size_t maxItems = 0; // array-of-string only; required there
    bool ordered = false;     // `x-ordered`, array-of-string only

    std::vector<json::Value> enumValues;       // empty when there is no `enum`
    std::vector<std::string> enumLabels;       // `x-enumLabels`, same length as enumValues
    std::vector<std::string> enumDescriptions; // `x-enumDescriptions`: empty, or the same length
    bool enumCaseInsensitive = false;

    std::optional<Unit> unit;   // `x-unit`
    std::optional<double> step; // `x-step`, always positive
    bool executes = false;      // `x-executes`

    std::string title;       // empty when absent
    std::string description; // empty when absent
    std::string comment;     // `$comment`, empty when absent; never shown (§5.1)
    bool deprecated = false;
    bool readOnly = false;
    std::optional<json::Value> defaultValue; // valid against this node whenever it is set
};

// Whether `x-anyType` lists `array-of-string`, so a value may be a list of strings.
[[nodiscard]] bool listsArrayOfString(const ScalarSchema &schema);

// The value that a new part starts with when an `x-anyType` has no default, of the first type it
// lists: `false`, an empty text or list, or for a number zero or the bound closest to it
// (ui-bridge §7, newValue()). Nothing for a node with a `type`.
[[nodiscard]] std::optional<json::Value> startingValue(const ScalarSchema &schema);

// Why a node is invalid. Errors never carry text from the file; `member` says where.
enum class SchemaErrorCode : std::uint8_t
{
    NotAnObject,         // the node is not a JSON object
    UnknownKeyword,      // a keyword the contract does not list (here)
    NotForThisType,      // a listed keyword on a type it does not apply to
    WrongKeywordType,    // a keyword whose value has the wrong JSON type
    BadKeywordValue,     // a keyword value outside what the contract allows (a negative length,
                         // an unknown format or unit, maxLength above 4096, …)
    ConflictingKeywords, // two keywords that exclude each other (`minimum` and
                         // `exclusiveMinimum`, …), or two of an `xkb-` format together (§5.3)
    MissingKeyword,      // a required keyword is absent (`type`, `maxItems`, and at an option's
                         // root `title` and `default`), or `xkb-variants` without `xkb-layouts`
    NoValidValue,        // the bounds, lengths or item counts leave no valid value
    BadEnumValue,        // an `enum` value of the wrong type, invalid against the node, or equal
                         // to another one (also after case folding with x-enumCaseInsensitive)
    LengthMismatch,      // `x-enumLabels` or `x-enumDescriptions` not as long as `enum`
    BadDefault,          // `default` is not valid against the node
    TooDeep,             // lists, groups and maps nested more than kMaxNesting levels (§5.5)
    BadReference,        // a `$ref` that is not `#/$defs/<id>`, or names no `$defs` entry
    NestedReference,     // a `$ref` inside a `$defs` entry (§5.6: no chains)
    BadText,             // a title, description, label or `$comment` that breaks the text rules
                         // of §10 (core/schematext.h)
    NotSupportedYet,     // `$ref`, or `type` array or object, given to parseScalarSchema()
                         // instead of parseValueSchema()

    // Only from parseCatalog() (core/schemacatalog.h).
    UnsupportedFormat,  // `hyprconfigSchema` is not the format version this core reads; also
                        // `hyprconfigTranslation`, from parseTranslation()
    UnknownOption,      // a section, a condition or a replacement names no option of the file
    Repeated,           // a repeated page or section id, scope or `in` value, or an option that is
                        // already in a section
    NotInASection,      // an option that no section lists
    BadConditionOption, // a condition on an option that does not hold a single value of a known
                        // type, or whose default the target works out; or, for a field of a group,
                        // on something other than an earlier field with such a value
    BadConditionValue,  // a condition with a value of another type, or not in the option's `enum`
    ConditionCycle,     // conditions that depend on each other
    MisplacedCommand,   // `format: command` where §5.3 does not allow it, or with a command in the
                        // schema itself

    // Only from parseBindings() (core/schemabindings.h), and those about names and locations from
    // parseMigrations() too.
    MissingBinding,     // an option without a binding
    WrongScopes,        // a binding whose entries are not exactly the option's scopes
    UnknownLocation,    // a location the target's module does not define
    WrongLocationScope, // a location of the other scope, or a rename between the two; or, for an
                        // option with `x-tryFirst` or a command, a location that does not join
    NotALuaName,        // a path segment, or a field name inside the option's value, that cannot be
                        // a bare key in a `lua` location
    OverlappingPaths,   // a path that meets another one with the same path root (§9.2)

    // Only from parseMigrations() (core/schemamigrations.h); the first one from the loader too.
    ChangesCommand,   // a migration other than a `remove` where a command is stored (§11.3)
    MonitorsInKeys,   // a migration in a location that keeps its monitors in keys (§11.3)
    NoOptionThere,    // a migration that converts a value for a key where no option of the file is
                      // stored (§11.3)
    BadRenamedValues, // renamed values where no option with a list of texts is stored, that use a
                      // value both as an old and as a new one, or with a new value the option
                      // cannot have

    // Only from the loader (core/schemaloader.h).
    WrongTarget,         // `target` is not the name of the folder the file is in
    OverlappingVersions, // `versions` that overlap those of another file of the target

    // Only from parseTranslation() (core/schematranslation.h).
    WrongLocale, // `locale` is not the name of the file
};

inline constexpr std::size_t kNoMember = static_cast<std::size_t>(-1);

struct SchemaError
{
    SchemaErrorCode code = SchemaErrorCode::NotAnObject;
    // The index, in node.members(), of the member the error is about; kNoMember when it is about
    // the node as a whole (a missing keyword, bounds that leave no value).
    std::size_t member = kNoMember;
    // For BadDefault and BadEnumValue: what the value check said, when it said something.
    // BadDefault without it means the default sets, somewhere in it, a field that the group there
    // does not list.
    std::optional<IssueCode> valueIssue = std::nullopt;
    // Where the node that holds `member` is, from the node given to the parser: one index per step,
    // into the members() of the object, or the items() of the array, reached so far (in an array,
    // `member` is an item too: a bad label in `x-enumLabels`). Empty when the error is in the given
    // node itself. For example {items_index} for an error in a list's `items`, and
    // {properties_index, property_index} for one in a group's field.
    std::vector<std::size_t> path;
};

struct NodeContext
{
    // The node is the root of an option definition (§4): `title` and `default` are required,
    // and the root-only keywords of §4 (`x-scopes`, `x-apply`, `x-when`, …) are left for the
    // catalog to read and check. Anywhere else those keywords are unknown.
    bool optionRoot = false;
    // The node is a field of a group, which reads the field's own `x-when` (§5.5).
    bool field = false;
};

[[nodiscard]] std::variant<ScalarSchema, SchemaError> parseScalarSchema(const json::Value &node,
                                                                        NodeContext context);

// Checks a value against a scalar node (§5.2 to §5.4, §5.8). Returns the first problem as an
// IssueCode, or nothing when the value is valid:
// - WrongType when the value's JSON type fits neither `type` nor any `x-anyType` name, and for an
//   array-of-string item that is not a string;
// - then the checks of checkString() or checkNumber();
// - TooFewItems, TooManyItems for an array-of-string;
// - NotAllowed when the node has an `enum` and the value is not one of its values.
[[nodiscard]] std::optional<IssueCode> checkValue(const ScalarSchema &schema,
                                                  const json::Value &value);

} // namespace hyprconfig::core::schema
