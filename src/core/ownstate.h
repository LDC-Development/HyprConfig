#pragma once

#include "core/json.h"
#include "core/luawriter.h"
#include "core/schemabindings.h"
#include "core/schemaloader.h"
#include "core/schemasyntax.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

// What HyprConfig remembers of a file that only it writes, such as `hyprconfig.lua`
// (docs/contracts/module-interface.md §4). It never reads the values back from that file: they are
// in a small JSON file among the app's own state, and the file is made again from them.
//
//   { "format": 1, "sha256": "…", "values": { "general": { "gaps_in": 5 } } }
//
// `values` has the shape of a target's own JSON file, with the paths of the schema. So the same
// code reads and changes both (core/targetfile.h, core/targetedit.h), and a value that the
// installed version does not know stays there like any unknown key.
namespace hyprconfig::core {

struct OwnState
{
    std::string textHash; // textHashOf() the file, as the app last wrote it
    json::Value values;   // always an object
};

enum class OwnStateProblem : std::uint8_t
{
    Missing,    // there is no state
    Unreadable, // there is one, but nothing can be read from it
};

// The SHA-256 of a text, as 64 lowercase hex digits.
[[nodiscard]] std::string textHashOf(std::string_view text);

[[nodiscard]] std::variant<OwnState, OwnStateProblem>
readOwnState(const std::filesystem::path &path);

// The bytes of the state of a file with this text, made from these values. Nothing when
// readOwnState() could not read them back.
[[nodiscard]] std::optional<std::string> ownStateBytes(std::string_view text,
                                                       const json::Value &values);

struct RenderedValues
{
    std::vector<StoredValue> values;
    std::vector<std::size_t> options; // the option of each of them, in Catalog::options
};

// The values that Module::render() gets for the file of the locations whose path root is
// `pathRoot`, and of `monitor`, as in readValues(). Their colors are in the target's encoding. In a
// location that joins, they have exactly the fields that count (schema::withCountingFields()).
//
// The state is a file like any other, so nothing in it is trusted. Left out, and only kept in the
// state:
// - an option that `version` does not have;
// - a value that is not valid as a whole, or that has a field the schema does not list: it could be
//   a command (docs/contracts/schema-format.md §12, rule 1);
// - a value that holds a command: the app never writes one (§13, rule 4).
[[nodiscard]] RenderedValues valuesToRender(const schema::SchemaFile &schema,
                                            const schema::Locations &locations,
                                            schema::Version version, std::string_view pathRoot,
                                            const json::Value &values, std::string_view monitor);

// Whether valuesToRender() takes this value of an option that the version has.
[[nodiscard]] bool isRendered(const schema::ValueSchema &schema, const json::Value &value);

} // namespace hyprconfig::core
