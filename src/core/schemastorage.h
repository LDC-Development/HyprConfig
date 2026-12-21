#pragma once

#include "core/json.h"
#include "core/scalarschema.h"
#include "core/schemabindings.h"
#include "core/valueschema.h"

#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

// Internal to the readers of a schema file's `storage` (schemabindings.cpp and
// schemamigrations.cpp): what they share. Not part of the core's interface.
namespace hyprconfig::core::schema::detail {

// Paths with one path root, to find overlaps (docs/contracts/schema-format.md §9.2) without
// comparing every pair. Paths in it never overlap each other.
class PathTree
{
  public:
    // Whether `path` overlaps one of the paths: they are equal, one starts with the other, or one
    // has kMonitorPlaceholder where the other has a name, with equal segments before.
    [[nodiscard]] bool overlaps(const std::vector<std::string> &path) const;

    // Adds a path that overlaps none.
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
    bool hasAlpha = false;   // a color that may have alpha
    bool hasCommand = false; // `x-executes`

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

// Reads an object with a `location` and a `path`, and nothing else. The location is one of
// `locations`; the path has at most one kMonitorPlaceholder, and its other segments are valid for
// the location's format. Whether the placeholder and the location's scope fit is up to the caller.
[[nodiscard]] std::optional<SchemaError> readPlace(const json::Value &node,
                                                   const Locations &locations, Place &out);

} // namespace hyprconfig::core::schema::detail
