#pragma once

#include "core/appplaces.h"
#include "core/module.h"
#include "core/versiondetect.h"

#include <memory>
#include <QString>
#include <vector>

namespace hyprconfig::bridge {

class TargetBridge;

// A target that is still Detecting (docs/contracts/ui-bridge.md §5.1), and how to start it.
struct StartingTarget
{
    TargetBridge *target = nullptr;
    core::Module *module = nullptr; // that of the target; outlives it
    std::unique_ptr<core::version::Detector> detector;
};

// Starts all the targets of the app. First it checks their modules together (checkModules()). The
// target of one that breaks a rule is Failed at once, and nothing of it is read or written.
//
// For the others, it finds the installed version, loads the target's schema files from its folder
// in `places.schemas`, and opens the user's files with the one for that version
// (TargetBridge::openFiles()). `places.schemas` is an absolute path; with any other, there are no
// schema files. This returns at once, and the target changes later, from the event loop.
//
// The texts of the schemas are in `language`, that of core::chooseLanguage(). A target that has no
// translation to it, or one that is not valid, keeps the English ones.
void startTargets(std::vector<StartingTarget> targets, const core::AppPlaces &places,
                  const QString &language = {});

} // namespace hyprconfig::bridge
