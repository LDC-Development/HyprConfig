#pragma once

#include <qfont.h>

#include "common.hpp"

namespace caelestia::shell::config {

using Qt::StringLiterals::operator""_s;

namespace detail {

struct FontConfig {
    QString family = {};
    int size;
    int weight = QFont::Normal;
    bool italic = false;
    QVariantMap vaxes = { { u"ROND"_s, 25 } };
};

} // namespace detail

#define ARG(...) __VA_ARGS__
#define FONT(...) detail::FontConfig __VA_ARGS__
#define FONT_CONFIG(Style, Size, props)                                                                                \
    class FontConfig##Style##Size : public settings::ObjectNode {                                                      \
        CONFIG_PROPERTY(int, size, ARG(props).size)                                                                    \
    };
#define FONT_STYLE(Style, family_, large_, medium_, small_)                                                            \
    FONT_CONFIG(Style, Large, ARG(large_))

FONT_STYLE(Body, u"Sans"_s,
    FONT({ .size = 16, .weight = QFont::Medium }),
    FONT({ .size = 14 }),
    FONT({ .size = 12, .vaxes = {} })
)

FONT_CONFIG(Icon, Large, FONT({ .size = static_cast<int>(32 / 1.33) }))

class FontStyleIcon : public settings::ObjectNode {
    CONFIG_NODE(FontStyleIcon, settings::ObjectNode)

    CONFIG_PROPERTY(QString, family, u"Material Symbols Rounded"_s)
    CONFIG_SUBOBJECT(FontConfigIconLarge, large)
};

class AppearanceFont : public settings::ObjectNode {
    CONFIG_NODE(AppearanceFont, settings::ObjectNode)

    CONFIG_PROPERTY(qreal, scale, 1)
    CONFIG_SUBOBJECT(FontStyleBody, body)
    CONFIG_SUBOBJECT(FontStyleIcon, icon)
    CONFIG_PROPERTY(QString, clock, u"Rubik"_s)
};

class AppearanceConfig : public settings::ObjectNode {
    CONFIG_NODE(AppearanceConfig, settings::ObjectNode)

    CONFIG_SUBOBJECT(AppearanceFont, font)
};

#undef FONT
#undef FONT_CONFIG
#undef FONT_STYLE

} // namespace caelestia::shell::config
