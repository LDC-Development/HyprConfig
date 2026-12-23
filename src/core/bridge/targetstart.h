#pragma once

#include "core/schemabindings.h"
#include "core/versiondetect.h"

#include <filesystem>
#include <memory>

namespace hyprconfig::bridge {

class TargetBridge;

// Starts a target that is still Detecting (docs/contracts/ui-bridge.md §5.1): finds the installed
// version with `detector`, loads the target's schema files from its folder in `schemas`, and shows
// the options of the one for that version. `schemas` is an absolute path; with any other, there are
// no schema files. `locations` are those of the target's module.
//
// It returns at once. The target changes later, from the event loop. Nothing reads the user's files
// yet, so no option has a value of its own.
void startTarget(TargetBridge &target, std::unique_ptr<core::version::Detector> detector,
                 std::filesystem::path schemas, core::schema::Locations locations);

} // namespace hyprconfig::bridge
