import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Sketch of Hyprland's Displays page, like KDE's and GNOME's: the monitors drawn where they are,
// and the settings of the one picked. Drawn now, built after Phase 1.
Flickable {
    id: displays

    required property var page
    property var view: null
    property string selected: "DP-1"

    contentWidth: width
    contentHeight: column.implicitHeight + 48
    clip: true
    boundsBehavior: Flickable.StopAtBounds
    ScrollBar.vertical: ScrollBar {}

    FontMetrics { id: metrics }

    ColumnLayout {
        id: column
        x: 24
        y: 20
        width: Math.max(320, Math.min(displays.width - 48, metrics.averageCharacterWidth * 124))
        spacing: 16

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 4

            PlainLabel {
                text: displays.page.title
                font.bold: true
                font.pointSize: metrics.font.pointSize * 1.5
            }
            PlainLabel {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                opacity: 0.72
                text: qsTr("Resolution, refresh rate, scale, rotation and position of each monitor.")
            }
        }

        MessageStrip {
            Layout.fillWidth: true
            type: "info"
            text: qsTr("Sketch: this page is drawn now and built after Phase 1. It needs a Hyprland schema for monitors, and the core reading the modes of each monitor.")
        }

        Rectangle {
            Layout.fillWidth: true
            implicitHeight: metrics.height * 12
            radius: 4
            color: displays.palette.base
            border.color: displays.palette.mid

            MonitorMap {
                anchors.fill: parent
                anchors.margins: 14
                monitors: displays.page.target.monitors
                selected: displays.selected
                showAllButton: false
                onPicked: name => {
                    if (displays.page.perMonitor[name])
                        displays.selected = name
                }
            }
        }
        PlainLabel {
            opacity: 0.72
            text: qsTr("Click a monitor, or reach it with Tab, to change its settings.")
        }

        SectionView {
            Layout.fillWidth: true
            section: displays.page.perMonitor[displays.selected]
            pageKey: displays.page.key
            view: displays.view
        }
    }
}
