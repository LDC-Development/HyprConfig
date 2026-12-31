#include "core/migrate.h"

#include "core/optionrules.h"
#include "core/scalarcheck.h"
#include "core/scalarschema.h"
#include "core/schemachoice.h"
#include "core/schemamigrations.h"
#include "core/schemastorage.h"
#include "core/storedcolor.h"
#include "core/valuecheck.h"
#include "core/valueschema.h"
#include "core/versiondetect.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string_view>
#include <utility>

namespace hyprconfig::core {

namespace {

using schema::Conversion;
using schema::Converter;
using schema::Migration;
using schema::Place;
using schema::SchemaFile;
using Op = Migration::Op;
using Path = std::span<const std::string>;

// Up to here a double holds every whole number exactly (§5.2).
constexpr double kMaxExactInteger = 9007199254740991.0;

json::Value objectOf(std::vector<json::Member> members)
{
    // The keys come from one object, and a new one is added only when it is not there.
    return json::Value::fromMembers(std::move(members)).value_or(json::Value());
}

const json::Value *valueAt(const json::Value &tree, Path path)
{
    const json::Value *value = &tree;
    for (const std::string &key : path) {
        value = value->find(key);
        if (value == nullptr) {
            return nullptr;
        }
    }
    return value;
}

// Whether a value can be put at `path` without dropping anything but what is there already.
bool isFree(const json::Value &tree, Path path)
{
    const json::Value *value = &tree;
    for (const std::string &key : path) {
        if (value->kind() != json::Kind::Object) {
            return false;
        }
        value = value->find(key);
        if (value == nullptr) {
            return true;
        }
    }
    return true;
}

// The index of the member called `key`, or the number of members.
std::size_t indexOf(std::span<const json::Member> members, std::string_view key)
{
    const auto found = std::ranges::find(members, key, &json::Member::key);
    return static_cast<std::size_t>(found - members.begin());
}

// `tree` with `value` at `path`, which isFree(), or without the key when there is no value. Null
// for a tree that is not there yet. The objects on the way stay, also when they end up empty.
// NOLINTNEXTLINE(misc-no-recursion): bounded by kMaxPathSegments.
json::Value withValue(const json::Value *tree, Path path, std::optional<json::Value> value)
{
    if (path.empty()) {
        return value.has_value() ? std::move(*value) : json::Value();
    }
    const std::string &key = path.front();
    std::vector<json::Member> members;
    if (tree != nullptr) {
        for (const json::Member &member : tree->members()) {
            if (member.key != key) {
                members.push_back({.key = member.key, .value = member.value.clone()});
            }
        }
    }
    if (value.has_value() || path.size() > 1) {
        const auto at = tree != nullptr ? indexOf(tree->members(), key) : members.size();
        members.insert(members.begin() + static_cast<std::ptrdiff_t>(at),
                       {
                           .key = key,
                           .value = withValue(tree != nullptr ? tree->find(key) : nullptr,
                                              path.subspan(1), std::move(value)),
                       });
    }
    return objectOf(std::move(members));
}

std::optional<json::Value> numberOf(double value)
{
    if (!std::isfinite(value)) {
        return std::nullopt;
    }
    if (std::trunc(value) != value) {
        return std::isnormal(value) ? std::optional(json::Value::fromNumber(value)) : std::nullopt;
    }
    if (std::abs(value) > kMaxExactInteger) {
        return std::nullopt;
    }
    return json::Value::fromInteger(static_cast<std::int64_t>(value));
}

// The value after the conversion, or nothing when `value` is not what the converter takes, or gives
// a number that a file cannot hold.
std::optional<json::Value> converted(const json::Value &value, const Conversion &conversion,
                                     bool toInteger)
{
    const bool isNumber = value.kind() == json::Kind::Integer || value.kind() == json::Kind::Number;
    const bool isBoolean = value.kind() == json::Kind::Boolean;
    switch (conversion.converter) {
    case Converter::BoolToInt:
        return isBoolean ? std::optional(json::Value::fromInteger(value.boolean() ? 1 : 0))
                         : std::nullopt;
    case Converter::IntToBool:
        return value.isWholeNumber() ? std::optional(json::Value::fromBoolean(value.number() != 0))
                                     : std::nullopt;
    case Converter::WrapInList: {
        if (!isNumber && !isBoolean && value.kind() != json::Kind::String) {
            return std::nullopt;
        }
        std::vector<json::Value> items;
        items.push_back(value.clone());
        return json::Value::fromItems(std::move(items));
    }
    case Converter::Scale: {
        const double scaled = value.number() * conversion.factor;
        const bool vanished = scaled == 0 && value.number() != 0;
        if (!isNumber || (vanished && !toInteger)) {
            return std::nullopt;
        }
        return numberOf(toInteger ? std::round(scaled) : scaled);
    }
    }
    return std::nullopt;
}

const std::string *newName(const Migration &migration, const json::Value &value)
{
    if (value.kind() != json::Kind::String) {
        return nullptr;
    }
    const auto entry = std::ranges::find(migration.values, value.string(), [](const auto &pair) {
        return std::string_view(pair.from);
    });
    return entry != migration.values.end() ? &entry->to : nullptr;
}

// The file of `schemas` that the core uses for `installed` (§11.1), or null.
const SchemaFile *schemaOf(std::span<const SchemaFile> schemas, schema::Version installed)
{
    std::vector<schema::VersionRange> ranges;
    ranges.reserve(schemas.size());
    for (const SchemaFile &schema : schemas) {
        ranges.push_back(schema.catalog.versions);
    }
    const version::Result detected{
        .failure = version::Failure::None,
        .version = installed,
        .reported = {},
        .distributor = {},
    };
    const auto index = version::chooseSchema(detected, ranges).index;
    return index.has_value() ? &schemas[*index] : nullptr;
}

bool isValid(const schema::ValueSchema &shape, const json::Value &value,
             schema::ColorEncoding colors)
{
    return validateValue(shape, readColors(shape, value, colors)).empty();
}

// Whether `value` is valid for `node`, or some part of it is: an item of a list, a field of a group
// or an entry of a map. A deprecated field does not count.
// NOLINTNEXTLINE(misc-no-recursion): bounded by the schema's nesting limit.
bool hasValidPart(const schema::ValueSchema &node, const json::Value &value,
                  schema::ColorEncoding colors)
{
    using Kind = schema::ValueSchema::Kind;
    const schema::ValueSchema &shape = resolved(node);
    if (isValid(shape, value, colors)) {
        return true;
    }
    switch (shape.kind) {
    case Kind::Scalar:
        return listsArrayOfString(shape.scalar) &&
               std::ranges::any_of(value.items(), [&shape](const json::Value &item) {
                   return item.kind() == json::Kind::String &&
                          !checkString(item.string(), shape.scalar.string).has_value();
               });
    case Kind::List:
        // NOLINTNEXTLINE(misc-no-recursion): as above.
        return std::ranges::any_of(value.items(), [&shape, colors](const json::Value &item) {
            return hasValidPart(*shape.items, item, colors);
        });
    case Kind::Group:
        // NOLINTNEXTLINE(misc-no-recursion): as above.
        return std::ranges::any_of(value.members(), [&shape, colors](const json::Member &member) {
            const schema::Field *field = shape.findField(member.key);
            return field != nullptr && !annotations(*field->schema).deprecated &&
                   hasValidPart(*field->schema, member.value, colors);
        });
    case Kind::Map:
        // NOLINTNEXTLINE(misc-no-recursion): as above.
        return std::ranges::any_of(value.members(), [&shape, colors](const json::Member &member) {
            return hasValidPart(*shape.entries, member.value, colors);
        });
    case Kind::Ref:
        break; // resolved() never returns one
    }
    return false;
}

// The schema of what is at `path` in a value of `shape`, or null when the schema has nothing there
// or it is deprecated.
const schema::ValueSchema *partAt(const schema::ValueSchema &shape, Path path)
{
    const schema::ValueSchema *part = &shape;
    for (const std::string &key : path) {
        if (annotations(*part).deprecated) {
            return nullptr;
        }
        const schema::ValueSchema &whole = resolved(*part);
        if (whole.kind == schema::ValueSchema::Kind::Map) {
            part = whole.entries.get();
            continue;
        }
        const schema::Field *field = whole.findField(key);
        if (field == nullptr) {
            return nullptr;
        }
        part = field->schema.get();
    }
    return annotations(*part).deprecated ? nullptr : part;
}

// Whether `tree` has a value at `path` that `isGood`. At `monitorAt`, every key counts.
// NOLINTNEXTLINE(misc-no-recursion): only for the monitor, and a path has at most one.
bool hasValue(const json::Value &tree, Path path, std::optional<std::size_t> monitorAt,
              const auto &isGood)
{
    if (!monitorAt.has_value()) {
        const json::Value *value = valueAt(tree, path);
        return value != nullptr && isGood(*value);
    }
    const json::Value *monitors = valueAt(tree, path.first(*monitorAt));
    // NOLINTNEXTLINE(misc-no-recursion): as above.
    return monitors != nullptr && std::ranges::any_of(monitors->members(), [&](const auto &one) {
               return hasValue(one.value, path.subspan(*monitorAt + 1), std::nullopt, isGood);
           });
}

// Whether an option of this shape, stored at `bound`, uses something of `value`, which is at `path`
// in the same file.
bool usesValue(const schema::ValueSchema &shape, schema::ColorEncoding colors, const Place &bound,
               Path path, const json::Value &value)
{
    const std::size_t shared = std::min(bound.path.size(), path.size());
    for (std::size_t i = 0; i < shared; ++i) {
        if (bound.monitorAt != i && bound.path[i] != path[i]) {
            return false;
        }
    }
    const schema::ValueSchema *part = partAt(shape, path.subspan(shared));
    if (part == nullptr) {
        return false;
    }
    std::optional<std::size_t> monitorAt;
    if (bound.monitorAt.has_value() && *bound.monitorAt >= shared) {
        monitorAt = *bound.monitorAt - shared;
    }
    return hasValue(value, Path(bound.path).subspan(shared), monitorAt,
                    [&](const json::Value &one) { return hasValidPart(*part, one, colors); });
}

// Whether `path` leads to something inside what `outer` leads to.
bool isInside(Path path, Path outer)
{
    return path.size() > outer.size() && std::ranges::equal(path.first(outer.size()), outer);
}

// The files of a target while migrations run on them.
class Files
{
  public:
    Files(std::span<const SchemaFile> schemas, const schema::Locations &locations,
          schema::Version installed, std::span<const FileTree> files)
        : m_schemas(schemas), m_locations(locations), m_version(installed),
          m_installed(schemaOf(schemas, installed))
    {
        for (const FileTree &file : files) {
            m_files.push_back({
                .pathRoot = file.pathRoot,
                .monitor = file.monitor,
                .tree = file.tree.clone(),
            });
        }
        m_changed.resize(m_files.size(), false);
    }

