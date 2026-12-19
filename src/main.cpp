#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickStyle>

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

    QQmlApplicationEngine engine;
    QObject::connect(
        &engine, &QQmlApplicationEngine::objectCreationFailed, &app,
        [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);

    engine.loadFromModule(QStringLiteral("HyprConfig"), QStringLiteral("Main"));

    return QGuiApplication::exec();
}
