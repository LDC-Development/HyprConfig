import QtQuick

// Covers the control of a sensitive value that has no text field to mask: a switch, a number, a
// choice or a color (ui-bridge.md §6.6). The control is only created once the user reveals it.
Row {
    id: cover

    required property string title
    // The control to show once revealed.
    required property Component field

    spacing: metrics.averageCharacterWidth

    FontMetrics { id: metrics }

    PlainLabel {
        objectName: "cover"
        anchors.verticalCenter: parent.verticalCenter
        visible: !reveal.revealed
        text: ControlUtil.hiddenText
        Accessible.name: qsTr("%1, hidden").arg(cover.title)
    }
    Loader {
        objectName: "covered"
        anchors.verticalCenter: parent.verticalCenter
        active: reveal.revealed
        visible: active
        sourceComponent: cover.field
    }
    RevealButton {
        id: reveal
        objectName: "reveal"
        anchors.verticalCenter: parent.verticalCenter
        title: cover.title
    }
}
