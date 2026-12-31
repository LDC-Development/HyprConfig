#pragma once

#include "core/issue.h"
#include "core/json.h"
#include "core/schemabindings.h"
#include "core/schemaloader.h"
#include "core/schemasyntax.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <variant>
#include <vector>

// Finding the migrations that apply to the user's files, and running those the user chose
// (docs/contracts/schema-format.md §11.3, docs/contracts/ui-bridge.md §11).
//
// Only trees change here. Asking the user, the backup and the writing are up to the caller.
// A migration never touches a command, but for a Remove that the user chose: loadSchemas() refuses
// the files of a target when one would (core/schemaloader.h).
namespace hyprconfig::core {

// The content of one file of a target.
struct FileTree
{
    std::string pathRoot; // of the locations stored in it
    std::string monitor;  // set when the locations have one file for each monitor, and empty if not
    json::Value tree;     // an object, empty when there is no file
};

// A migration that applies to at least one file.
struct FoundMigration
{
    std::size_t schema = 0;    // index in the schemas
    std::size_t migration = 0; // index in SchemaFile::migrations
    // The files that hold the old key, or the value to convert, as indexes, in order.
    std::vector<std::size_t> files;
    // Those of `files` where a Rename finds a value at the new key too. With any, the user has to
    // choose between the two.
    std::vector<std::size_t> conflicts;
};

// The migrations that apply to `files` as they are now, in the order they run in: by version, then
// as in `schemas` and in the file. Only those up to `installed` count. A migration that another one
// makes possible is found once that one has run.
//
// `schemas` are all the files of the target, from loadSchemas() with `locations`. When two of them
// have a migration with the same id, only the first that applies is found.
//
// So that nothing is lost or guessed, a migration does not apply (§11.3):
// - when the installed version still uses the old key: the schema for it has an option at that key,
//   inside it or around it, not deprecated, and what the file has there is valid for the option, or
//   some part of it is;
// - while another one that applies, and is no Remove, has its old key inside the old key of this
//   one, or at the same key when this one is a Remove. The other one goes first;
// - when it converts a value that is not of the converter's input type;
// - when the converted value is a number that a JSON file cannot hold exactly, or is not valid for
//   the option that the same schema stores at the new key;
// - when the file has something other than an object where the new path goes through.
[[nodiscard]] std::vector<FoundMigration>
findMigrations(std::span<const schema::SchemaFile> schemas, const schema::Locations &locations,
               schema::Version installed, std::span<const FileTree> files);

// What the user chose for a migration (ui-bridge §11).
enum class MigrationChoice : std::uint8_t
{
    Apply,   // without a conflict
    KeepNew, // with one: the new key keeps its value, and the old key goes
    UseOld,  // with one: the old value replaces the new one
};

struct ChosenMigration
{
    std::size_t found = 0; // index in what findMigrations() returned for the same arguments
    MigrationChoice choice = MigrationChoice::Apply;
};

// Runs the chosen migrations, in the order of findMigrations() whatever the order of `chosen`, and
// returns the files that changed. One that was not there comes back with only the new key: a Rename
// can lead to another file.
//
// A migration runs only on its FoundMigration::files, those the user was shown, and looks at each
// again first: one that ran before it can have changed something. What the user chose is about the
// values they were shown. A Remove deletes no other value. Between two values, the choice does not
// count when one of them is another by now, or was not there: both stay. The migration is then
// found again afterwards.
//
// Errors, and then nothing changes: NoSuchMigration, and BadChoice for a choice that does not fit
// the migration or a second one for the same migration.
[[nodiscard]] std::variant<std::vector<FileTree>, IssueCode>
applyMigrations(std::span<const schema::SchemaFile> schemas, const schema::Locations &locations,
                schema::Version installed, std::span<const FileTree> files,
                std::span<const ChosenMigration> chosen);

// Whether running a migration deletes a command: a Remove whose key holds one in one of its files,
// going by the options with `x-executes` of all the schemas (§11.3). The other arguments are those
// that findMigrations() got. Of an option that is only partly removed, any part counts.
[[nodiscard]] bool deletesCommand(std::span<const schema::SchemaFile> schemas,
                                  const schema::Locations &locations,
                                  std::span<const FileTree> files, const FoundMigration &found);

} // namespace hyprconfig::core
