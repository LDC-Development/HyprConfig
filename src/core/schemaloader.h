#pragma once

#include "core/issue.h"
#include "core/json.h"
#include "core/scalarschema.h"
#include "core/schemabindings.h"
#include "core/schemacatalog.h"
#include "core/schemamigrations.h"
#include "core/schematranslation.h"

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

// Loading the schema files of a target and their translations (docs/contracts/schema-format.md §2
// and §10). This is the only way the rest of the app gets them: a file is read whole and passes
// every rule, or none of it is used (§13, rule 1).
//
// Not here: which of a target's files describes the installed version (§11.1), and which language
// the user wants.
namespace hyprconfig::core::schema {

// A schema file that passed every rule. Made only by parseSchemaFile().
struct SchemaFile
{
    Catalog catalog;
    std::vector<Binding> bindings; // one per option, in the order of catalog.options
    // In file order. Those of a file from loadSchemas() leave the commands of all the target's
    // files alone; from parseSchemaFile() only those of its own (§11.3).
    std::vector<Migration> migrations;
};

// A rule of the contract that a schema or translation file breaks.
struct DocumentError
{
    SchemaErrorCode code = SchemaErrorCode::NotAnObject;
    std::optional<IssueCode> valueIssue; // as in SchemaError

    // The place, as a JSON pointer: "/options/panel.height/minimum". Empty for the whole document.
    // Safe to print: only ASCII letters, digits and `_ . $ : { } - / #`. A key with anything else
    // in it is given by its position, "#3" for the fourth member.
    std::string where;
};

// Why a file cannot be used. None of them holds text from the file, but for the keys in
// DocumentError::where.
using FileError = std::variant<json::ReadError, json::ParseError, DocumentError>;

// Reads the bytes of a schema file: the limits, the JSON, the catalog, the bindings and the
// migrations, in this order. The error is the first problem found, never a ReadError.
//
// `target` is the name of the folder the file is in, and `locations` are those of the target's
// module. The places in the result are indexes into `locations`.
[[nodiscard]] std::variant<SchemaFile, FileError>
parseSchemaFile(std::string_view bytes, std::string_view target, const Locations &locations);

// Reads the bytes of a translation file, whose name is `locale` and ".json". The error is the first
// problem found, never a ReadError.
[[nodiscard]] std::variant<Translation, FileError> parseTranslationFile(std::string_view bytes,
                                                                        std::string_view locale);

struct LoadError
{
    // The file in the target's folder, such as "2.6.json" or "i18n/pt_BR.json"; empty when the
    // folder itself cannot be read. It has only ASCII letters, digits and `. _ - /`.
    std::string file;
    FileError error;
};

// Loads every schema file of a target, from the folder `target` of `root`, in the order of their
// versions. No two ranges overlap (§11.1).
//
// One bad file refuses the whole target. Its versions are unknown, so leaving it out could make an
// older file describe a version it knows nothing about, and its migrations and commands would be
// missing from the others' (§11.3). The error is about the first bad file, by name; for two files
// that overlap, about the one with the later versions; and for a migration that would change a
// command of another file, about the one with the migration.
//
// A schema file is named as the checker (tools/check_schemas.py) wants it: a digit, then ASCII
// letters, digits, `.`, `_` or `-`, then ".json". Anything else in the folder is left alone. The
// result is empty when there is no such file, no such folder, or `target` is not an id (§3), which
// is checked before it becomes part of a path.
[[nodiscard]] std::variant<std::vector<SchemaFile>, LoadError>
loadSchemas(const std::filesystem::path &root, std::string_view target, const Locations &locations);

// Loads the translation of a target for one locale, from "i18n/<locale>.json" in the folder
// `target` of `root`. It goes with every schema file of the target (§10).
//
// The result is empty, which stands for English, when there is no such file, or when `target` is
// not an id or `locale` not the name of a locale: both are checked before they become part of a
// path. After an error the target still works, in English.
[[nodiscard]] std::variant<Translation, LoadError>
loadTranslation(const std::filesystem::path &root, std::string_view target,
                std::string_view locale);

} // namespace hyprconfig::core::schema
