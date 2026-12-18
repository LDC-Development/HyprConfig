import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "Util.js" as Util

// Path: text, plus "Choose…". The folder picker is agreed but not wired yet: CLAUDE.md first
// needs the sentence that allows QML to open the system picker (a separate PR for both).
ColumnLayout {
    id: control

    required property var option
    property var path: []
    readonly property var node: (path.length > 0 ? Util.schemaAt(option.schema, path) : option.schema) || ({})
    readonly property var currentValue: Util.valueAt(option.effectiveValue, path)
    readonly property string current: currentValue !== undefined ? String(currentValue) : ""
    readonly property string accessibleName: path.length > 0 ? option.title + ", " + node.title : option.title
    property string error: ""

    function submit(text) {
        const result = path.length > 0 ? option.setAt(path, text) : option.set(text)
        error = result.ok ? "" : result.issues[0].message
        if (result.ok)
            field.text = Qt.binding(() => control.current)
    }

    spacing: 2
    enabled: option.editable && node.readOnly !== true

    FontMetrics { id: metrics }

    Row {
        Layout.alignment: Qt.AlignRight
        spacing: metrics.averageCharacterWidth

        TextField {
            id: field
            width: metrics.averageCharacterWidth * 34
            text: control.current
            placeholderText: control.option.effectiveSource === "FromTarget" ? qsTr("Automatic") : qsTr("Not set")
            Accessible.name: control.accessibleName
            Keys.onEscapePressed: {
                text = Qt.binding(() => control.current)
                control.error = ""
            }
            onEditingFinished: if (text !== control.current || control.error.length > 0) control.submit(text)
        }

        Button {
            id: choose
            text: qsTr("Choose…")
            Accessible.description: qsTr("Not available in the prototype.")
            onClicked: chooseTip.show(qsTr("Prototype: the folder picker waits for the CLAUDE.md change."), 4000)

            PlainToolTip { id: chooseTip }
        }
    }

    FieldError {
        Layout.alignment: Qt.AlignRight
        Layout.maximumWidth: metrics.averageCharacterWidth * 34
        text: control.error
    }
}
