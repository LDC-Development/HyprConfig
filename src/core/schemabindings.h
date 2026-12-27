#pragma once

#include "core/json.h"
#include "core/scalarschema.h"
#include "core/schemacatalog.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

// Reading where the options of a schema file are stored (docs/contracts/schema-format.md §9): the
// `bindings` of its `storage`.
//
// A schema never holds a file path (§13, rule 3). It names locations, which the target's module
// defines in C++, and gives the keys that lead to the option inside one. Those keys end up in the
// user's files, in a `lua` location as bare Lua keys, so this is a security boundary (§13, rule 5).
//
// This is one step of the loader (core/schemaloader.h), not a way to load a file. Not here:
// `migrations`, of which only the JSON type is checked (core/schemamigrations.h).
namespace hyprconfig::core::schema {

// The segment of a path that stands for the name of a monitor (§9.2).
inline constexpr std::string_view kMonitorPlaceholder = "{monitor}";

// The most segments a path has (§9.2). Lua refuses a file whose tables nest almost 200 deep.
inline constexpr std::size_t kMaxPathSegments = 16;

// The format of a location's file (§9.1).
enum class FileFormat : std::uint8_t
{
    Json,
    Toml,
    Lua,
};

// Where a value applies (§7).
enum class Scope : std::uint8_t
{
    Global,
    Monitor,
};

// How a location of the monitor scope keeps the monitors apart (§9.1).
enum class MonitorsIn : std::uint8_t
{
    Files, // each has a file, or a part of one, that the module picks by the monitor's name
    Keys,  // all are in one tree of keys, and the path has kMonitorPlaceholder
};

// A place the target's module knows how to read and write (§9.1).
struct Location
{
    std::string id;
    FileFormat format = FileFormat::Json;
    Scope scope = Scope::Global;
    std::string pathRoot; // an id shared by the locations whose paths start at the same point of
                          // the same file; its own id when there is no other
    std::optional<MonitorsIn> monitorsIn = std::nullopt; // set exactly for the monitor scope
    // What is there comes on top of what the user's own files have, and never in its place. Only
    // for the global scope, in a file that HyprConfig owns.
    bool joins = false;
};

// The locations of one module. Made only by makeLocations().
class Locations
{
  public:
    [[nodiscard]] std::span<const Location> all() const { return m_all; }

    // The index in all() of the location called `id`.
    [[nodiscard]] std::optional<std::size_t> find(std::string_view id) const;

  private:
    friend std::optional<Locations> makeLocations(std::vector<Location> locations);
    explicit Locations(std::vector<Location> locations) : m_all(std::move(locations)) {}

    std::vector<Location> m_all;
};

// Checks what §9.1 asks of a module's locations: ids and path roots with the syntax of §3, no
// repeated id, one format for the locations that share a path root, `monitorsIn` for the monitor
// scope only and `joins` for the global one only. Returns nothing when one of these does not hold,
// which is a mistake in the module. Whether locations of the same file have the right path roots is
// up to the module.
[[nodiscard]] std::optional<Locations> makeLocations(std::vector<Location> locations);

// Where an option is stored for one scope.
struct Place
{
    std::size_t location = 0; // index in Locations::all()
    bool joins = false;       // that of the location

    // The keys that lead to the value, 1 to kMaxPathSegments. All but the one at `monitorAt` pass
    // isPathSegment(), and in a `lua` location isLuaPathSegment().
    std::vector<std::string> path;

    // The index in `path` of kMonitorPlaceholder. In a binding it is set exactly when the location
    // keeps its monitors in keys, so no two monitors share a key. Before the path is used, that
    // segment is replaced by a monitor name that passes isMonitorName(). In Lua the name is written
    // as an escaped string key, never as a bare one (§9.2).
    std::optional<std::size_t> monitorAt;
};

// `colorEncoding` (§9.3): how the target stores the colors in the option's value.
enum class ColorEncoding : std::uint8_t
{
    HexRgba,  // #RRGGBBAA
    HexArgb,  // #AARRGGBB
    HexRgb,   // #RRGGBB; no color of the option has alpha
    HyprRgba, // rgba(RRGGBBAA)
};

struct Binding
{
    // Each is set exactly when the option has that scope. When one of them is in a `lua` location,
    // the name of every field inside the option's value, at any depth, passes isLuaPathSegment()
    // (§5.5).
    std::optional<Place> global;
    std::optional<Place> monitor;

    ColorEncoding colors = ColorEncoding::HexRgba;
};

// Reads the binding of every option, in the order of Catalog::options. No two paths overlap (§9.2),
// so writing one option never changes another.
//
// `document` is the one `catalog` was read from, and `locations` are those of the target's module.
// The error is the first problem found, and says where it is as in parseCatalog(). For two paths
// that overlap, it is at the one whose option comes later in `bindings`.
[[nodiscard]] std::variant<std::vector<Binding>, SchemaError>
parseBindings(const json::Value &document, const Catalog &catalog, const Locations &locations);

} // namespace hyprconfig::core::schema
