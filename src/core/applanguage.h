#pragma once

#include <QString>
#include <QStringList>

// The language of the app (docs/contracts/ui-bridge.md §12): one for the window's own texts and for
// those of the schemas, so that a page never mixes two.
namespace hyprconfig::core {

// The locales that the window's texts are translated to, such as "pt_BR": one for each file
// hyprconfig_<locale>.qm in `folder`, which is embedded in the app.
[[nodiscard]] QStringList windowLocales(const QString &folder);

// The first language that the user prefers and that the window has, as one of `windowLocales`.
// Empty for English, also when there is no other. `preferred` is QLocale::uiLanguages(): the best
// one first, such as "pt-BR" and then "pt".
[[nodiscard]] QString chooseLanguage(const QStringList &preferred,
                                     const QStringList &windowLocales);

} // namespace hyprconfig::core
