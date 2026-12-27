#include "modules/hyprland/callfields.h"

namespace hyprconfig::modules::hyprland {

namespace json = core::json;

MadeValue valueFor(const CallField &field, const json::Value &item)
{
    if (field.make != nullptr) {
        return field.make(item);
    }
    const json::Value *value = item.find(field.field);
    return value != nullptr ? std::optional(value->clone()) : std::nullopt;
}

bool addFields(core::LuaFields &call, const json::Value &item, std::span<const CallField> fields)
{
    bool all = true;
    for (const CallField &field : fields) {
        if (const MadeValue value = valueFor(field, item)) {
            call.add(field.name, *value);
        } else {
            all = false;
        }
    }
    return all;
}

std::string_view textIn(const json::Value &item, std::string_view field)
{
    const json::Value *value = item.find(field);
    return value != nullptr ? value->string() : std::string_view();
}

bool isTrue(const json::Value &item, std::string_view field)
{
    const json::Value *value = item.find(field);
    return value != nullptr && value->boolean();
}

} // namespace hyprconfig::modules::hyprland
