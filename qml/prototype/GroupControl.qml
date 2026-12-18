pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "Util.js" as Util

// Small group (e.g. margins): its fields in two columns, right under the option.
GridLayout {
    id: control

    required property var option
    property var path: []
    readonly property var node: (path.length > 0 ? Util.schemaAt(option.schema, path) : option.schema) || ({})

    columns: 2
    columnSpacing: metrics.averageCharacterWidth * 3
    rowSpacing: 6

    FontMetrics { id: metrics }

    Repeater {
        model: control.node.fields || []

        RowLayout {
            id: fieldRow
            required property var modelData
            spacing: metrics.averageCharacterWidth

            PlainLabel {
                text: fieldRow.modelData.title
                Layout.preferredWidth: metrics.averageCharacterWidth * 9
            }
            // FieldControl, loaded by a fixed file name: it also uses GroupControl, and QML
            // refuses two types that name each other.
            Loader {
                Component.onCompleted: setSource("FieldControl.qml", {
                    option: control.option,
                    path: control.path.concat([fieldRow.modelData.name]),
                    compact: true
                })
            }
        }
    }
}
