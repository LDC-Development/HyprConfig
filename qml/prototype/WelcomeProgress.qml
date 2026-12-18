pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Steps of the welcome flow across the top: done, current and still to come. Done steps can be
// clicked to go back. Under them, a thin bar in Hyprland's default border gradient.
Rectangle {
    id: progress

    property var steps: []
    property int current: 0
    property color doneColor: "#00ff99"
    property color gradientStart: "#33ccff"
    property color gradientEnd: "#00ff99"
    signal picked(int index)

    implicitHeight: column.implicitHeight + 32
    color: palette.window

    FontMetrics { id: metrics }

    ColumnLayout {
        id: column
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: 28
        anchors.topMargin: 18
        spacing: 14

        PlainLabel {
            text: qsTr("HyprConfig setup")
            opacity: 0.72
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 0

            Repeater {
                model: progress.steps

                RowLayout {
                    id: stepItem
                    required property int index
                    required property string modelData
                    readonly property bool done: index < progress.current
                    readonly property bool isCurrent: index === progress.current

                    Layout.fillWidth: index < progress.steps.length - 1
                    spacing: 8
                    Accessible.role: Accessible.ListItem
                    Accessible.name: qsTr("Step %1 of %2: %3").arg(index + 1).arg(progress.steps.length).arg(modelData)
                                     + (done ? qsTr(", done") : isCurrent ? qsTr(", current") : "")

                    Rectangle {
                        implicitWidth: metrics.height * 1.5
                        implicitHeight: metrics.height * 1.5
                        radius: height / 2
                        color: stepItem.done ? progress.doneColor
                             : stepItem.isCurrent ? progress.palette.highlight : "transparent"
                        border.width: stepItem.done || stepItem.isCurrent ? 0 : 1
                        border.color: progress.palette.mid

                        PlainLabel {
                            anchors.centerIn: parent
                            text: stepItem.done ? "✓" : String(stepItem.index + 1)
                            font.bold: true
                            color: stepItem.done || stepItem.isCurrent ? progress.palette.highlightedText
                                                                       : progress.palette.windowText
                            opacity: stepItem.done || stepItem.isCurrent ? 1 : 0.6
                        }
                    }
                    PlainLabel {
                        text: stepItem.modelData
                        font.bold: stepItem.isCurrent
                        opacity: stepItem.done || stepItem.isCurrent ? 1 : 0.6
                    }
                    Rectangle {
                        visible: stepItem.index < progress.steps.length - 1
                        Layout.fillWidth: true
                        Layout.minimumWidth: 12
                        Layout.leftMargin: 4
                        Layout.rightMargin: 12
                        implicitHeight: 1
                        color: progress.palette.mid
                    }

                    TapHandler {
                        enabled: stepItem.done
                        onTapped: progress.picked(stepItem.index)
                    }
                    HoverHandler {
                        enabled: stepItem.done
                        cursorShape: Qt.PointingHandCursor
                    }
                }
            }
        }

        Rectangle {
            Layout.fillWidth: true
            implicitHeight: 3
            radius: 1.5
            color: progress.palette.button

            Rectangle {
                height: parent.height
                radius: parent.radius
                width: parent.width * (progress.steps.length > 1
                                       ? progress.current / (progress.steps.length - 1) : 0)
                gradient: Gradient {
                    orientation: Gradient.Horizontal
                    GradientStop { position: 0; color: progress.gradientStart }
                    GradientStop { position: 1; color: progress.gradientEnd }
                }
            }
        }
    }

    Rectangle {
        anchors.bottom: parent.bottom
        width: parent.width
        height: 1
        color: progress.palette.mid
    }
}
