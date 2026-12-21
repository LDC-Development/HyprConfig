#pragma once

#include "settings/macros.hpp"

#define CONFIG_NODE SETTINGS_NODE
#define CONFIG_PROPERTY SETTINGS_PROPERTY
#define CONFIG_LIST(Type, name, defaultVal, ...)                                                                       \
    SETTINGS_LIST(caelestia::shell::config::Type, name, DEFAULT_ARG(defaultVal), __VA_ARGS__)

namespace caelestia::shell::config {

class ListEntry : public settings::ObjectNode {
    CONFIG_NODE(ListEntry, settings::ObjectNode)

    CONFIG_PROPERTY(QString, id, {})
    CONFIG_PROPERTY(bool, enabled, true)
};
CONFIG_LIST_TYPE(ListEntry, EntryList)

} // namespace caelestia::shell::config

#define LIST_ENTRY(id, enabled)                                                                                        \
    caelestia::shell::settings::vmap({                                                                                 \
        { u"id"_s, QStringLiteral(#id) },                                                                              \
        { u"enabled"_s, enabled },                                                                                     \
    })
