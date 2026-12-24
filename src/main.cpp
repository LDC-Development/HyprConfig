#include "core/appplaces.h"
#include "core/bridge/corebridge.h"
#include "core/bridge/targetbridge.h"
#include "core/bridge/targetstart.h"
#include "core/confirmedversions.h"
#include "core/monitors.h"
#include "core/versiondetect.h"
#include "modules/hyprland/hyprland.h"
#include "modules/hyprland/monitorreader.h"

#include <filesystem>
#include <memory>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QScreen>
#include <QtQml/qqmlextensionplugin.h>
#include <QTranslator>
#include <system_error>
#include <utility>
#include <vector>

Q_IMPORT_QML_PLUGIN(HyprConfig_CorePlugin)
Q_IMPORT_QML_PLUGIN(HyprConfig_ControlsPlugin)
Q_IMPORT_QML_PLUGIN(HyprConfig_WindowPlugin)

namespace bridge = hyprconfig::bridge;
namespace core = hyprconfig::core;
namespace hyprland = hyprconfig::modules::hyprland;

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

    // The kernel says where the program is.
    std::error_code error;
    const core::AppPlaces places =
        core::findAppPlaces(std::filesystem::read_symlink("/proc/self/exe", error));
    if (places.schemas.empty()) {
        qWarning("The schemas are missing from the app, so it can't show any option.");
    }
    core::version::ConfirmedVersions confirmed(places.state / "confirmed-versions.json");

    // What QML gets as `Core` (docs/contracts/ui-bridge.md §2.1), with a target for each module.
    // Made before the engine, so it is also deleted after it.
    std::vector<std::unique_ptr<bridge::TargetBridge>> targets;
    targets.push_back(std::make_unique<bridge::TargetBridge>(
        QString::fromLatin1(hyprland::kId), QString::fromLatin1(hyprland::kName), &confirmed));
    bridge::CoreBridge bridgeCore(std::move(targets));
    bridge::startTarget(
        *bridgeCore.targets().constFirst(),
        std::make_unique<core::version::Detector>(core::version::Kind::Hyprland,
                                                  QString::fromStdString(places.hyprctl.string())),
        places.schemas, hyprland::locations());

    // Qt says when a monitor comes, goes, moves or gets another size. Hyprland says what it is.
    hyprland::MonitorReader monitors(places.hyprctl);
    QObject::connect(&monitors, &hyprland::MonitorReader::answered, &bridgeCore,
                     [&bridgeCore](const core::ConnectedMonitors &found) {
                         bridgeCore.setConnectedMonitors(found);
                     });
    const auto watch = [&monitors](const QScreen *screen) {
        QObject::connect(screen, &QScreen::geometryChanged, &monitors,
                         &hyprland::MonitorReader::read);
        monitors.read();
    };
    QObject::connect(&app, &QGuiApplication::screenAdded, &monitors, watch);
    QObject::connect(&app, &QGuiApplication::screenRemoved, &monitors,
                     &hyprland::MonitorReader::read);
    for (const QScreen *screen : QGuiApplication::screens()) {
        watch(screen);
    }

    QQmlApplicationEngine engine;
    QObject::connect(
        &engine, &QQmlApplicationEngine::objectCreationFailed, &app,
        [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);

    engine.loadFromModule(QStringLiteral("HyprConfig"), QStringLiteral("Main"));

    return QGuiApplication::exec();
}
