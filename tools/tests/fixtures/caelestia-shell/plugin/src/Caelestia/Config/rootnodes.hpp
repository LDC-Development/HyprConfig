#pragma once

#include "appearanceconfig.hpp"
#include "barconfig.hpp"
#include "generalconfig.hpp"
#include "userpaths.hpp"

namespace caelestia::shell::config {

class AppearanceTokens;

class ConfigRoot : public settings::RootNode {
    CONFIG_NODE_NO_CTOR(ConfigRoot, settings::RootNode)
    QML_ANONYMOUS

    CONFIG_PROPERTY(bool, enabled, true)
    CONFIG_SUBOBJECT(AppearanceConfig, appearance)
    CONFIG_SUBOBJECT(BarConfig, bar)
    CONFIG_GLOBAL_SUBOBJECT(GeneralConfig, general)
    CONFIG_SUBOBJECT(UserPaths, paths)

public:
    explicit ConfigRoot(const QString& path, ConfigRoot* fallback = nullptr, QObject* parent = nullptr);
};

// Not reachable from ConfigRoot: its default uses a function the script does not know,
// which must not stop the draft.
class TokensRoot : public settings::RootNode {
    CONFIG_NODE_NO_CTOR(TokensRoot, settings::RootNode)

    CONFIG_PROPERTY(qreal, curve, someRuntimeFunction(3))
};

} // namespace caelestia::shell::config
