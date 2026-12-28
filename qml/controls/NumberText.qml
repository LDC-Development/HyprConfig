import QtQuick
import QtQuick.Layouts
import HyprConfig.Core

// A number as text, for a value that can be a whole number, any other number, or something that is
// no number at all: a spin box always has a number, and only some of the digits.
ColumnLayout {
    id: control

    required property Option option
    property var path: []
    readonly property ValueSchema node: path.length > 0 ? option.schemaAt(path) : option.schema
    readonly property var current: ControlUtil.partOf(option.effectiveValue, path, node)

    function submit(text: string) {
        const number = ControlUtil.numberFrom(text)
        if (number === undefined)
            field.error = qsTr("This is not a number.")
        else
            field.finish(path.length > 0 ? option.setAt(path, number) : option.set(number))
    }

    spacing: 2
    enabled: option.editable && !option.target.busy && !node.readOnly && !node.executes

    FontMetrics { id: metrics }

    RowLayout {
        spacing: metrics.averageCharacterWidth

        DraftField {
            id: field
            objectName: "field"
            Layout.preferredWidth: metrics.averageCharacterWidth * 12
            current: typeof control.current === "number" ? ControlUtil.numberText(control.current, 0) : ""
            modified: control.option.isModified
            Accessible.name: ControlUtil.partName(control.option, control.path)
            onSubmitted: draft => control.submit(draft)
        }
        PlainLabel {
            visible: text.length > 0
            opacity: 0.8
            text: ControlUtil.unitLabel(control.node.unit)
        }
    }
    FieldError {
        Layout.fillWidth: true
        Layout.preferredWidth: 1
        text: field.error
    }
}
