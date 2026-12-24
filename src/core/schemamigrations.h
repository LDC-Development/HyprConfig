#pragma once

#include "core/json.h"
#include "core/scalarschema.h"
#include "core/schemabindings.h"
#include "core/schemacatalog.h"
#include "core/schemasyntax.h"

#include <cstdint>
#include <optional>
#include <string>
#include <variant>
#include <vector>

// Reading the migrations of a schema file (docs/contracts/schema-format.md §11.3): how the keys the
// target stores changed from one version to another.
//
// Only reading. Finding the migrations that apply to the user's files, and applying them once the
// user confirms, comes with the writers.
namespace hyprconfig::core::schema {

// How a value changes on the way: the closed list of §11.3.
enum class Converter : std::uint8_t
{
    BoolToInt,  // false to 0, true to 1
    IntToBool,  // 0 to false, anything else to true
    WrapInList, // a scalar x to [x]
    Scale,      // a number times `factor`; only in a rename
};

struct Conversion
{
    Converter converter = Converter::BoolToInt;
    double factor = 1; // only for Scale; finite
};

// An entry of `values`.
struct RenamedValue
{
    std::string from;
    std::string to; // a valid string value (§5.2)
};

struct Migration
{
    enum class Op : std::uint8_t
    {
        Rename,      // moves the value at `from` to `to`, converting it when there is a conversion
        Remove,      // `from` is a key the target no longer reads
        Retype,      // converts the value at `from` in place
        RenameValue, // replaces the value at `from` when it is one of `values`
    };

    std::string id; // unique in the file
    Version in;     // the first target version that reads the new form
    Op op = Op::Rename;
    std::string note; // empty when absent

    // Neither path has kMonitorPlaceholder, and neither location keeps its monitors in keys.
    Place from; // `from` of a Rename, `at` of the others

    // Set exactly for a Rename. Its location has the same scope as that of `from`, and the two do
    // not overlap, so after a run nothing is left at `from`.
    std::optional<Place> to;

    // Always set for a Retype, and never for a Remove or a RenameValue. An option of the same file
    // is stored where the converted value goes.
    std::optional<Conversion> conversion;

    // For a RenameValue. An option of the same file is stored at `from`, and each `to` is in its
    // `enum`. No value is both an old and a new one, so running it twice changes nothing.
    std::vector<RenamedValue> values;
};

// Reads the migrations in file order. The order they run in is by `in`, then this one.
//
// They leave the commands of this file alone (§13, rule 4): when a path of a migration overlaps the
// path of an option with `x-executes` anywhere in its value, the migration is a Remove. The
// commands of the target's other files are up to loadSchemas() (core/schemaloader.h).
//
// `document`, `catalog` and `locations` are those given to parseBindings(), and `bindings` is what
// it returned. The error is the first problem found, and says where it is as in parseCatalog().
[[nodiscard]] std::variant<std::vector<Migration>, SchemaError>
parseMigrations(const json::Value &document, const Catalog &catalog,
                const std::vector<Binding> &bindings, const Locations &locations);

} // namespace hyprconfig::core::schema
