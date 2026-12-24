#include "core/schemamigrations.h"

#include "core/scalarcheck.h"
#include "core/schemakeywords.h"
#include "core/schemastorage.h"
#include "core/schematext.h"
#include "core/valueschema.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <map>
#include <set>
#include <span>
#include <string_view>
#include <utility>

namespace hyprconfig::core::schema {

namespace {

using detail::checkObject;
using detail::error;
using detail::FieldRule;
using detail::inChild;
using detail::memberIndex;

using Failure = std::optional<SchemaError>;
using Op = Migration::Op;

// The fields of a migration, by its `op`.
std::span<const FieldRule> fieldsOf(Op op)
{
    static constexpr FieldRule id{.name = "id", .kind = json::Kind::String, .required = true};
    static constexpr FieldRule in{.name = "in", .kind = json::Kind::String, .required = true};
    static constexpr FieldRule opRule{.name = "op", .kind = json::Kind::String, .required = true};
    static constexpr FieldRule note{.name = "note", .kind = json::Kind::String};
    static constexpr FieldRule from{.name = "from", .kind = json::Kind::Object, .required = true};
    static constexpr FieldRule to{.name = "to", .kind = json::Kind::Object, .required = true};
    static constexpr FieldRule at{.name = "at", .kind = json::Kind::Object, .required = true};
    static constexpr FieldRule convert{.name = "convert", .kind = json::Kind::Object};
    static constexpr FieldRule mustConvert{
        .name = "convert",
        .kind = json::Kind::Object,
        .required = true,
    };
    static constexpr FieldRule values{
        .name = "values",
        .kind = json::Kind::Object,
        .required = true,
    };
    static constexpr std::array rename{id, in, opRule, note, from, to, convert};
    static constexpr std::array remove{id, in, opRule, note, at};
    static constexpr std::array retype{id, in, opRule, note, at, mustConvert};
    static constexpr std::array renameValue{id, in, opRule, note, at, values};
    switch (op) {
    case Op::Rename:
        return rename;
    case Op::Remove:
        return remove;
    case Op::Retype:
        return retype;
    case Op::RenameValue:
        return renameValue;
    }
    return {}; // Only reached for a value outside the enum.
}

Failure readOp(const json::Value &node, Op &out)
{
    using Entry = std::pair<std::string_view, Op>;
    static constexpr auto ops = std::to_array<Entry>({
        {"rename", Op::Rename},
        {"remove", Op::Remove},
        {"retype", Op::Retype},
        {"rename_value", Op::RenameValue},
    });
    if (node.kind() != json::Kind::Object) {
        return error(SchemaErrorCode::NotAnObject);
    }
    const json::Value *value = node.find("op");
    if (value == nullptr) {
        return error(SchemaErrorCode::MissingKeyword);
    }
    const std::size_t at = memberIndex(node, "op");
    if (value->kind() != json::Kind::String) {
        return error(SchemaErrorCode::WrongKeywordType, at);
    }
    const auto op = detail::lookUp<decltype(ops), Op>(ops, value->string());
    if (!op) {
        return error(SchemaErrorCode::BadKeywordValue, at);
    }
    out = *op;
    return std::nullopt;
}

// Reads `convert`. Errors are in the `convert` object.
Failure readConversion(const json::Value &node, Op op, std::optional<Conversion> &out)
{
    using Entry = std::pair<std::string_view, Converter>;
    static constexpr auto converters = std::to_array<Entry>({
        {"bool_to_int", Converter::BoolToInt},
        {"int_to_bool", Converter::IntToBool},
        {"wrap_in_list", Converter::WrapInList},
        {"scale", Converter::Scale},
    });
    static constexpr auto fields = std::to_array<FieldRule>({
        {.name = "name", .kind = json::Kind::String, .required = true},
        {.name = "factor"},
    });
    if (auto failure = checkObject(node, fields)) {
        return failure;
    }
    const auto converter =
        detail::lookUp<decltype(converters), Converter>(converters, node.find("name")->string());
    // A `scale` in place could multiply the same value twice (§11.3).
    if (!converter || (*converter == Converter::Scale && op != Op::Rename)) {
        return error(SchemaErrorCode::BadKeywordValue, memberIndex(node, "name"));
    }
    Conversion conversion{.converter = *converter};
    const json::Value *factor = node.find("factor");
    if (*converter == Converter::Scale) {
        if (factor == nullptr) {
            return error(SchemaErrorCode::MissingKeyword);
        }
        if (!detail::isNumber(*factor)) {
            return error(SchemaErrorCode::WrongKeywordType, memberIndex(node, "factor"));
        }
        conversion.factor = factor->number();
    } else if (factor != nullptr) {
        return error(SchemaErrorCode::NotForThisType, memberIndex(node, "factor"));
    }
    out = conversion;
    return std::nullopt;
}

class MigrationReader
{
  public:
    MigrationReader(const Catalog &catalog, const std::vector<Binding> &bindings,
                    const Locations &locations)
        : m_catalog(catalog), m_locations(locations), m_commands(locations)
    {
        for (std::size_t i = 0; i < bindings.size(); ++i) {
            for (const std::optional<Place> *place : {&bindings[i].global, &bindings[i].monitor}) {
                if (*place) {
                    m_bound.emplace(Key{locationOf(**place).pathRoot, (*place)->path}, i);
                }
            }
        }
        m_commands.add(catalog, bindings);
    }

