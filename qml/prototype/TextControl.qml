import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "Util.js" as Util

// String. Sensitive values are masked until the user reveals them. Text the core refuses stays
// in the field, with the reason under it.
ColumnLayout {
    id: control

    required property var option
    property var path: []
    readonly property var node: (path.length > 0 ? Util.schemaAt(option.schema, path) : option.schema) || ({})
    readonly property var currentValue: Util.valueAt(option.effectiveValue, path)
    readonly property string current: currentValue !== undefined ? String(currentValue) : ""
    readonly property string accessibleName: path.length > 0 ? option.title + ", " + node.title : option.title
    property bool revealed: false
    property string error: ""

    function submit(text) {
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
            width: metrics.averageCharacterWidth * 34
            enabled: control.option.editable && control.node.readOnly !== true
            text: control.current
            echoMode: control.option.sensitive && !control.revealed ? TextInput.Password : TextInput.Normal
            placeholderText: control.option.effectiveSource === "FromTarget" ? qsTr("Automatic") : qsTr("Not set")
            Accessible.name: control.accessibleName
            Keys.onEscapePressed: {
                text = Qt.binding(() => control.current)
                control.error = ""
            }
            onEditingFinished: if (text !== control.current || control.error.length > 0) control.submit(text)
        }

        Button {
            visible: control.option.sensitive
            text: control.revealed ? qsTr("Hide") : qsTr("Show")
            onClicked: control.revealed = !control.revealed
        }
    }

    FieldError {
        Layout.alignment: Qt.AlignRight
        Layout.maximumWidth: metrics.averageCharacterWidth * 34
        text: control.error
    }
}
