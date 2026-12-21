import QtQuick
import QtQuick.Controls
import HyprConfig.Core

// Command field: shown, never edited (schema contract §13, rule 4). OptionRow explains why on
// screen; the field also says so to a screen reader. A sensitive command is masked until the
// user reveals it (ui-bridge.md §6.6).
Row {
    id: control

    required property Option option
    property var path: []
    readonly property ValueSchema node: path.length > 0 ? option.schemaAt(path) : option.schema

    spacing: metrics.averageCharacterWidth

    FontMetrics { id: metrics }

    TextField {
        objectName: "field"
        width: metrics.averageCharacterWidth * 34
        readOnly: true
        font.family: "monospace"
        text: ControlUtil.commandText(Core.valueAt(control.option.effectiveValue, control.path))
        echoMode: control.option.sensitive && !reveal.revealed ? TextInput.Password : TextInput.Normal
        Accessible.name: control.path.length > 0 && control.node ? control.option.title + ", " + control.node.title
                                                                 : control.option.title
        Accessible.description: qsTr("Read only: a command.")
    }

    RevealButton {
        id: reveal
        objectName: "reveal"
        visible: control.option.sensitive
        title: control.option.title
    }
}
