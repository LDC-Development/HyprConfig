#pragma once

#include "core/backupstore.h"
#include "core/bridge/operationbridge.h"
#include "core/filewatch.h"
#include "core/module.h"
#include "core/modulecall.h"
#include "core/optionvalues.h"
#include "core/outsidecall.h"
#include "core/outsidevalues.h"
#include "core/schemaloader.h"
#include "core/schemasyntax.h"
#include "core/targetstore.h"
#include "core/trialcall.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <QDeadlineTimer>
#include <QTimer>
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
        : module(module), store(module, schema, version, state, std::move(clock)), call(module),
          outside(module), trial(module)
    {
    }

    // Why the target goes back to its files.
    enum class TakeBack : std::uint8_t
    {
        AfterTrial, // the trial is over, and the user did not keep it
        BeforeNext, // to try something else than what the user kept before
        Dropped,    // the user kept it, and then dropped the change
    };

    const core::Module &module;
    core::TargetStore store;
    core::ModuleCall call;
    core::OutsideCall outside;
    std::vector<core::AskedOption> asked; // the options of its question
    // The target may still use older files: its last reload failed.
    bool notReloaded = false;
    core::FileWatch watch;

    core::TrialCall trial;
    TakeBack takeBack = TakeBack::AfterTrial;
    bool tryFailed = false;  // the target did not take the changes
    bool stopTrying = false; // asked for before the target had answered
    QTimer countdown;        // while the user decides
    QDeadlineTimer keepUntil;
    // The changes that the user kept from a trial and that no file has yet, by option: the target
    // uses them. Null for one that resets the option.
    std::map<std::size_t, core::schema::SharedValue> kept;

    OperationResultValue result; // of the operation that is running, as far as it is known
    std::vector<core::ChangedOption> changed; // by that operation
};

} // namespace hyprconfig::bridge
