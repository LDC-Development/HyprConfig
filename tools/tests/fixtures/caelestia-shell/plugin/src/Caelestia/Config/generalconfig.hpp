#pragma once

#include "common.hpp"

namespace caelestia::shell::config {

using Qt::StringLiterals::operator""_s;
using settings::vmap;
using util::i18n::mark;

class GeneralApps : public settings::ObjectNode {
    CONFIG_NODE(GeneralApps, settings::ObjectNode)

    CONFIG_PROPERTY(QStringList, terminal, { u"foot"_s })
};

class IdleTimeout : public settings::ObjectNode {
    CONFIG_NODE(IdleTimeout, settings::ObjectNode)

    CONFIG_PROPERTY(int, timeout, 300)
    CONFIG_PROPERTY(QVariant, idleAction, {}, .allowedTypes = settings::unionTypes<QString, QStringList>())
};
CONFIG_LIST_TYPE(IdleTimeout, IdleTimeoutList)

class GeneralConfig : public settings::ObjectNode {
    CONFIG_NODE(GeneralConfig, settings::ObjectNode)

    CONFIG_PROPERTY(QString, language, {})
    CONFIG_PROPERTY(qreal, volume, 1.0)
    CONFIG_SUBOBJECT(GeneralApps, apps)
    CONFIG_LIST(IdleTimeoutList, timeouts,
        DEFAULT_ARG({
            vmap({
                { u"timeout"_s, 180 },
                { u"idleAction"_s, mark(u"lock"_s) },
            }),
            vmap({
                { u"timeout"_s, 600 },
                { u"idleAction"_s, QStringList{ u"systemctl"_s, u"suspend"_s } },
            }),
        }))
    CONFIG_PROPERTY(QVariantMap, gameMode,
        vmap({
            { u"animations:enabled"_s, 0 },
            { u"general:gaps_in"_s, 0 },
        }))
};

} // namespace caelestia::shell::config
