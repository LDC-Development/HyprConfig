import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// A message inside the window, like KDE's inline messages: icon, text, optional line to copy and
// optional button. It stays until the problem is solved.
Rectangle {
    id: strip

    property string type: "info"   // info, warning, error, positive
    property string text
    property string line: ""
    property string actionText: ""
    signal actionClicked()

    readonly property color tone: type === "warning" ? "#f67400"
                                : type === "error" ? "#da4453"
                                : type === "positive" ? "#27ae60" : "#3daee9"

    implicitHeight: layout.implicitHeight + 16
    radius: 4
    color: Qt.rgba(tone.r, tone.g, tone.b, 0.14)
    border.color: Qt.rgba(tone.r, tone.g, tone.b, 0.7)

    RowLayout {
        id: layout
        anchors.fill: parent
        anchors.margins: 8
        anchors.leftMargin: 12
        spacing: 10

        PlainLabel {
            Layout.alignment: Qt.AlignTop
            text: strip.type === "warning" ? "⚠" : strip.type === "error" ? "✕"
                : strip.type === "positive" ? "✓" : "ℹ"
            color: strip.tone
            font.bold: true
            font.pixelSize: 16
        }
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 6

            PlainLabel {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: strip.text
            }
            TextField {
                visible: strip.line.length > 0
                readOnly: true
                selectByMouse: true
                font.family: "monospace"
                text: strip.line
                implicitWidth: Math.max(260, contentWidth + leftPadding + rightPadding + 8)
            }
        }
        Button {
            visible: strip.actionText.length > 0
            Layout.alignment: Qt.AlignVCenter
            text: strip.actionText
            onClicked: strip.actionClicked()
        }
    }
}
