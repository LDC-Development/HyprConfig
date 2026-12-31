#pragma once

#include "core/module.h"
#include "core/ownstate.h"
#include "core/schemacatalog.h"

#include <cstddef>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

// The commands that the user chose, in a file that HyprConfig writes (docs/contracts/ui-bridge.md
// §8.5): which ones a text of the file has, and which lines of it they are in.
namespace hyprconfig::core {

// A command, in one item of an option's list.
struct ChosenCommand
{
    std::size_t option = 0; // index in Catalog::options
    std::size_t item = 0;   // index in its list
    std::string command;
    bool onLockScreen = false; // Module::worksOnLockScreen()

    // Whether a yes of the user to this one is a yes to the other too: the same text for the same
    // option, and not on the lock screen unless this one is. Where the item is, or on which keys,
    // does not matter.
    [[nodiscard]] bool covers(const ChosenCommand &other) const
    {
        return option == other.option && command == other.command &&
               (onLockScreen || !other.onLockScreen);
    }

    friend bool operator==(const ChosenCommand &, const ChosenCommand &) = default;
};

struct WrittenCommand
{
    ChosenCommand command;
    // The lines of the text that are for its item (Module::itemsAt()). A command without any is
    // here too when the text would be another one without its item.
    std::vector<std::string> lines;
};

// Every command that the text of the file at `path` would have with these values, in their order.
// One that the module leaves out, such as that of an item that is turned off, is not among them.
[[nodiscard]] std::vector<WrittenCommand> writtenCommands(const Module &module,
                                                          const std::filesystem::path &path,
                                                          const RenderedValues &values,
                                                          const schema::Catalog &catalog);

// Those of the commands that `text`, a text of the same file, has too: all of their lines are in
// it, and one of these holds the command itself.
[[nodiscard]] std::vector<ChosenCommand> commandsAlsoIn(std::string_view text,
                                                        std::vector<WrittenCommand> commands);

} // namespace hyprconfig::core
