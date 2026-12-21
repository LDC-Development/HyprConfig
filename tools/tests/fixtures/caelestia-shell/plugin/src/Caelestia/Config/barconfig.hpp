#pragma once

#include "common.hpp"
#include "enums.hpp"

namespace caelestia::shell::config {

using Qt::StringLiterals::operator""_s;

/* The bar's clock. A block comment with a "quote" and 'apostrophe'. */
class BarClock : public settings::ObjectNode {
    CONFIG_NODE(BarClock, settings::ObjectNode)

    CONFIG_PROPERTY(bool, showSeconds, false) // don't show seconds by default
    CONFIG_GLOBAL_ENUM_PROPERTY(ClockFormat, format, ClockFormat::Auto)
};

class BarConfig : public settings::ObjectNode {
    CONFIG_NODE(BarConfig, settings::ObjectNode)

    CONFIG_PROPERTY(bool, persistent, true)
    CONFIG_PROPERTY(int, size, 40)
    CONFIG_PROPERTY(int, offset, -4)
    CONFIG_PROPERTY(int, outOfRange, 500)
    CONFIG_PROPERTY(int, disputed, 5)
    CONFIG_PROPERTY(qreal, opacity, 0.85)
    CONFIG_ENUM_PROPERTY(Display, display, Display::Shapes)
    CONFIG_PROPERTY(QString, label, u"a // not a comment"_s)
    CONFIG_PROPERTY(QString, escaped, u"tab\there é"_s)
    CONFIG_PROPERTY(QString, broken, someRuntimeFunction())
    CONFIG_GLOBAL_PROPERTY(QStringList, hiddenIcons, DEFAULT_ARG({ u"one"_s, u"two"_s, }))
    CONFIG_SUBOBJECT(BarClock, clock)
    CONFIG_LIST(EntryList, entries,
        DEFAULT_ARG({
            LIST_ENTRY(logo, true),
            LIST_ENTRY(spacer, true),
            LIST_ENTRY(spacer, false),
        }))
};

} // namespace caelestia::shell::config
