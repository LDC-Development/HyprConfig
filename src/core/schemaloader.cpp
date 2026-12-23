#include "core/schemaloader.h"

#include "core/characters.h"
#include "core/schemastorage.h"
#include "core/schemasyntax.h"

#include <algorithm>
#include <cstddef>
#include <system_error>
#include <utility>

namespace hyprconfig::core::schema {

namespace {

// The longest key DocumentError::where shows as it is.
constexpr std::size_t kMaxShownKey = 128;

// Whether `text` has only ASCII letters, digits and the characters of `others`.
bool hasOnly(std::string_view text, std::string_view others)
{
    return std::ranges::all_of(text, [others](char c) {
        return detail::isLetter(c) || detail::isDigit(c) ||
               others.find(c) != std::string_view::npos;
    });
}

bool isPlainKey(std::string_view key)
{
    return !key.empty() && key.size() <= kMaxShownKey && hasOnly(key, "_.$:{}-");
}

bool isSchemaFileName(std::string_view name)
{
    return name.ends_with(".json") && detail::isDigit(name.front()) && hasOnly(name, "._-");
}

// `failure` with its place spelled out, since its indexes mean nothing without the document.
DocumentError describe(const json::Value &document, const SchemaError &failure)
{
    std::vector<std::size_t> steps = failure.path;
    if (failure.member != kNoMember) {
        steps.push_back(failure.member);
    }
    std::string where;
    const json::Value *value = &document;
    for (const std::size_t step : steps) {
        where += '/';
        if (value->kind() == json::Kind::Array) {
            where += std::to_string(step);
            value = &value->items()[step];
        } else {
            const json::Member &member = value->members()[step];
            where += isPlainKey(member.key) ? member.key : '#' + std::to_string(step);
            value = &member.value;
        }
    }
    return {.code = failure.code, .valueIssue = failure.valueIssue, .where = std::move(where)};
}

// The names of the schema files in `folder`, sorted; none when there is no such folder.
std::variant<std::vector<std::string>, json::ReadError>
schemaFileNames(const std::filesystem::path &folder)
{
    std::vector<std::string> names;
    std::error_code failure;
    std::filesystem::directory_iterator entry(folder, failure);
    if (failure == std::errc::no_such_file_or_directory) {
        return names;
    }
    while (!failure && entry != std::filesystem::directory_iterator{}) {
        std::string name = entry->path().filename().string();
        if (isSchemaFileName(name)) {
            names.push_back(std::move(name));
        }
        entry.increment(failure);
    }
    if (failure) {
        return json::ReadError{json::ReadErrorCode::ReadFailed};
    }
    std::ranges::sort(names);
    return names;
}

// A file of a target, and its name.
struct Loaded
{
    std::string name;
    SchemaFile file;
};

// The first migration that would change a command of any of the files (§11.3), if there is one.
// parseSchemaFile() has compared each file with itself, but an older or a newer one may have a
// command where this one has none.
std::optional<LoadError> findChangedCommand(const std::vector<Loaded> &files,
                                            const Locations &locations)
{
    detail::CommandPlaces commands(locations);
    for (const Loaded &one : files) {
        commands.add(one.file.catalog, one.file.bindings);
    }
    for (const Loaded &one : files) {
        const std::vector<Migration> &all = one.file.migrations;
        for (std::size_t i = 0; i < all.size(); ++i) {
            if (!commands.allow(all[i])) {
                return LoadError{
                    .file = one.name,
                    .error =
                        DocumentError{
                            .code = SchemaErrorCode::ChangesCommand,
                            .valueIssue = std::nullopt,
                            .where = "/storage/migrations/" + std::to_string(i),
                        },
                };
            }
        }
    }
    return std::nullopt;
}

std::variant<SchemaFile, FileError> loadFile(const std::filesystem::path &path,
                                             std::string_view target, const Locations &locations)
{
    const auto bytes = json::readFile(path, json::schemaFileLimits.maxBytes);
    if (const auto *failure = std::get_if<json::ReadError>(&bytes)) {
        return FileError(*failure);
    }
    return parseSchemaFile(std::get<std::string>(bytes), target, locations);
}

} // namespace

std::variant<SchemaFile, FileError> parseSchemaFile(std::string_view bytes, std::string_view target,
                                                    const Locations &locations)
{
    const auto parsed = json::parse(bytes, json::schemaFileLimits);
    if (const auto *failure = std::get_if<json::ParseError>(&parsed)) {
        return FileError(*failure);
    }
    const auto &document = std::get<json::Value>(parsed);

    auto catalog = parseCatalog(document);
    if (const auto *failure = std::get_if<SchemaError>(&catalog)) {
        return FileError(describe(document, *failure));
    }
    // Before the bindings: `locations` are those of the module of `target`.
    auto &options = std::get<Catalog>(catalog);
    if (options.target != target) {
        return FileError(DocumentError{
            .code = SchemaErrorCode::WrongTarget,
            .valueIssue = std::nullopt,
            .where = "/target",
        });
    }
    auto bindings = parseBindings(document, options, locations);
    if (const auto *failure = std::get_if<SchemaError>(&bindings)) {
        return FileError(describe(document, *failure));
    }
    auto &places = std::get<std::vector<Binding>>(bindings);
    auto migrations = parseMigrations(document, options, places, locations);
    if (const auto *failure = std::get_if<SchemaError>(&migrations)) {
        return FileError(describe(document, *failure));
    }
    return SchemaFile{
        .catalog = std::move(options),
        .bindings = std::move(places),
        .migrations = std::move(std::get<std::vector<Migration>>(migrations)),
    };
}

std::variant<std::vector<SchemaFile>, LoadError>
loadSchemas(const std::filesystem::path &root, std::string_view target, const Locations &locations)
{
    if (!isId(target)) {
        return std::vector<SchemaFile>{};
    }
    const std::filesystem::path folder = root / target;
    const auto listed = schemaFileNames(folder);
    if (const auto *failure = std::get_if<json::ReadError>(&listed)) {
        return LoadError{.file = {}, .error = *failure};
    }

    std::vector<Loaded> loaded;
    for (const std::string &name : std::get<std::vector<std::string>>(listed)) {
        auto file = loadFile(folder / name, target, locations);
        if (auto *failure = std::get_if<FileError>(&file)) {
            return LoadError{.file = name, .error = std::move(*failure)};
        }
        loaded.push_back({.name = name, .file = std::move(std::get<SchemaFile>(file))});
    }
    std::ranges::stable_sort(loaded, {},
                             [](const Loaded &one) { return one.file.catalog.versions.min(); });

    if (auto failure = findChangedCommand(loaded, locations)) {
        return std::move(*failure);
    }

    std::vector<SchemaFile> files;
    files.reserve(loaded.size());
    for (Loaded &next : loaded) {
        if (!files.empty()) {
            const std::optional<Version> end = files.back().catalog.versions.max();
            if (!end || *end > next.file.catalog.versions.min()) {
                return LoadError{
                    .file = std::move(next.name),
                    .error =
                        DocumentError{
                            .code = SchemaErrorCode::OverlappingVersions,
                            .valueIssue = std::nullopt,
                            .where = "/versions",
                        },
                };
            }
        }
        files.push_back(std::move(next.file));
    }
    return files;
}

std::variant<Translation, FileError> parseTranslationFile(std::string_view bytes,
                                                          std::string_view locale)
{
    const auto parsed = json::parse(bytes, json::translationFileLimits);
    if (const auto *failure = std::get_if<json::ParseError>(&parsed)) {
        return FileError(*failure);
    }
    const auto &document = std::get<json::Value>(parsed);
    auto translation = parseTranslation(document, locale);
    if (const auto *failure = std::get_if<SchemaError>(&translation)) {
        return FileError(describe(document, *failure));
    }
    return std::move(std::get<Translation>(translation));
}

std::variant<Translation, LoadError>
loadTranslation(const std::filesystem::path &root, std::string_view target, std::string_view locale)
{
    if (!isId(target) || !isLocale(locale)) {
        return Translation{};
    }
    std::string file = "i18n/" + std::string(locale) + ".json";
    const auto bytes = json::readFile(root / target / file, json::translationFileLimits.maxBytes);
    if (const auto *failure = std::get_if<json::ReadError>(&bytes)) {
        if (failure->code == json::ReadErrorCode::NotFound) {
            return Translation{};
        }
        return LoadError{.file = std::move(file), .error = *failure};
    }
    auto read = parseTranslationFile(std::get<std::string>(bytes), locale);
    if (auto *failure = std::get_if<FileError>(&read)) {
        return LoadError{.file = std::move(file), .error = std::move(*failure)};
    }
    return std::move(std::get<Translation>(read));
}

} // namespace hyprconfig::core::schema