    // What a migration does to one file.
    struct Effect
    {
        std::optional<json::Value> value; // what it writes; nothing for a Remove
        bool conflict = false;
    };

    // Nothing when the migration does not apply to the file.
    [[nodiscard]] std::optional<Effect> effect(const SchemaFile &schema, const Migration &migration,
                                               std::size_t file) const
    {
        auto effect = effectAlone(schema, migration, file);
        if (effect.has_value() && mustWait(migration, file)) {
            effect.reset();
        }
        return effect;
    }

    // As effect(), if there were no other migration.
    [[nodiscard]] std::optional<Effect>
    effectAlone(const SchemaFile &schema, const Migration &migration, std::size_t file) const
    {
        if (m_files[file].pathRoot != rootOf(migration.from)) {
            return std::nullopt;
        }
        const json::Value *old = valueAt(m_files[file].tree, migration.from.path);
        if (old == nullptr || isInUse(migration.from, *old)) {
            return std::nullopt;
        }
        Effect effect;
        switch (migration.op) {
        case Op::Remove:
            return effect;
        case Op::RenameValue:
            if (const std::string *name = newName(migration, *old)) {
                effect.value = json::Value::fromString(*name);
            }
            break;
        case Op::Retype:
        case Op::Rename:
            effect.value = migration.conversion.has_value()
                               ? convertedFor(schema, migration.to.value_or(migration.from), *old,
                                              *migration.conversion)
                               : old->clone();
            break;
        }
        if (!effect.value.has_value()) {
            return std::nullopt;
        }
        if (migration.to.has_value()) {
            if (const json::Value *target = treeFor(*migration.to, m_files[file].monitor)) {
                if (!isFree(*target, migration.to->path)) {
                    return std::nullopt;
                }
                effect.conflict = valueAt(*target, migration.to->path) != nullptr;
            }
        }
        return effect;
    }

