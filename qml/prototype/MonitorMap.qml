import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// The monitors drawn where they really are, like KDE's and GNOME's display settings. Click one to
// pick it. Monitors that are not connected are listed apart, greyed out.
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

    implicitHeight: 130

    RowLayout {
        anchors.fill: parent
        spacing: 16

        ColumnLayout {
            visible: map.showAllButton
            Layout.alignment: Qt.AlignVCenter
            spacing: 6

            Button {
                text: qsTr("All monitors")
                highlighted: map.selected === ""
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

                Rectangle {
                    id: screen
                    required property var modelData
                    readonly property bool isSelected: map.selected === modelData.name

                    x: canvas.offsetX + (modelData.x - map.minX) * canvas.factor + 2
                    y: canvas.offsetY + (modelData.y - map.minY) * canvas.factor + 2
                    width: modelData.w * canvas.factor - 4
                    height: modelData.h * canvas.factor - 4
                    radius: 3
                    color: isSelected ? Qt.rgba(palette.highlight.r, palette.highlight.g, palette.highlight.b, 0.22)
                                      : palette.button
                    border.width: isSelected ? 2 : 1
                    border.color: isSelected ? palette.highlight : palette.mid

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
                            font.pointSize: Qt.application.font.pointSize * 0.85
                            visible: screen.height > 56
                        }
                    }
                    PlainLabel {
                        anchors.top: parent.top
                        anchors.right: parent.right
                        anchors.margins: 5
                        text: "●"
                        color: palette.highlight
                        visible: map.hasOverrides(screen.modelData.name)
                    }
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: map.picked(screen.modelData.name)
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

                Rectangle {
                    id: chip
                    required property var modelData
                    readonly property bool isSelected: map.selected === modelData.name

                    implicitWidth: chipText.implicitWidth + 20
                    implicitHeight: chipText.implicitHeight + 14
                    radius: 3
                    color: "transparent"
                    border.width: isSelected ? 2 : 1
                    border.color: isSelected ? palette.highlight : palette.mid
                    opacity: isSelected ? 1 : 0.6

                    Column {
                        id: chipText
                        anchors.centerIn: parent
                        PlainLabel {
                            text: chip.modelData.name + (map.hasOverrides(chip.modelData.name) ? "  ●" : "")
                            font.bold: true
                        }
                        PlainLabel {
                            text: qsTr("not connected")
                            font.italic: true
                            font.pointSize: Qt.application.font.pointSize * 0.85
                        }
                    }
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: map.picked(chip.modelData.name)
                    }
                }
            }
        }
    }
}
