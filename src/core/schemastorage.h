#pragma once

#include "core/json.h"
#include "core/scalarschema.h"
#include "core/schemabindings.h"
#include "core/schemacatalog.h"
#include "core/schemamigrations.h"
#include "core/valueschema.h"

#include <cstddef>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

// Internal to the readers of a schema file's `storage` (schemabindings.cpp and
// schemamigrations.cpp) and to the loader (schemaloader.cpp): what they share. Not part of the
// core's interface.
namespace hyprconfig::core::schema::detail {

// Paths with one path root, to find overlaps (docs/contracts/schema-format.md §9.2) without
// comparing every pair.
class PathTree
{
  public:
    // Whether `path` overlaps one of the paths: they are equal, one starts with the other, or one
    // has kMonitorPlaceholder where the other has a name, with equal segments before.
    [[nodiscard]] bool overlaps(const std::vector<std::string> &path) const;

    // Adds a path. It may overlap others, such as those of another schema file.
    void add(const std::vector<std::string> &path);

  private:
    struct Node
    {
        bool isEnd = false; // a path ends here
        bool hasNames = false;
        bool hasMonitors = false; // has the child kMonitorPlaceholder
    };

    // Nodes by index and not by pointer, so a path of any length needs no recursion to free.
    std::vector<Node> m_nodes{Node{}};
    std::map<std::pair<std::size_t, std::string>, std::size_t> m_children;
};

// What the rules on `storage` ask about an option's value, at any depth.
struct Contents
{
    bool onlyLuaNames = true; // every field's name can be a bare Lua key
    bool hasColor = false;
    bool hasAlpha = false;          // a color that may have alpha
    bool hasCommand = false;        // `x-executes`
    std::size_t chosenCommands = 0; // how many nodes have `format: command`

    void add(const Contents &other);
};

class ContentsReader
{
  public:
    Contents read(const ValueSchema &node);

  private:
    const Contents &readDefinition(const ValueSchema &definition);

    std::map<const ValueSchema *, Contents> m_definitions;
};

// Where the options that hold a command are stored, in one schema file or in all those of a target:
// a command field, or one that the user chooses (core/chosencommand.h).
class CommandPlaces
{
  public:
    // `locations` must outlive this object.
    explicit CommandPlaces(const Locations &locations) : m_locations(locations) {}

    // Adds the commands of a file.
    void add(const Catalog &catalog, const std::vector<Binding> &bindings);

    // Whether the migration leaves them alone (§11.3): it is a Remove, or none of its paths
    // overlaps one of theirs.
    [[nodiscard]] bool allow(const Migration &migration) const;

  private:
    [[nodiscard]] bool meet(const Place &place) const;

    const Locations &m_locations;
    std::map<std::string, PathTree, std::less<>> m_paths; // by path root
};

// Reads an object with a `location` and a `path`, and nothing else. The location is one of
// `locations`; the path has at most one kMonitorPlaceholder, and its other segments are valid for
// the location's format. Whether the placeholder and the location's scope fit is up to the caller.
[[nodiscard]] std::optional<SchemaError> readPlace(const json::Value &node,
                                                   const Locations &locations, Place &out);

} // namespace hyprconfig::core::schema::detail