    // Whether the keys of the migration hold what they hold in `other`, which has the same files.
    [[nodiscard]] bool hasTheValuesOf(const Files &other, const Migration &migration,
                                      std::size_t file) const
    {
        const auto same = [this, &other, file](const Place &place) {
            const json::Value *here = valueOf(place, m_files[file].monitor);
            const json::Value *there = other.valueOf(place, m_files[file].monitor);
            return here == nullptr || there == nullptr ? here == there : *here == *there;
        };
        return same(migration.from) && (!migration.to.has_value() || same(*migration.to));
    }

    // With Apply, a conflict leaves both values where they are.
    void run(const SchemaFile &schema, const Migration &migration, std::size_t file,
             MigrationChoice choice)
    {
        auto todo = effect(schema, migration, file);
        if (!todo.has_value() || (todo->conflict && choice == MigrationChoice::Apply)) {
            return;
        }
        if (!migration.to.has_value()) {
            put(file, migration.from.path, std::move(todo->value));
            return;
        }
        put(file, migration.from.path, std::nullopt);
        if (!todo->conflict || choice == MigrationChoice::UseOld) {
            // Last: it can add a file.
            put(fileFor(*migration.to, m_files[file].monitor), migration.to->path,
                std::move(todo->value));
        }
    }

    std::vector<FileTree> changed()
    {
        std::vector<FileTree> result;
        for (std::size_t i = 0; i < m_files.size(); ++i) {
            if (m_changed[i]) {
                result.push_back(std::move(m_files[i]));
            }
        }
        return result;
    }

