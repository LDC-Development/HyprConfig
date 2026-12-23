#include "core/bridge/corebridge.h"

#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QtQml/qqmlextensionplugin.h>
#include <QTranslator>

Q_IMPORT_QML_PLUGIN(HyprConfig_CorePlugin)
Q_IMPORT_QML_PLUGIN(HyprConfig_ControlsPlugin)
Q_IMPORT_QML_PLUGIN(HyprConfig_WindowPlugin)

int main(int argc, char *argv[])
{
    QGuiApplication app(argc, argv);
    QGuiApplication::setApplicationName(QStringLiteral("HyprConfig"));
    QGuiApplication::setApplicationVersion(QStringLiteral("0.1.0"));

    // Keep the style the user picked (QT_QUICK_CONTROLS_STYLE, qtquickcontrols2.conf or the
    // platform theme). Only when none is set, fall back to Fusion (docs/ui-design.md).
    if (QQuickStyle::name().isEmpty()) {
        QQuickStyle::setStyle(QStringLiteral("Fusion"));
    }

    // The English singular and plural of the counted texts (docs/ui-design.md §13). Always loaded,
    // whatever the system's language is: the texts in the QML files are English too.
    QTranslator english;
    if (english.load(QStringLiteral(":/i18n/hyprconfig_en.qm"))) {
        QCoreApplication::installTranslator(&english);
    } else {
        qWarning("The English plurals are missing from the app.");
    }

    // What QML gets as `Core` (docs/contracts/ui-bridge.md §2.1). No module is part of the app yet,
    // so it has no target. Made before the engine, so it is also deleted after it.
    const hyprconfig::bridge::CoreBridge core({});

    QQmlApplicationEngine engine;
    QObject::connect(
        &engine, &QQmlApplicationEngine::objectCreationFailed, &app,
        [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);

    engine.loadFromModule(QStringLiteral("HyprConfig"), QStringLiteral("Main"));

    return QGuiApplication::exec();
}
