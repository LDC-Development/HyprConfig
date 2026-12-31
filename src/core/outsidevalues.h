#pragma once

#include "core/module.h"
#include "core/optionvalues.h"
#include "core/schemaloader.h"
#include "core/schemasyntax.h"

#include <cstddef>
#include <vector>

// The values that are set outside HyprConfig, between the options of a schema and the module that
// asks the target for them (docs/contracts/module-interface.md §5.3, docs/contracts/ui-bridge.md
// §6.8).
namespace hyprconfig::core {

// What is known before the target answers: nothing, but for the options in a location that joins.
[[nodiscard]] std::vector<schema::OutsideValue>
outsideBeforeAnswer(const schema::SchemaFile &schema);

struct AskedOption
{
    std::size_t index = 0; // in Catalog::options
    // At the time of the question:
    bool wasSaved = false;  // whether HyprConfig had a value for it
    bool wasInFile = false; // and wrote it: a value that is not valid stays out of the file
};

// The options to ask about: those that `version` has and that can be set for the global scope.
struct OutsideOptions
{
    std::vector<AskedOption> asked;
    std::vector<OutsideQuestion::Option> question; // the same ones. They point into the schema
};

[[nodiscard]] OutsideOptions outsideOptions(const schema::SchemaFile &schema,
                                            const schema::OptionValues &values,
                                            schema::Version version);
OutsideOptions outsideOptions(const schema::SchemaFile &&schema, const schema::OptionValues &values,
                              schema::Version version) = delete;

struct OutsideReading
{
    std::vector<schema::OutsideValue> values;    // one for each option of the catalog
    std::vector<InputDevice> inputDevices;       // those that the format takes
    std::vector<GlobalShortcut> globalShortcuts; // those that the format takes
    // The target knows none of the options that HyprConfig's file sets as set, so the user's config
    // does not load that file.
    bool ownFileNotLoaded = false;
};

// What an answer says, with every value checked against the schema: one that is not valid is
// unknown, like everything that the answer leaves out. `values` has what the files set now. Another
// program can change them after the question, so an option that they set then or now is unknown.
//
// For an option in a location that joins, the value is what is set elsewhere: the things that the
// program lists, each with only the fields that are valid, but for those that come from
// HyprConfig's own file. `module` says which of these the program lists (Module::isListed()).
[[nodiscard]] OutsideReading readOutside(const Module &module, const schema::SchemaFile &schema,
                                         const schema::OptionValues &values,
                                         const std::vector<AskedOption> &asked,
                                         const OutsideAnswer &answer);

} // namespace hyprconfig::core