  private:
    // Whether another migration has something to move or convert inside the old key of this one, or
    // at the key that this one removes. That one goes first: after this one, it would not find the
    // value.
    //
    // It is always deeper than this one, or no Remove at the key of one. So they never wait for
    // each other.
    [[nodiscard]] bool mustWait(const Migration &migration, std::size_t file) const
    {
        const Path key = migration.from.path;
        const auto goesFirst = [&](const SchemaFile &schema, const Migration &other) {
            const bool isHere =
                isInside(other.from.path, key) ||
                (migration.op == Op::Remove && std::ranges::equal(other.from.path, key));
            return isHere && other.op != Op::Remove && other.in <= m_version &&
                   effectAlone(schema, other, file).has_value();
        };
        return std::ranges::any_of(m_schemas, [&goesFirst](const SchemaFile &schema) {
            return std::ranges::any_of(schema.migrations, [&](const Migration &other) {
                return goesFirst(schema, other);
            });
        });
    }

    [[nodiscard]] const std::string &rootOf(const Place &place) const
    {
        return m_locations.all()[place.location].pathRoot;
    }

    [[nodiscard]] std::optional<std::size_t> find(const Place &place,
                                                  const std::string &monitor) const
    {
        for (std::size_t i = 0; i < m_files.size(); ++i) {
            if (m_files[i].pathRoot == rootOf(place) && m_files[i].monitor == monitor) {
                return i;
            }
        }
        return std::nullopt;
    }

    [[nodiscard]] const json::Value *treeFor(const Place &place, const std::string &monitor) const
    {
        const auto index = find(place, monitor);
        return index.has_value() ? &m_files[*index].tree : nullptr;
    }

