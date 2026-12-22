import QtQuick
import QtQuick.Layouts
import HyprConfig.Core

// String. Sensitive values are masked until the user reveals them (ui-bridge.md §6.6). Text the
// core refuses stays in the field, with the reason under it (DraftField).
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
    readonly property alias error: field.error

    spacing: 2

    FontMetrics { id: metrics }

    Row {
        Layout.alignment: Qt.AlignRight
        spacing: metrics.averageCharacterWidth

        DraftField {
            id: field
            objectName: "field"
            width: metrics.averageCharacterWidth * 34
            enabled: control.option.editable && !control.option.target.busy && control.node !== null
                     && !control.node.readOnly && !control.node.executes
            current: control.current
            modified: control.option.isModified
            masked: control.option.sensitive && !reveal.revealed
            placeholderText: control.option.effectiveSource === Option.FromTarget ? qsTr("Automatic") : qsTr("Not set")
            Accessible.name: control.accessibleName
            onSubmitted: draft => finish(control.path.length > 0 ? control.option.setAt(control.path, draft)
                                                                 : control.option.set(draft))
        }

        RevealButton {
            id: reveal
            objectName: "reveal"
            visible: control.option.sensitive
            title: control.option.title
        }
    }

    FieldError {
        Layout.alignment: Qt.AlignRight
        Layout.maximumWidth: metrics.averageCharacterWidth * 34
        text: control.error
    }
}
