#pragma once

#include "core/schemasyntax.h"
#include "core/versiondetect.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

// Chooses the schema file for a detected version (docs/contracts/schema-format.md §11.1,
// docs/contracts/ui-bridge.md §5.2). Pure: it reads only its arguments. The loader gives it the
// version ranges of a target's schema files and loads the one it picks.
namespace hyprconfig::core::version {

// The states of schema contract §11.1.
enum class VersionState : std::uint8_t
{
    Exact,       // a file's range contains the version
    Untested,    // newer than every range, or in a gap: the newest file whose min is at most
                 // the version is used
    Unsupported, // no file is used
};

// Why the state is Unsupported (ui-bridge §5.2, Target.UnsupportedReason).
enum class UnsupportedReason : std::uint8_t
{
    None,
    NotInstalled,    // the target's program is not installed
    NotDetected,     // installed, but the version could not be read
    TooOld,          // older than every schema file
    NoSchema,        // the target has no schema files at all
    OldConfigFormat, // a file describes the version, but not the configuration the target uses
};

struct SchemaChoice
{
    VersionState state = VersionState::Unsupported;
    UnsupportedReason reason = UnsupportedReason::NoSchema;
    // The index into `ranges` of the chosen file. Set exactly when the state is not
    // Unsupported.
    std::optional<std::size_t> index;
};

// The choice for `detected` among files with the version ranges `ranges`, in any order.
// The reasons are checked in this order: NotInstalled, NotDetected, NoSchema, then the ranges, and
// OldConfigFormat last: a version that is too old has to be updated first, whatever it uses.
// Ranges should not overlap (CI checks the shipped schemas, §11.1). If some do anyway, the
// range with the greatest min among those that contain the version wins, so the choice never
// depends on the order of `ranges`; two equal ranges give the first one.
[[nodiscard]] SchemaChoice chooseSchema(const Result &detected,
                                        std::span<const schema::VersionRange> ranges);

} // namespace hyprconfig::core::version
