pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprConfig.Controls

// A short message in the middle of the space the options would have: a heading and some lines.
Item {
    id: messagePage

    property string heading: ""
    property list<string> lines: []
    property bool working: false // something is still going on

    FontMetrics { id: metrics }

    ColumnLayout {
        anchors.centerIn: parent
        // As wide as the text, up to a width that reads well.
        width: Math.min(implicitWidth, parent.width - metrics.averageCharacterWidth * 6,
                        metrics.averageCharacterWidth * 72)
        spacing: metrics.height * 0.75

        BusyIndicator {
            objectName: "working"
            Layout.alignment: Qt.AlignHCenter
            visible: messagePage.working
            running: visible
            Accessible.ignored: true // the heading says it
        }
        PlainLabel {
            objectName: "heading"
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            font.bold: true
            font.pointSize: metrics.font.pointSize * 1.5
            text: messagePage.heading
            Accessible.role: Accessible.Heading
        }
        Repeater {
            model: messagePage.lines

            PlainLabel {
                required property string modelData

                objectName: "line"
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: modelData
            }
        }
    }
}
