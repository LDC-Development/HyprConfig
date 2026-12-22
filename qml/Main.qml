import QtQuick
import QtQuick.Controls
import HyprConfig.Core
import HyprConfig.Window

ApplicationWindow {
    id: window

    // In characters and lines, so the window follows the user's font size (docs/ui-design.md §3).
    width: metrics.averageCharacterWidth * 150
    height: metrics.height * 42
    minimumWidth: metrics.averageCharacterWidth * 100
    minimumHeight: metrics.height * 20
    visible: true
    title: qsTr("HyprConfig")

    FontMetrics { id: metrics }

    MainView {
        anchors.fill: parent
        targets: Core.targets
    }
}
