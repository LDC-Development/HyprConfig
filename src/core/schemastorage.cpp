#include "core/schemastorage.h"

#include "core/scalarcheck.h"
#include "core/schemakeywords.h"
#include "core/schemasyntax.h"

#include <array>
#include <string_view>

namespace hyprconfig::core::schema::detail {

bool PathTree::overlaps(const std::vector<std::string> &path) const
{
    std::size_t at = 0;
    for (const std::string &segment : path) {
        // A path ends here, above this one; or this table holds monitors and this path has a name
        // in it, or the other way around.
        const Node &node = m_nodes[at];
        if (node.isEnd || (segment == kMonitorPlaceholder ? node.hasNames : node.hasMonitors)) {
            return true;
        }
        const auto child = m_children.find({at, segment});
        if (child == m_children.end()) {
            return false;
        }
        at = child->second;
    }
    // The same path, or one that starts with it.
    const Node &last = m_nodes[at];
    return last.isEnd || last.hasNames || last.hasMonitors;
}

void PathTree::add(const std::vector<std::string> &path)
{
    std::size_t at = 0;
    for (const std::string &segment : path) {
        Node &node = m_nodes[at];
        (segment == kMonitorPlaceholder ? node.hasMonitors : node.hasNames) = true;
        const auto [child, isNew] = m_children.try_emplace({at, segment}, m_nodes.size());
        if (isNew) {
            m_nodes.emplace_back();
        }
        at = child->second;
    }
    m_nodes[at].isEnd = true;
}

void Contents::add(const Contents &other)
{
    onlyLuaNames = onlyLuaNames && other.onlyLuaNames;
    hasColor = hasColor || other.hasColor;
    hasAlpha = hasAlpha || other.hasAlpha;
    hasCommand = hasCommand || other.hasCommand;
    chosenCommands += other.chosenCommands;
}

// NOLINTNEXTLINE(misc-no-recursion): at most kMaxNesting deep, plus one `$ref`.
Contents ContentsReader::read(const ValueSchema &node)
{
    Contents contents;
    switch (node.kind) {
    case ValueSchema::Kind::Scalar:
        contents.hasColor = node.scalar.string.format == Format::Color;
        contents.hasAlpha = contents.hasColor && node.scalar.string.alpha;
        contents.hasCommand = node.scalar.executes;
        contents.chosenCommands = node.scalar.string.format == Format::Command ? 1 : 0;
        break;
    case ValueSchema::Kind::List:
        contents = read(*node.items);
        contents.hasCommand = contents.hasCommand || node.executes;
        break;
    case ValueSchema::Kind::Map: // its keys are always written as strings (§13, rule 5)
        return read(*node.entries);
    case ValueSchema::Kind::Group:
        for (const Field &field : node.fields) {
            contents.onlyLuaNames = contents.onlyLuaNames && isLuaPathSegment(field.name);
            contents.add(read(*field.schema));
        }
        break;
    case ValueSchema::Kind::Ref:
        return readDefinition(*node.definition);
    }
    return contents;
}

// Reads each definition once: every option of a file may point to the same large one.
// NOLINTNEXTLINE(misc-no-recursion): a definition never holds a `$ref`.
const Contents &ContentsReader::readDefinition(const ValueSchema &definition)
{
    auto found = m_definitions.find(&definition);
    if (found == m_definitions.end()) {
        found = m_definitions.emplace(&definition, read(definition)).first;
    }
    return found->second;
}

void CommandPlaces::add(const Catalog &catalog, const std::vector<Binding> &bindings)
{
    ContentsReader contents;
    for (std::size_t i = 0; i < bindings.size(); ++i) {
        const Contents inside = contents.read(catalog.options[i].value);
        if (!inside.hasCommand && inside.chosenCommands == 0) {
            continue;
        }
        for (const std::optional<Place> *place : {&bindings[i].global, &bindings[i].monitor}) {
            if (*place) {
                m_paths[m_locations.all()[(*place)->location].pathRoot].add((*place)->path);
            }
        }
    }
}

bool CommandPlaces::allow(const Migration &migration) const
{
    return migration.op == Migration::Op::Remove ||
           (!meet(migration.from) && !(migration.to && meet(*migration.to)));
}

bool CommandPlaces::meet(const Place &place) const
{
    const auto paths = m_paths.find(m_locations.all()[place.location].pathRoot);
    return paths != m_paths.end() && paths->second.overlaps(place.path);
}

namespace {

// Reads the `path` of a place. Errors are in the place.
std::optional<SchemaError> readPath(const json::Value &node, Place &place)
{
    const std::size_t at = memberIndex(node, "path");
    const auto items = node.members()[at].value.items();
    if (items.empty() || items.size() > kMaxPathSegments) {
        return error(SchemaErrorCode::BadKeywordValue, at);
    }
    place.path.reserve(items.size());
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (items[i].kind() != json::Kind::String) {
            return inChild(error(SchemaErrorCode::WrongKeywordType, i), at);
        }
        const std::string_view segment = items[i].string();
        if (segment == kMonitorPlaceholder) {
            if (place.monitorAt) {
                return error(SchemaErrorCode::BadKeywordValue, at);
            }
            place.monitorAt = i;
        } else if (!isPathSegment(segment)) {
            return inChild(error(SchemaErrorCode::BadKeywordValue, i), at);
        }
        place.path.emplace_back(segment);
    }
    return std::nullopt;
}

} // namespace

std::optional<SchemaError> readPlace(const json::Value &node, const Locations &locations,
                                     Place &out)
{
    static constexpr auto fields = std::to_array<FieldRule>({
        {.name = "location", .kind = json::Kind::String, .required = true},
        {.name = "path", .kind = json::Kind::Array, .required = true},
    });
    if (auto failure = checkObject(node, fields)) {
        return failure;
    }
    Place place;
    if (auto failure = readPath(node, place)) {
        return failure;
    }
    const auto location = locations.find(node.find("location")->string());
    if (!location) {
        return error(SchemaErrorCode::UnknownLocation, memberIndex(node, "location"));
    }
    place.location = *location;
    place.joins = locations.all()[*location].joins;
    if (locations.all()[*location].format == FileFormat::Lua) {
        for (std::size_t i = 0; i < place.path.size(); ++i) {
            if (i != place.monitorAt && !isLuaPathSegment(place.path[i])) {
                return error(SchemaErrorCode::NotALuaName, memberIndex(node, "path"));
            }
        }
    }
    out = std::move(place);
    return std::nullopt;
}

} // namespace hyprconfig::core::schema::detail
