import QtQuick
import QtQuick.Controls

// Shows and hides a sensitive value (ui-bridge.md §6.6). It starts hidden.
Button {
    // The option's title, for screen readers.
    required property string title
    property bool revealed: false

    text: revealed ? qsTr("Hide") : qsTr("Show")
    Accessible.name: revealed ? qsTr("Hide %1").arg(title) : qsTr("Show %1").arg(title)
    onClicked: revealed = !revealed
}
