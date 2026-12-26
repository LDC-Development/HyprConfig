#include "core/applanguage.h"

#include <QDir>

namespace hyprconfig::core {

QStringList windowLocales(const QString &folder)
{
    const auto before = QStringLiteral("hyprconfig_");
    const auto after = QStringLiteral(".qm");
    QStringList locales;
    for (const QString &name :
         QDir(folder).entryList({before + u'*' + after}, QDir::Files, QDir::Name)) {
        locales.append(name.sliced(before.size()).chopped(after.size()));
    }
    return locales;
}

QString chooseLanguage(const QStringList &preferred, const QStringList &windowLocales)
{
    for (const QString &tag : preferred) {
        QString locale = tag;
        locale.replace(u'-', u'_');
        // The texts in the code are English, whatever the country.
        if (locale == u"en" || locale.startsWith(u"en_")) {
            return {};
        }
        if (windowLocales.contains(locale)) {
            return locale;
        }
    }
    return {};
}

} // namespace hyprconfig::core
