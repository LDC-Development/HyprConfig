import QtQuick
import QtQuick.Controls

// String option. Sensitive values are masked until the user reveals them.
Row {
    id: control

    required property var option
    property bool revealed: false
    readonly property string current: option.effectiveValue !== undefined ? String(option.effectiveValue) : ""

    spacing: 6

    TextField {
        id: field
        width: 260
        enabled: control.option.editable
        text: control.current
        echoMode: control.option.sensitive && !control.revealed ? TextInput.Password : TextInput.Normal
        placeholderText: qsTr("Not set")
        onEditingFinished: {
            if (text !== control.current)
                control.option.set(text)
            text = Qt.binding(() => control.current)
        }
    }

    Button {
        visible: control.option.sensitive
        text: control.revealed ? qsTr("Hide") : qsTr("Show")
        onClicked: control.revealed = !control.revealed
    }
}
