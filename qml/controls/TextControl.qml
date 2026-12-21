import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprConfig.Core

// String. Sensitive values are masked until the user reveals them (ui-bridge.md §6.6). Text the
// core refuses stays in the field, with the reason under it; Escape goes back to the value.
// The length limit is the core's to check: TextField.maximumLength counts UTF-16 units, the
// schema counts characters (schema contract §2).
ColumnLayout {
    id: control

    required property Option option
    property var path: []
    readonly property ValueSchema node: path.length > 0 ? option.schemaAt(path) : option.schema
    readonly property var currentValue: Core.valueAt(option.effectiveValue, path)
    readonly property string current: currentValue !== undefined ? String(currentValue) : ""
    readonly property string accessibleName: path.length > 0 && node ? option.title + ", " + node.title : option.title
    property bool revealed: false
    property string error: ""

    function submit(text: string): void {
        const result = path.length > 0 ? option.setAt(path, text) : option.set(text)
        error = result.ok ? "" : result.issues[0].message
        if (result.ok)
            field.text = Qt.binding(() => control.current)
    }

    spacing: 2

    FontMetrics { id: metrics }

    Row {
        Layout.alignment: Qt.AlignRight
        spacing: metrics.averageCharacterWidth

        TextField {
            id: field
            objectName: "field"
            width: metrics.averageCharacterWidth * 34
            enabled: control.option.editable && !control.option.target.busy && control.node !== null
                     && !control.node.readOnly && !control.node.executes
            text: control.current
            echoMode: control.option.sensitive && !control.revealed ? TextInput.Password : TextInput.Normal
            placeholderText: control.option.effectiveSource === Option.FromTarget ? qsTr("Automatic") : qsTr("Not set")
            Accessible.name: control.accessibleName
            Keys.onEscapePressed: {
                text = Qt.binding(() => control.current)
                control.error = ""
            }
            onEditingFinished: if (text !== control.current || control.error.length > 0) control.submit(text)
        }

        Button {
            objectName: "reveal"
            visible: control.option.sensitive
            text: control.revealed ? qsTr("Hide") : qsTr("Show")
            Accessible.name: control.revealed ? qsTr("Hide %1").arg(control.option.title)
                                              : qsTr("Show %1").arg(control.option.title)
            onClicked: control.revealed = !control.revealed
        }
    }

    FieldError {
        Layout.alignment: Qt.AlignRight
        Layout.maximumWidth: metrics.averageCharacterWidth * 34
        text: control.error
    }
}
