#include "core/ownstate.h"

#include "core/chosencommand.h"
#include "core/groupfields.h"
#include "core/jsonwriter.h"
#include "core/optionrules.h"
#include "core/storedcolor.h"
#include "core/targetfile.h"
#include "core/valuecheck.h"
#include "core/valueedit.h"
#include "core/valueschema.h"

#include <algorithm>
#include <QByteArray>
#include <QByteArrayView>
#include <QCryptographicHash>
#include <utility>

namespace hyprconfig::core {

namespace {

constexpr std::int64_t kFormat = 1;

// Whether every field in `value`, at any depth, is one that the schema lists.
// NOLINTNEXTLINE(misc-no-recursion): bounded by the schema's nesting limit.
bool hasOnlyKnownFields(const schema::ValueSchema &schema, const json::Value &value)
{
    using Kind = schema::ValueSchema::Kind;
    const schema::ValueSchema &shape = schema::resolved(schema);
    if (shape.kind == Kind::List) {
        // NOLINTNEXTLINE(misc-no-recursion): bounded by the schema's nesting limit.
        return std::ranges::all_of(value.items(), [&shape](const json::Value &item) {
            return hasOnlyKnownFields(*shape.items, item);
        });
    }
    // NOLINTNEXTLINE(misc-no-recursion): bounded by the schema's nesting limit.
    return std::ranges::all_of(value.members(), [&shape](const json::Member &member) {
        if (shape.kind == Kind::Map) {
            return hasOnlyKnownFields(*shape.entries, member.value);
        }
        const schema::Field *field = shape.findField(member.key);
        return field != nullptr && hasOnlyKnownFields(*field->schema, member.value);
    });
}

} // namespace

std::string textHashOf(std::string_view text)
{
    const QByteArrayView bytes(text.data(), static_cast<qsizetype>(text.size()));
    return QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex().toStdString();
}

std::variant<OwnState, OwnStateProblem> readOwnState(const std::filesystem::path &path)
{
    const auto read = json::readFile(path, configFileLimits.maxBytes);
    if (const auto *error = std::get_if<json::ReadError>(&read)) {
        return error->code == json::ReadErrorCode::NotFound ? OwnStateProblem::Missing
                                                            : OwnStateProblem::Unreadable;
    }
    const auto parsed = json::parse(std::get<std::string>(read), configFileLimits);
    const auto *root = std::get_if<json::Value>(&parsed);
    if (root == nullptr) {
        return OwnStateProblem::Unreadable;
    }
    const json::Value *format = root->find("format");
    const json::Value *hash = root->find("sha256");
    const json::Value *values = root->find("values");
    if (format == nullptr || format->integer() != kFormat || hash == nullptr ||
        hash->kind() != json::Kind::String || values == nullptr ||
        values->kind() != json::Kind::Object) {
        return OwnStateProblem::Unreadable;
    }
    return OwnState{.textHash = std::string(hash->string()), .values = values->clone()};
}

std::optional<std::string> ownStateBytes(std::string_view text, const json::Value &values)
{
    std::vector<json::Member> members;
    members.reserve(3);
    members.push_back({.key = "format", .value = json::Value::fromInteger(kFormat)});
    members.push_back({.key = "sha256", .value = json::Value::fromString(textHashOf(text))});
    members.push_back({.key = "values", .value = values.clone()});
    const auto root = json::Value::fromMembers(std::move(members));
    return root.has_value() ? json::write(*root, configFileLimits) : std::nullopt;
}

RenderedValues valuesToRender(const schema::SchemaFile &schema, const schema::Locations &locations,
                              schema::Version version, std::string_view pathRoot,
                              const json::Value &values, std::string_view monitor)
{
    RenderedValues result;
    const FileValues read = readValues(schema, locations, pathRoot, values, monitor);
    for (const schema::SavedValue &saved : read.values) {
        const schema::Option &option = schema.catalog.options[saved.option];
        const schema::Binding &binding = schema.bindings[saved.option];
        const auto &place = saved.monitor.empty() ? binding.global : binding.monitor;
        if (!place.has_value() || !existsIn(option, version) ||
            !isRendered(option.value, saved.value)) {
            continue;
        }
        const json::Value ready = place->joins
                                      ? schema::withCountingFields(option.value, saved.value)
                                      : saved.value.clone();
        StoredValue stored{
            .location = place->location,
            .path = place->path,
            .monitorAt = place->monitorAt,
            .value = schema::writeColors(option.value, ready, binding.colors, nullptr),
        };
        if (stored.monitorAt.has_value()) {
            stored.path[*stored.monitorAt] = saved.monitor;
        }
        if (const schema::Field *command = schema::commandField(option.value)) {
            stored.commandField = command->name;
        }
        result.values.push_back(std::move(stored));
        result.options.push_back(saved.option);
    }
    return result;
}

bool isRendered(const schema::ValueSchema &schema, const json::Value &value)
{
    return schema::validateValue(schema, value).empty() && hasOnlyKnownFields(schema, value) &&
           schema::sameCommands(schema, nullptr, &value);
}

} // namespace hyprconfig::core