    // Errors are in the migration.
    Failure read(const json::Value &node, Migration &out) const
    {
        if (auto failure = readOp(node, out.op)) {
            return failure;
        }
        if (auto failure = checkObject(node, fieldsOf(out.op))) {
            return failure;
        }
        if (auto failure = detail::readName(node, "id", isId, out.id)) {
            return failure;
        }
        std::optional<Version> in;
        if (auto failure = detail::readVersion(node, "in", in)) {
            return failure;
        }
        out.in = in.value_or(Version{}); // always set: the field is required
        if (auto failure = detail::readText(node, "note", TextKind::Description, out.note)) {
            return failure;
        }
        if (auto failure = readPlaces(node, out)) {
            return failure;
        }
        if (const json::Value *convert = node.find("convert")) {
            if (auto failure = readConversion(*convert, out.op, out.conversion)) {
                return inChild(std::move(*failure), memberIndex(node, "convert"));
            }
        }
        if (!m_commands.allow(out)) {
            return error(SchemaErrorCode::ChangesCommand);
        }
        // Without an option there, nothing would say what the converted value may be.
        if (out.conversion && optionAt(out.to.value_or(out.from)) == nullptr) {
            return error(SchemaErrorCode::NoOptionThere, memberIndex(node, out.to ? "to" : "at"));
        }
        return out.op == Op::RenameValue ? readValues(node, out) : std::nullopt;
    }

  private:
    using Key = std::pair<std::string, std::vector<std::string>>; // a path root and a path

    [[nodiscard]] const Location &locationOf(const Place &place) const
    {
        return m_locations.all()[place.location];
    }

    // The option stored at `place`, or null.
    [[nodiscard]] const Option *optionAt(const Place &place) const
    {
        const auto bound = m_bound.find(Key{locationOf(place).pathRoot, place.path});
        return bound != m_bound.end() ? &m_catalog.options[bound->second] : nullptr;
    }

    Failure readPlaces(const json::Value &node, Migration &out) const
    {
        if (out.op != Op::Rename) {
            return readPlace(node, "at", out.from);
        }
        if (auto failure = readPlace(node, "from", out.from)) {
            return failure;
        }
        Place &to = out.to.emplace();
        if (auto failure = readPlace(node, "to", to)) {
            return failure;
        }
        const std::size_t at = memberIndex(node, "to");
        const json::Value &place = node.members()[at].value;
        // Between a global value and one per monitor, nothing says which monitor is meant.
        if (locationOf(out.from).scope != locationOf(to).scope) {
            return inChild(
                error(SchemaErrorCode::WrongLocationScope, memberIndex(place, "location")), at);
        }
        // Something would still be at `from` afterwards, and the rename would apply again.
        if (locationOf(out.from).pathRoot == locationOf(to).pathRoot) {
            detail::PathTree from;
            from.add(out.from.path);
            if (from.overlaps(to.path)) {
                return inChild(error(SchemaErrorCode::OverlappingPaths, memberIndex(place, "path")),
                               at);
            }
        }
        return std::nullopt;
    }

