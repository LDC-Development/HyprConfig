#include "core/schemabindings.h"

#include "core/scalarcheck.h"
#include "core/schemakeywords.h"
#include "core/schemasyntax.h"
#include "core/valueschema.h"

#include <algorithm>
#include <array>
#include <map>
#include <utility>

namespace hyprconfig::core::schema {

namespace {

using detail::checkObject;
using detail::error;
using detail::FieldRule;
using detail::inChild;
using detail::memberIndex;

using Failure = std::optional<SchemaError>;

// The paths bound so far with one path root, to find overlaps without comparing every pair.
class PathTree
{
  public:
    // Adds a path, unless it overlaps one that is there (§9.2). Says whether it was added.
    bool add(const std::vector<std::string> &path)
    {
        std::size_t at = 0;
        for (const std::string &segment : path) {
            const bool monitor = segment == kMonitorPlaceholder;
            // A path ends here, above this one; or this table holds monitors and this path has a
            // name in it, or the other way around.
            Node &node = m_nodes[at];
            if (node.isEnd || (monitor ? node.hasNames : node.hasMonitors)) {
                return false;
            }
            (monitor ? node.hasMonitors : node.hasNames) = true;
            const auto [child, isNew] = m_children.try_emplace({at, segment}, m_nodes.size());
            if (isNew) {
                m_nodes.emplace_back();
            }
            at = child->second;
        }
        // The same path, or one that starts with it.
        Node &last = m_nodes[at];
        if (last.isEnd || last.hasNames || last.hasMonitors) {
            return false;
        }
        last.isEnd = true;
        return true;
    }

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

// What the rules on bindings ask about an option's value, at any depth.
struct Contents
{
    bool onlyLuaNames = true; // every field's name can be a bare Lua key
    bool hasColor = false;
    bool hasAlpha = false; // a color that may have alpha

