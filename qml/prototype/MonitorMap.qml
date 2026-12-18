pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// The monitors drawn where they really are, like KDE's and GNOME's display settings. Each one is
// a button: click it, or reach it with Tab and press Space. Monitors that are not connected are
// listed apart, greyed out. Positions and sizes are not in bridge v1: the core will add them.
Item {
    id: map

    property var monitors: []
    property string selected: ""
    property bool showAllButton: true
    property var hasOverrides: function(name) { return false }
    signal picked(string name)

    readonly property var connectedMonitors: monitors.filter(m => m.connected)
    readonly property var disconnectedMonitors: monitors.filter(m => !m.connected)
    readonly property real minX: connectedMonitors.reduce((a, m) => Math.min(a, m.x), Infinity)
    readonly property real minY: connectedMonitors.reduce((a, m) => Math.min(a, m.y), Infinity)
    readonly property real maxX: connectedMonitors.reduce((a, m) => Math.max(a, m.x + m.w), -Infinity)
    readonly property real maxY: connectedMonitors.reduce((a, m) => Math.max(a, m.y + m.h), -Infinity)

    implicitHeight: metrics.height * 7.5

    FontMetrics { id: metrics }

    RowLayout {
        anchors.fill: parent
        spacing: metrics.averageCharacterWidth * 2

        ColumnLayout {
            visible: map.showAllButton
            Layout.alignment: Qt.AlignVCenter
            spacing: 6

            Button {
                text: qsTr("All monitors")
                highlighted: map.selected === ""
                Accessible.name: qsTr("All monitors") + (map.selected === "" ? qsTr(", selected") : "")
                onClicked: map.picked("")
            }
            PlainLabel {
                text: qsTr("● has its own values")
                opacity: 0.72
            }
        }

        Item {
            id: canvas
            Layout.fillWidth: true
            Layout.fillHeight: true

            readonly property real factor: Math.min(width / Math.max(1, map.maxX - map.minX),
                                                    height / Math.max(1, map.maxY - map.minY))
            readonly property real offsetX: (width - (map.maxX - map.minX) * factor) / 2
            readonly property real offsetY: (height - (map.maxY - map.minY) * factor) / 2

            Repeater {
                model: map.connectedMonitors

                AbstractButton {
                    id: screen
                    required property var modelData
                    readonly property bool isSelected: map.selected === modelData.name
                    readonly property bool overrides: map.hasOverrides(modelData.name)

                    x: canvas.offsetX + (modelData.x - map.minX) * canvas.factor + 2
                    y: canvas.offsetY + (modelData.y - map.minY) * canvas.factor + 2
                    width: modelData.w * canvas.factor - 4
                    height: modelData.h * canvas.factor - 4
                    focusPolicy: Qt.StrongFocus
                    hoverEnabled: true
                    Accessible.role: Accessible.RadioButton
                    Accessible.name: modelData.name + ", " + (modelData.mode || "")
                                     + (overrides ? qsTr(", has its own values") : "")
                    Accessible.checkable: true
                    Accessible.checked: isSelected
                    onClicked: map.picked(modelData.name)

                    background: Rectangle {
                        radius: 3
                        color: screen.isSelected
                               ? Qt.rgba(screen.palette.highlight.r, screen.palette.highlight.g, screen.palette.highlight.b, 0.22)
                               : screen.hovered ? screen.palette.light : screen.palette.button
                        border.width: screen.isSelected || screen.visualFocus ? 2 : 1
                        border.color: screen.isSelected || screen.visualFocus ? screen.palette.highlight : screen.palette.mid
                    }
                    contentItem: Item {
                        Column {
                            anchors.centerIn: parent
                            spacing: 2
                            PlainLabel {
                                anchors.horizontalCenter: parent.horizontalCenter
                                text: screen.modelData.name
                                font.bold: true
                            }
                            PlainLabel {
                                anchors.horizontalCenter: parent.horizontalCenter
                                text: screen.modelData.mode || ""
                                opacity: 0.72
                                font.pointSize: metrics.font.pointSize * 0.85
                                visible: screen.height > metrics.height * 3
                            }
                        }
                        PlainLabel {
                            anchors.top: parent.top
                            anchors.right: parent.right
                            anchors.margins: 5
                            text: "●"
                            color: screen.palette.highlight
                            visible: screen.overrides
                            Accessible.ignored: true
                        }
                    }
                }
            }
        }

        ColumnLayout {
            visible: map.disconnectedMonitors.length > 0
            Layout.alignment: Qt.AlignVCenter
            spacing: 6

            Repeater {
                model: map.disconnectedMonitors

                AbstractButton {
                    id: chip
                    required property var modelData
                    readonly property bool isSelected: map.selected === modelData.name
                    readonly property bool overrides: map.hasOverrides(modelData.name)

                    focusPolicy: Qt.StrongFocus
                    padding: metrics.averageCharacterWidth
                    opacity: isSelected || visualFocus ? 1 : 0.6
                    Accessible.role: Accessible.RadioButton
                    Accessible.name: modelData.name + qsTr(", not connected")
                                     + (overrides ? qsTr(", has its own values") : "")
                    Accessible.checkable: true
                    Accessible.checked: isSelected
                    onClicked: map.picked(modelData.name)

                    background: Rectangle {
                        radius: 3
                        color: "transparent"
                        border.width: chip.isSelected || chip.visualFocus ? 2 : 1
                        border.color: chip.isSelected || chip.visualFocus ? chip.palette.highlight : chip.palette.mid
                    }
                    contentItem: Column {
                        PlainLabel {
                            text: chip.modelData.name + (chip.overrides ? "  ●" : "")
                            font.bold: true
                        }
                        PlainLabel {
                            text: qsTr("not connected")
                            font.italic: true
                            font.pointSize: metrics.font.pointSize * 0.85
                        }
                    }
                }
            }
        }
    }
}
