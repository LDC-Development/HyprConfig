import QtQuick
import QtQuick.Controls

// Path option: text, plus a "Choose…" button. The folder picker is not wired: CLAUDE.md forbids
// file access from QML, and whether a system folder dialog counts has to be agreed first.
Row {
    id: control

    required property var option
    readonly property string current: option.effectiveValue !== undefined ? String(option.effectiveValue) : ""

    spacing: 6
    enabled: option.editable

    TextField {
        width: 260
        text: control.current
        placeholderText: qsTr("Not set")
        onEditingFinished: {
            if (text !== control.current)
                control.option.set(text)
            text = Qt.binding(() => control.current)
        }
    }

    Button {
        id: choose
        text: qsTr("Choose…")
        onClicked: ToolTip.show(qsTr("Prototype: the folder picker waits for the team to agree on the file-access rule."), 4000)
    }
}