    // Reads the place in the field `name`, which is there.
    Failure readPlace(const json::Value &node, std::string_view name, Place &out) const
    {
        const std::size_t at = memberIndex(node, name);
        const json::Value &place = node.members()[at].value;
        if (auto failure = detail::readPlace(place, m_locations, out)) {
            return inChild(std::move(*failure), at);
        }
        if (out.monitorAt) {
            return inChild(inChild(error(SchemaErrorCode::BadKeywordValue, *out.monitorAt),
                                   memberIndex(place, "path")),
                           at);
        }
        if (locationOf(out).monitorsIn == MonitorsIn::Keys) {
            return inChild(error(SchemaErrorCode::MonitorsInKeys, memberIndex(place, "location")),
                           at);
        }
        return std::nullopt;
    }

    // Reads the `values` of a RenameValue whose place is already read.
    Failure readValues(const json::Value &node, Migration &out) const
    {
        const std::size_t at = memberIndex(node, "values");
        const json::Value &values = node.members()[at].value;
        const auto all = values.members();
        for (std::size_t i = 0; i < all.size(); ++i) {
            const json::Value &to = all[i].value;
            if (to.kind() != json::Kind::String) {
                return inChild(error(SchemaErrorCode::WrongKeywordType, i), at);
            }
            // It is written to the user's file, so it is a value (§5.2).
            if (checkString(to.string(), StringRules{})) {
                return inChild(error(SchemaErrorCode::BadKeywordValue, i), at);
            }
            if (values.find(to.string()) != nullptr) {
                return error(SchemaErrorCode::BadRenamedValues, at);
            }
            out.values.push_back({.from = all[i].key, .to = std::string(to.string())});
        }
        // An option must be stored there, and be able to hold the new values. Otherwise text of the
        // schema could end up at a key that nothing here describes, such as an old command's.
        const Option *option = optionAt(out.from);
        if (option == nullptr) {
            return error(SchemaErrorCode::BadRenamedValues, memberIndex(node, "at"));
        }
        const ValueSchema &schema = resolved(option->value);
        const bool isTextEnum = schema.kind == ValueSchema::Kind::Scalar &&
                                schema.scalar.type == ScalarType::String &&
                                !schema.scalar.enumValues.empty();
        const auto fits = [&](const json::Member &value) {
            return isEnumMember(schema.scalar.enumValues, value.value, false);
        };
        if (!isTextEnum || !std::ranges::all_of(all, fits)) {
            return error(SchemaErrorCode::BadRenamedValues, at);
        }
        return std::nullopt;
    }

    const Catalog &m_catalog;
    const Locations &m_locations;
    std::map<Key, std::size_t> m_bound; // where each option is stored, by index in the catalog
    detail::CommandPlaces m_commands;
};

} // namespace

std::variant<std::vector<Migration>, SchemaError>
parseMigrations(const json::Value &document, const Catalog &catalog,
                const std::vector<Binding> &bindings, const Locations &locations)
{
    std::vector<Migration> migrations;
    const json::Value *storage = document.find("storage");
    const json::Value *node = storage != nullptr ? storage->find("migrations") : nullptr;
    if (node == nullptr) {
        return migrations;
    }
    const auto inMigrations = [&](SchemaError failure) {
        return inChild(inChild(std::move(failure), memberIndex(*storage, "migrations")),
                       memberIndex(document, "storage"));
    };
    const MigrationReader reader(catalog, bindings, locations);
    std::set<std::string, std::less<>> ids;
    const auto items = node->items(); // parseBindings() has checked that it is an array
    migrations.reserve(items.size());
    for (std::size_t i = 0; i < items.size(); ++i) {
        Migration migration;
        if (auto failure = reader.read(items[i], migration)) {
            return inMigrations(inChild(std::move(*failure), i));
        }
        if (!ids.insert(migration.id).second) {
            return inMigrations(error(SchemaErrorCode::Repeated, i));
        }
        migrations.push_back(std::move(migration));
    }
    return migrations;
}

} // namespace hyprconfig::core::schema
