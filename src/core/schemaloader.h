#pragma once

#include "core/issue.h"
#include "core/json.h"
#include "core/scalarschema.h"
#include "core/schemabindings.h"
#include "core/schemacatalog.h"
#include "core/schemamigrations.h"

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

// Loading the schema files of a target (docs/contracts/schema-format.md §2). This is the only way
// the rest of the app gets a schema: a file is read whole and passes every rule, or none of it is
// used (§13, rule 1).
//
// Not here: translations, and which of a target's files describes the installed version (§11.1).
namespace hyprconfig::core::schema {

// A schema file that passed every rule. Made only by parseSchemaFile().
struct SchemaFile
{
    Catalog catalog;
    std::vector<Binding> bindings;     // one per option, in the order of catalog.options
    std::vector<Migration> migrations; // in file order
};

// A rule of the contract that a schema file breaks.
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

struct LoadError
{
    // The file's name in the target's folder, such as "2.6.json"; empty when the folder itself
    // cannot be read. It has only ASCII letters, digits and `. _ -`.
    std::string file;
    FileError error;
};

// Loads every schema file of a target, from the folder `target` of `root`, in the order of their
// versions. No two ranges overlap (§11.1).
//
// One bad file refuses the whole target. Its versions are unknown, so leaving it out could make an
// older file describe a version it knows nothing about. The error is about the first bad file, by
// name; for two files that overlap, about the one with the later versions.
//
// A schema file is named as the checker (tools/check_schemas.py) wants it: a digit, then ASCII
// letters, digits, `.`, `_` or `-`, then ".json". Anything else in the folder is left alone. The
// result is empty when there is no such file, no such folder, or `target` is not an id (§3), which
// is checked before it becomes part of a path.
[[nodiscard]] std::variant<std::vector<SchemaFile>, LoadError>
loadSchemas(const std::filesystem::path &root, std::string_view target, const Locations &locations);

} // namespace hyprconfig::core::schema