    [[nodiscard]] const json::Value *valueOf(const Place &place, const std::string &monitor) const
    {
        const json::Value *tree = treeFor(place, monitor);
        return tree != nullptr ? valueAt(*tree, place.path) : nullptr;
    }

    std::size_t fileFor(const Place &place, const std::string &monitor)
    {
        if (const auto index = find(place, monitor)) {
            return *index;
        }
        m_files.push_back({.pathRoot = rootOf(place), .monitor = monitor, .tree = objectOf({})});
        m_changed.push_back(false);
        return m_files.size() - 1;
    }

    // The index of the option that `schema` stores at `place`.
    [[nodiscard]] std::optional<std::size_t> optionAt(const SchemaFile &schema,
                                                      const Place &place) const
    {
        const auto isHere = [this, &place](const std::optional<Place> &bound) {
            return bound.has_value() && rootOf(*bound) == rootOf(place) &&
                   bound->path == place.path;
        };
        const auto binding = std::ranges::find_if(schema.bindings, [&isHere](const auto &one) {
            return isHere(one.global) || isHere(one.monitor);
        });
        if (binding == schema.bindings.end()) {
            return std::nullopt;
        }
        return static_cast<std::size_t>(binding - schema.bindings.begin());
    }

    // Whether the installed version still uses something at `place`, which holds `value`: the key
    // of an option, a part of one, or a key with options in it. A deprecated option does not count,
    // so that its value can move to the replacement.
    [[nodiscard]] bool isInUse(const Place &place, const json::Value &value) const
    {
        if (m_installed == nullptr) {
            return false;
        }
        for (std::size_t i = 0; i < m_installed->bindings.size(); ++i) {
            const schema::Option &option = m_installed->catalog.options[i];
            if (!existsIn(option, m_version)) {
                continue;
            }
            const schema::Binding &binding = m_installed->bindings[i];
            const auto uses = [&](const std::optional<Place> &bound) {
                return bound.has_value() && rootOf(*bound) == rootOf(place) &&
                       usesValue(option.value, binding.colors, *bound, place.path, value);
            };
            if (uses(binding.global) || uses(binding.monitor)) {
                return true;
            }
        }
        return false;
    }

    // converted() for the option that `schema` stores at `place`, which the loader checks is there.
    // Also nothing when the result is not valid for it.
    [[nodiscard]] std::optional<json::Value> convertedFor(const SchemaFile &schema,
                                                          const Place &place,
                                                          const json::Value &value,
                                                          const Conversion &conversion) const
    {
        const auto option = optionAt(schema, place);
        if (!option.has_value()) {
            return std::nullopt;
        }
        const schema::ValueSchema &shape = resolved(schema.catalog.options[*option].value);
        const bool isInteger = shape.kind == schema::ValueSchema::Kind::Scalar &&
                               shape.scalar.type == schema::ScalarType::Integer;
        auto result = converted(value, conversion, isInteger);
        if (result.has_value() && !isValid(shape, *result, schema.bindings[*option].colors)) {
            result.reset();
        }
        return result;
    }

    void put(std::size_t file, Path path, std::optional<json::Value> value)
    {
        m_files[file].tree = withValue(&m_files[file].tree, path, std::move(value));
        m_changed[file] = true;
    }

