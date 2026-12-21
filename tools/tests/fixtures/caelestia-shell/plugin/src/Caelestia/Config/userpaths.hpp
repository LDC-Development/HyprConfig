#pragma once

#include <qstandardpaths.h>

#include "common.hpp"

namespace caelestia::shell::config {

using Qt::StringLiterals::operator""_s;

class UserPaths : public settings::ObjectNode {
    CONFIG_NODE(UserPaths, settings::ObjectNode)

    CONFIG_GLOBAL_PROPERTY(
        QString, wallpaperDir, QStandardPaths::writableLocation(QStandardPaths::PicturesLocation) + u"/Wallpapers"_s)
    CONFIG_PROPERTY(QString, sessionGif, u"root:/assets/session.gif"_s)
};

} // namespace caelestia::shell::config
