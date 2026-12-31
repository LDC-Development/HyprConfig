#include "modules/hyprland/commandcalls.h"

#include "core/commandtext.h"

#include <cstddef>

namespace hyprconfig::modules::hyprland {

namespace {

namespace json = core::json;
using core::LuaText;

// The command of an item, or null. The core has checked it too, but that goes by the schema, and
// this does not.
const json::Value *commandOf(const json::Value &item)
{
    const json::Value *command = item.find(kCommandField);
    return command != nullptr && core::schema::isCommand(command->string()) ? command : nullptr;
}

} // namespace

std::optional<LuaText> runCommandCall(const json::Value &shortcut)
{
    const json::Value *command = commandOf(shortcut);
    if (command == nullptr) {
        return std::nullopt;
    }
    return LuaText().add("hl.dsp.exec_cmd(").add(*command).add(")");
}

std::vector<ItemCall> startupCalls(const json::Value &programs)
{
    std::vector<ItemCall> calls;
    for (std::size_t i = 0; i < programs.items().size(); ++i) {
        const json::Value &program = programs.items()[i];
        const json::Value *command = commandOf(program);
        if (command != nullptr && isTrue(program, "enabled")) {
            calls.push_back(
                {.text = LuaText().add("    hl.exec_cmd(").add(*command).add(")"), .item = i});
        }
    }
    return calls;
}

} // namespace hyprconfig::modules::hyprland
