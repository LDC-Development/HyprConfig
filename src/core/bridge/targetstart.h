#pragma once

#include "core/module.h"
#include "core/versiondetect.h"

#include <filesystem>
#include <memory>

namespace hyprconfig::bridge {

class TargetBridge;

// Starts a target that is still Detecting (docs/contracts/ui-bridge.md §5.1): finds the installed
// version with `detector`, loads the target's schema files from its folder in `schemas`, and opens
// the user's files with the one for that version (TargetBridge::openFiles()). `schemas` is an
// absolute path; with any other, there are no schema files. `module` is that of the target and
// outlives it. `state` is the folder of the app's own state.
//
// It returns at once. The target changes later, from the event loop.
void startTarget(TargetBridge &target, std::unique_ptr<core::version::Detector> detector,
                 std::filesystem::path schemas, core::Module &module, std::filesystem::path state);

} // namespace hyprconfig::bridge
