import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "Util.js" as Util

// Small group (e.g. margins): its fields, right under the option.
GridLayout {
    id: control

    required property var option

    columns: 2
    columnSpacing: 24
    rowSpacing: 6
    enabled: option.editable

    Repeater {
        model: control.option.schema.fields

        RowLayout {
            id: field
            required property var modelData
            readonly property var fieldValue: control.option.effectiveValue
                                              ? control.option.effectiveValue[modelData.name] : undefined
            spacing: 8

            PlainLabel {
                text: field.modelData.title
                Layout.preferredWidth: 64
            }
            SpinBox {
                id: spin
                editable: true
                from: field.modelData.min
                to: field.modelData.max
                value: Number(field.fieldValue !== undefined ? field.fieldValue : 0)
                Layout.preferredWidth: 110
                onValueModified: {
                    control.option.setAt([field.modelData.name], value)
                    value = Qt.binding(() => Number(field.fieldValue !== undefined ? field.fieldValue : 0))
                }
            }
            PlainLabel {
                text: Util.unitLabel(field.modelData.unit)
                opacity: 0.8
            }
        }
    }
}