    std::span<const SchemaFile> m_schemas;
    const schema::Locations &m_locations;
    schema::Version m_version;
    const SchemaFile *m_installed; // null when no file is for the installed version
    std::vector<FileTree> m_files;
    std::vector<bool> m_changed;
};

} // namespace

std::vector<FoundMigration> findMigrations(std::span<const SchemaFile> schemas,
                                           const schema::Locations &locations,
                                           schema::Version installed,
                                           std::span<const FileTree> files)
{
    std::vector<FoundMigration> order;
    for (std::size_t i = 0; i < schemas.size(); ++i) {
        for (std::size_t j = 0; j < schemas[i].migrations.size(); ++j) {
            if (schemas[i].migrations[j].in <= installed) {
                order.push_back({.schema = i, .migration = j, .files = {}, .conflicts = {}});
            }
        }
    }
    const auto at = [&schemas](const FoundMigration &found) -> const Migration & {
        return schemas[found.schema].migrations[found.migration];
    };
    std::ranges::stable_sort(order, {},
                             [&at](const FoundMigration &found) { return at(found).in; });

    const Files state(schemas, locations, installed, files);
    std::vector<FoundMigration> result;
    std::set<std::string_view> ids;
    for (FoundMigration &found : order) {
        const Migration &migration = at(found);
        for (std::size_t file = 0; file < files.size(); ++file) {
            if (const auto effect = state.effect(schemas[found.schema], migration, file)) {
                found.files.push_back(file);
                if (effect->conflict) {
                    found.conflicts.push_back(file);
                }
            }
        }
        if (!found.files.empty() && ids.insert(migration.id).second) {
            result.push_back(std::move(found));
        }
    }
    return result;
}

std::variant<std::vector<FileTree>, IssueCode>
applyMigrations(std::span<const SchemaFile> schemas, const schema::Locations &locations,
                schema::Version installed, std::span<const FileTree> files,
                std::span<const ChosenMigration> chosen)
{
    const std::vector<FoundMigration> found = findMigrations(schemas, locations, installed, files);
    std::map<std::size_t, MigrationChoice> choices;
    for (const ChosenMigration &one : chosen) {
        if (one.found >= found.size()) {
            return IssueCode::NoSuchMigration;
        }
        const bool fits =
            (one.choice == MigrationChoice::Apply) == found[one.found].conflicts.empty();
        if (!fits || !choices.emplace(one.found, one.choice).second) {
            return IssueCode::BadChoice;
        }
    }
    const Files asked(schemas, locations, installed, files);
    Files state(schemas, locations, installed, files);
    for (const auto &[index, choice] : choices) {
        const FoundMigration &one = found[index];
        const SchemaFile &schema = schemas[one.schema];
        for (const std::size_t file : one.files) {
            const Migration &migration = schema.migrations[one.migration];
            const bool asShown = state.hasTheValuesOf(asked, migration, file);
            if (migration.op == Op::Remove && !asShown) {
                continue;
            }
            const bool chosen = asShown && std::ranges::binary_search(one.conflicts, file);
            state.run(schema, migration, file, chosen ? choice : MigrationChoice::Apply);
        }
    }
    return state.changed();
}

bool deletesCommand(std::span<const SchemaFile> schemas, const schema::Locations &locations,
                    std::span<const FileTree> files, const FoundMigration &found)
{
    const Migration &migration = schemas[found.schema].migrations[found.migration];
    if (migration.op != Op::Remove) {
        return false;
    }
    const auto rootOf = [&locations](const Place &place) -> const std::string & {
        return locations.all()[place.location].pathRoot;
    };
    const Path key = migration.from.path;
    const auto isDeleted = [&](const std::optional<Place> &bound) {
        if (!bound.has_value() || rootOf(*bound) != rootOf(migration.from)) {
            return false;
        }
        const std::size_t shared = std::min(bound->path.size(), key.size());
        for (std::size_t i = 0; i < shared; ++i) {
            if (bound->monitorAt != i && bound->path[i] != key[i]) {
                return false;
            }
        }
        std::optional<std::size_t> monitorAt;
        if (bound->monitorAt.has_value() && *bound->monitorAt >= shared) {
            monitorAt = *bound->monitorAt - shared;
        }
        return std::ranges::any_of(found.files, [&](std::size_t file) {
            const json::Value *value = valueAt(files[file].tree, key);
            return value != nullptr &&
                   hasValue(*value, Path(bound->path).subspan(shared), monitorAt,
                            [](const json::Value &) { return true; });
        });
    };
    schema::detail::ContentsReader contents;
    for (const SchemaFile &schema : schemas) {
        for (std::size_t i = 0; i < schema.bindings.size(); ++i) {
            const schema::Binding &binding = schema.bindings[i];
            if ((isDeleted(binding.global) || isDeleted(binding.monitor)) &&
                contents.read(schema.catalog.options[i].value).hasCommand) {
                return true;
            }
        }
    }
    return false;
}

} // namespace hyprconfig::core
