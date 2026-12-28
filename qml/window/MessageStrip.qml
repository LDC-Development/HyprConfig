import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprConfig.Controls

// A message in the window (docs/ui-design.md §9), like KDE's inline messages: a sign, the text, and
// when there is one, a line to copy, a button for what to do and one that closes it.
Rectangle {
    id: strip

    enum Severity { Information, Warning, Error }

    required property string text
    property int severity: MessageStrip.Information
    property string line: ""
    property string actionText: ""
    property bool closable: false

    signal actionPicked()
    signal closed()

    readonly property color tone: severity === MessageStrip.Error ? "#da4453"
                                : severity === MessageStrip.Warning ? "#f67400" : "#3daee9"

    implicitHeight: layout.implicitHeight + metrics.height
    radius: 6
    color: Qt.alpha(tone, 0.14)
    border.color: Qt.alpha(tone, 0.7)
    Accessible.role: Accessible.AlertMessage
    Accessible.name: severity === MessageStrip.Error ? qsTr("Error: %1").arg(text)
                   : severity === MessageStrip.Warning ? qsTr("Warning: %1").arg(text) : text

    FontMetrics { id: metrics }

    RowLayout {
        id: layout
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        anchors.leftMargin: metrics.averageCharacterWidth * 1.5
        anchors.rightMargin: metrics.averageCharacterWidth * 1.5
        spacing: metrics.averageCharacterWidth * 1.5

        // Letters that every font has, so the sign needs no icon theme.
        Rectangle {
            implicitWidth: Math.round(metrics.height * 1.2)
            implicitHeight: implicitWidth
            radius: implicitWidth / 2
            color: strip.tone

            PlainLabel {
                anchors.centerIn: parent
                text: strip.severity === MessageStrip.Error ? "×"
                    : strip.severity === MessageStrip.Warning ? "!" : "i"
                color: "white"
                font.bold: true
                Accessible.ignored: true
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: metrics.height * 0.4

            PlainLabel {
                objectName: "messageText"
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: strip.text
                Accessible.ignored: true // the name of the strip has it
            }
            RowLayout {
                visible: strip.line.length > 0
                spacing: metrics.averageCharacterWidth

                TextField {
                    id: lineField
                    objectName: "messageLine"
                    readOnly: true
                    selectByMouse: true
                    font.family: "monospace"
                    text: strip.line
                    implicitWidth: contentWidth + leftPadding + rightPadding + metrics.averageCharacterWidth
                    Accessible.name: qsTr("Line to add")
                }
                PlainButton {
                    objectName: "copyLine"
                    text: qsTr("Copy")
                    Accessible.name: qsTr("Copy the line to add")
                    onClicked: {
                        lineField.selectAll()
                        lineField.copy()
                    }
                }
            }
        }

        PlainButton {
            objectName: "messageAction"
            visible: strip.actionText.length > 0
            text: strip.actionText
            onClicked: strip.actionPicked()
        }
        ToolButton {
            objectName: "closeMessage"
            visible: strip.closable
            text: "×"
            font.pointSize: metrics.font.pointSize * 1.3
            Accessible.name: qsTr("Close this message")
            onClicked: strip.closed()
        }
    }
}
