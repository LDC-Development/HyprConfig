#include "core/schemabindings.h"

#include "core/chosencommand.h"
#include "core/schemakeywords.h"
#include "core/schemastorage.h"
#include "core/schemasyntax.h"

#include <algorithm>
#include <array>
#include <map>
#include <utility>

namespace hyprconfig::core::schema {

namespace {

using detail::checkObject;
using detail::Contents;
using detail::ContentsReader;
using detail::error;
using detail::FieldRule;
using detail::inChild;
using detail::memberIndex;
using detail::PathTree;
using detail::readPlace;

using Failure = std::optional<SchemaError>;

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
            if (auto failure = readEntry(node, Scope::Global, contents, binding.global)) {
                return failure;
            }
            const bool joins = binding.global.has_value() && binding.global->joins;
            if ((option.tryFirst || commandField(option.value) != nullptr) && !joins) {
                const std::size_t at = memberIndex(node, "global");
                return inChild(error(SchemaErrorCode::WrongLocationScope,
                                     memberIndex(node.members()[at].value, "location")),
                               at);
            }
        }
        if (option.monitor) {
            if (auto failure = readEntry(node, Scope::Monitor, contents, binding.monitor)) {
                return failure;
            }
        }
        return readColorEncoding(node, contents, binding.colors);
    }

  private:
    // Reads the binding's entry for `scope`, which is there.
    Failure readEntry(const json::Value &binding, Scope scope, const Contents &contents,
                      std::optional<Place> &out)
    {
        const std::size_t at = memberIndex(binding, scope == Scope::Global ? "global" : "monitor");
        const json::Value &node = binding.members()[at].value;
        Place place;
        auto failure = readPlace(node, m_locations, place);
        if (!failure) {
            failure = bind(node, scope, contents, place);
        }
        if (failure) {
            return inChild(std::move(*failure), at);
        }
        out = std::move(place);
        return std::nullopt;
    }

    // Checks a place read from `node` against its scope and the option's value, and remembers its
    // path.
    Failure bind(const json::Value &node, Scope scope, const Contents &contents, const Place &place)
    {
        const Location &location = m_locations.all()[place.location];
        if (location.scope != scope) {
            return error(SchemaErrorCode::WrongLocationScope, memberIndex(node, "location"));
        }
        if (place.monitorAt.has_value() != (location.monitorsIn == MonitorsIn::Keys)) {
            return error(SchemaErrorCode::BadKeywordValue, memberIndex(node, "path"));
        }
        if (location.format == FileFormat::Lua && !contents.onlyLuaNames) {
            return error(SchemaErrorCode::NotALuaName);
        }
        PathTree &paths = m_paths[location.pathRoot];
        if (paths.overlaps(place.path)) {
            return error(SchemaErrorCode::OverlappingPaths, memberIndex(node, "path"));
        }
        paths.add(place.path);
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
        if (!isId(one->id) || !isId(one->pathRoot) ||
            one->monitorsIn.has_value() != (one->scope == Scope::Monitor) ||
            (one->joins && one->scope != Scope::Global)) {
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
