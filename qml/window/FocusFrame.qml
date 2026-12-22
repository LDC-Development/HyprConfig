import QtQuick
import QtQuick.Templates as T

// Shows which entry of a list has the keyboard focus. The open one is highlighted already, and most
// styles draw nothing more when it also has the focus.
Rectangle {
    id: frame

    required property T.Control control

    anchors.fill: parent
    anchors.margins: 2
    visible: control.visualFocus
    color: "transparent"
    border.width: 1
    border.color: control.palette.highlight
}
