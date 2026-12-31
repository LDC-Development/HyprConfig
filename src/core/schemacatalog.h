#pragma once

#include "core/json.h"
#include "core/scalarschema.h"
#include "core/schemasyntax.h"
#include "core/valueschema.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

// Reading the catalog of a schema file (docs/contracts/schema-format.md §2, §4, §6, §8, §10, §11.1
// and §11.2): the target and its versions, every option with its keywords and condition, and the
// pages and sections that lay the options out.
//
// The format is closed (§13, rule 1): one unknown field, or one option that breaks a rule, makes
// the whole file invalid.
//
// This is one step of the loader (core/schemaloader.h), not a way to load a file. Not here:
// `storage`, of which only the presence is checked (core/schemabindings.h and
// core/schemamigrations.h), and the rules about the file itself, such as the target being the name
// of its folder (the loader).
namespace hyprconfig::core::schema {

// §2: the format version this core reads.
inline constexpr int kFormatVersion = 1;

// §13: the limits of the catalog.
inline constexpr std::size_t kMaxOptions = 5000;
inline constexpr std::size_t kMaxConditionLevels = 3; // a lone leaf is 1 level

// `x-when` (§8): when the option it is on has an effect. A leaf compares the effective value of
// another option of the file; All and Any combine other conditions.
struct Condition
{
    enum class Kind : std::uint8_t
    {
        Equals,    // the option's value is values[0]
        NotEquals, // the option's value is not values[0]
        In,        // the option's value is one of `values`
        All,       // every one of `children` holds
        Any,       // at least one of `children` holds
    };

    Kind kind = Kind::Equals;

    // A leaf. The option holds a single boolean, number or string, and does not use
    // `x-defaultFromTarget`. Every value has its type and, when it has an `enum`, is in it.
    std::size_t option = 0; // index in Catalog::options
    std::vector<json::Value> values;

    // All and Any; at least one.
    std::vector<Condition> children;
};

// `x-apply` (§8): how a change takes effect.
enum class ApplyMode : std::uint8_t
{
    Live,
    Reload,
    Restart,
};

// `x-deprecation` (§8).
struct Deprecation
{
    std::string message;                    // empty when absent
    std::optional<std::size_t> replacement; // index in Catalog::options
};

// An option of the catalog (§4).
struct Option
{
    std::string id;
    ValueSchema value; // its `title` and `default` are always set; they are in `value.scalar` for a
                       // scalar

    // `x-scopes` (§7): at least one is true.
    bool global = true;
    bool monitor = false;

    ApplyMode apply = ApplyMode::Live;
    bool tryFirst = false; // `x-tryFirst`, only with the global scope: a change is tried before it
                           // is saved (§8)
    std::optional<Condition> when;
    std::string whenHint; // `x-whenHint`; empty when absent, as it is without `when`
    std::vector<std::string> searchWords; // `x-keywords`
    bool advanced = false;
    bool sensitive = false;         // never in logs, diagnostics or exports (§8)
    bool defaultFromTarget = false; // the `default` is only an example (§8)
    std::optional<Version> since;   // the first version that has the option
    std::optional<Version> until;   // the first version that no longer has it
    std::optional<Deprecation> deprecation;
};

struct Section
{
    std::string id;
    std::string title;                // empty when absent
    std::string description;          // empty when absent
    std::vector<std::size_t> options; // indexes in Catalog::options, in display order
};

struct Page
{
    std::string id;
    std::string title;
    std::string description; // empty when absent
    std::string icon;        // a name of the UI's own set (§6), empty when absent
    std::vector<Section> sections;
};

// Made only by parseCatalog(). Every option is in exactly one section, and no option depends on
// itself through conditions.
struct Catalog
{
    std::string target;
    std::string title;
    VersionRange versions;
    Definitions definitions;
    std::vector<Option> options;   // in file order
    std::vector<std::size_t> byId; // indexes into `options`, sorted by id
    std::vector<Page> pages;

    // The option called `id`, or null. O(log n).
    [[nodiscard]] const Option *find(std::string_view id) const;
};

// Reads the catalog of a schema document. The error is the first problem found. Its `path` leads
// from the document's root to the object or array that holds the member at fault; a step through
// an array is the item's index. A condition that is part of a cycle, or depends on one, is reported
// at the first such option in the file.
[[nodiscard]] std::variant<Catalog, SchemaError> parseCatalog(const json::Value &document);

} // namespace hyprconfig::core::schema
