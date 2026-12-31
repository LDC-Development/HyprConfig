#pragma once

#include "core/backupstore.h"
#include "core/bridge/operationbridge.h"
#include "core/filewatch.h"
#include "core/module.h"
#include "core/modulecall.h"
#include "core/outsidecall.h"
#include "core/outsidevalues.h"
#include "core/schemaloader.h"
#include "core/schemasyntax.h"
#include "core/targetstore.h"

#include <filesystem>
#include <utility>
#include <vector>

namespace hyprconfig::bridge {

// What a TargetBridge has once it reads and writes the files of its target.
struct TargetFiles
{
    // The arguments are those of core::TargetStore.
    TargetFiles(core::Module &module, const core::schema::SchemaFile &schema,
                core::schema::Version version, const std::filesystem::path &state,
                core::BackupStore::Clock clock)
        : store(module, schema, version, state, std::move(clock)), call(module), outside(module)
    {
    }

    core::TargetStore store;
    core::ModuleCall call;
    core::OutsideCall outside;
    std::vector<core::AskedOption> asked; // the options of its question
    // The target may still use older files: its last reload failed.
    bool notReloaded = false;
    core::FileWatch watch;
    OperationResultValue result; // of the operation that is running, as far as it is known
    std::vector<core::ChangedOption> changed; // by that operation
};

} // namespace hyprconfig::bridge