    void add(const Contents &other)
    {
        onlyLuaNames = onlyLuaNames && other.onlyLuaNames;
        hasColor = hasColor || other.hasColor;
        hasAlpha = hasAlpha || other.hasAlpha;
    }
};

class ContentsReader
{
  public:
    // NOLINTNEXTLINE(misc-no-recursion): at most kMaxNesting deep, plus one `$ref`.
    Contents read(const ValueSchema &node)
    {
        Contents contents;
        switch (node.kind) {
        case ValueSchema::Kind::Scalar:
            contents.hasColor = node.scalar.string.format == Format::Color;
            contents.hasAlpha = contents.hasColor && node.scalar.string.alpha;
            break;
        case ValueSchema::Kind::List:
            return read(*node.items);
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

  private:
    // Reads each definition once: every option of a file may point to the same large one.
    // NOLINTNEXTLINE(misc-no-recursion): a definition never holds a `$ref`.
    const Contents &readDefinition(const ValueSchema &definition)
    {
        auto found = m_definitions.find(&definition);
        if (found == m_definitions.end()) {
            found = m_definitions.emplace(&definition, read(definition)).first;
        }
        return found->second;
    }

    std::map<const ValueSchema *, Contents> m_definitions;
};

// Reads the bindings one by one, and remembers their paths.
class BindingReader
{
  public:
    explicit BindingReader(const Locations &locations) : m_locations(locations) {}

    // Errors are in the binding.
    Failure read(const json::Value &node, const Option &option, Binding &binding)
    {
        static constexpr auto fields = std::to_array<FieldRule>({
            {.name = "global", .kind = json::Kind::Object},
            {.name = "monitor", .kind = json::Kind::Object},
            {.name = "colorEncoding", .kind = json::Kind::String},
        });
        if (auto failure = checkObject(node, fields)) {
            return failure;
        }
        if ((node.find("global") != nullptr) != option.global ||
            (node.find("monitor") != nullptr) != option.monitor) {
            return error(SchemaErrorCode::WrongScopes);
        }
        const Contents contents = m_contents.read(option.value);
        if (option.global) {
            if (auto failure = readPlace(node, Scope::Global, contents, binding.global)) {
                return failure;
            }
        }
        if (option.monitor) {
            if (auto failure = readPlace(node, Scope::Monitor, contents, binding.monitor)) {
                return failure;
            }
        }
        return readColorEncoding(node, contents, binding.colors);
    }

  private:
    // Reads the binding's entry for `scope`, which is there.
    Failure readPlace(const json::Value &binding, Scope scope, const Contents &contents,
                      std::optional<Place> &out)
    {
        static constexpr auto fields = std::to_array<FieldRule>({
            {.name = "location", .kind = json::Kind::String, .required = true},
            {.name = "path", .kind = json::Kind::Array, .required = true},
        });
        const std::size_t at = memberIndex(binding, scope == Scope::Global ? "global" : "monitor");
        const json::Value &node = binding.members()[at].value;
        Place place;
        auto failure = checkObject(node, fields);
        if (!failure) {
            failure = readPath(node, scope, place);
        }
        if (!failure) {
            failure = readLocation(node, scope, contents, place);
        }
        if (failure) {
            return inChild(std::move(*failure), at);
        }
        out = std::move(place);
        return std::nullopt;
    }

    static Failure readPath(const json::Value &node, Scope scope, Place &place)
    {
        const std::size_t at = memberIndex(node, "path");
        const auto items = node.members()[at].value.items();
        if (items.empty()) {
            return error(SchemaErrorCode::BadKeywordValue, at);
        }
        place.path.reserve(items.size());
        for (std::size_t i = 0; i < items.size(); ++i) {
            if (items[i].kind() != json::Kind::String) {
                return inChild(error(SchemaErrorCode::WrongKeywordType, i), at);
            }
            const std::string_view segment = items[i].string();
            if (segment == kMonitorPlaceholder) {
                if (scope != Scope::Monitor || place.monitorAt) {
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

    // Reads the location and checks the path, already read, against it.
    Failure readLocation(const json::Value &node, Scope scope, const Contents &contents,
                         Place &place)
    {
        const std::size_t locationAt = memberIndex(node, "location");
        const std::size_t pathAt = memberIndex(node, "path");
        const auto index = m_locations.find(node.members()[locationAt].value.string());
        if (!index) {
            return error(SchemaErrorCode::UnknownLocation, locationAt);
        }
        const Location &location = m_locations.all()[*index];
        if (location.scope != scope) {
            return error(SchemaErrorCode::WrongLocationScope, locationAt);
        }
        if (location.format == FileFormat::Lua) {
            for (std::size_t i = 0; i < place.path.size(); ++i) {
                if (i != place.monitorAt && !isLuaPathSegment(place.path[i])) {
                    return error(SchemaErrorCode::NotALuaName, pathAt);
                }
            }
            if (!contents.onlyLuaNames) {
                return error(SchemaErrorCode::NotALuaName);
            }
        }
        if (!m_paths[location.pathRoot].add(place.path)) {
            return error(SchemaErrorCode::OverlappingPaths, pathAt);
        }
        place.location = *index;
        return std::nullopt;
    }

    static Failure readColorEncoding(const json::Value &binding, const Contents &contents,
                                     ColorEncoding &out)
    {
        using Entry = std::pair<std::string_view, ColorEncoding>;
        static constexpr auto encodings = std::to_array<Entry>({
            {"hex_rgba", ColorEncoding::HexRgba},
            {"hex_argb", ColorEncoding::HexArgb},
            {"hex_rgb", ColorEncoding::HexRgb},
            {"hypr_rgba", ColorEncoding::HyprRgba},
        });
        const json::Value *value = binding.find("colorEncoding");
        if (value == nullptr) {
            return std::nullopt;
        }
        const std::size_t at = memberIndex(binding, "colorEncoding");
        const auto encoding =
            detail::lookUp<decltype(encodings), ColorEncoding>(encodings, value->string());
        if (!encoding) {
            return error(SchemaErrorCode::BadKeywordValue, at);
        }
        if (!contents.hasColor) {
            return error(SchemaErrorCode::NotForThisType, at);
        }
        if (*encoding == ColorEncoding::HexRgb && contents.hasAlpha) {
            return error(SchemaErrorCode::ConflictingKeywords, at); // with `x-alpha`
        }
        out = *encoding;
        return std::nullopt;
    }

    const Locations &m_locations;
    ContentsReader m_contents;
    std::map<std::string, PathTree, std::less<>> m_paths; // by path root
};

// Errors are in the `bindings` object.
Failure readBindings(const json::Value &node, const Catalog &catalog, const Locations &locations,
                     std::vector<Binding> &out)
{
    BindingReader reader(locations);
    const auto all = node.members();
    for (std::size_t i = 0; i < all.size(); ++i) {
        const Option *option = catalog.find(all[i].key);
        if (option == nullptr) {
            return error(SchemaErrorCode::UnknownOption, i);
        }
        const auto index = static_cast<std::size_t>(option - catalog.options.data());
        if (auto failure = reader.read(all[i].value, *option, out[index])) {
            return inChild(std::move(*failure), i);
        }
    }
    return std::nullopt;
}

} // namespace

std::optional<std::size_t> Locations::find(std::string_view id) const
{
    const auto found = std::ranges::find(m_all, id, &Location::id);
    if (found == m_all.end()) {
        return std::nullopt;
    }
    return static_cast<std::size_t>(found - m_all.begin());
}

std::optional<Locations> makeLocations(std::vector<Location> locations)
{
    for (auto one = locations.begin(); one != locations.end(); ++one) {
        if (!isId(one->id) || !isId(one->pathRoot)) {
            return std::nullopt;
        }
        const bool clashes = std::any_of(locations.begin(), one, [one](const Location &other) {
            return other.id == one->id ||
                   (other.pathRoot == one->pathRoot && other.format != one->format);
        });
        if (clashes) {
            return std::nullopt;
        }
    }
    return Locations(std::move(locations));
}

std::variant<std::vector<Binding>, SchemaError>
parseBindings(const json::Value &document, const Catalog &catalog, const Locations &locations)
{
    static constexpr auto fields = std::to_array<FieldRule>({
        {.name = "bindings", .kind = json::Kind::Object, .required = true},
        {.name = "migrations", .kind = json::Kind::Array},
    });
    const json::Value *storage = document.find("storage");
    if (storage == nullptr) { // cannot happen: parseCatalog() has refused such a document
        return error(SchemaErrorCode::MissingKeyword);
    }
    const std::size_t storageAt = memberIndex(document, "storage");
    if (auto failure = checkObject(*storage, fields)) {
        return inChild(std::move(*failure), storageAt);
    }
    std::vector<Binding> bindings(catalog.options.size());
    if (auto failure = readBindings(*storage->find("bindings"), catalog, locations, bindings)) {
        return inChild(inChild(std::move(*failure), memberIndex(*storage, "bindings")), storageAt);
    }
    // Every option has at least one scope, so an entry that is still empty was never read.
    const auto missing = std::ranges::find_if(
        bindings, [](const Binding &binding) { return !binding.global && !binding.monitor; });
    if (missing != bindings.end()) {
        return inChild(error(SchemaErrorCode::MissingBinding,
                             static_cast<std::size_t>(missing - bindings.begin())),
                       memberIndex(document, "options"));
    }
    return bindings;
}

} // namespace hyprconfig::core::schema
