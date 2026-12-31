pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprConfig.Core

// The fields of a group, in two columns when they fit (docs/ui-design.md §4.5). Editing one leaves
// the others, and the fields that the schema does not know, as they are.
ColumnLayout {
    id: control

    required property Option option
    property var path: []
    readonly property ValueSchema node: path.length > 0 ? option.schemaAt(path) : option.schema
    readonly property var fields: Array.from(node.fields)

    // The space around something. Most people want the same number on its four sides, so that is one
    // number until the sides differ or the user wants to see them.
    readonly property bool hasSides: ControlUtil.hasSides(node)
    readonly property bool equalSides: {
        const sides = fields.map(f => ControlUtil.partOf(option.effectiveValue, path.concat([f.name]), f))
        return typeof sides[0] === "number" && sides.every(v => v === sides[0])
    }
    property bool apart: false
    readonly property bool together: hasSides && equalSides && !apart

    // The widest name, and the widest field with its name.
    readonly property real nameWidth: widest(row => row.nameWidth)
    readonly property real fieldWidth: widest(row => row.implicitWidth)

    function widest(widthOf: var): real {
        let width = 0
        for (let i = 0; i < rows.count; ++i) {
            const row = rows.itemAt(i)
            if (row)
                width = Math.max(width, widthOf(row))
        }
        return width
    }
    function setSides(v: real): var {
        const sides = {}
        for (const field of fields)
            sides[field.name] = v
        return path.length > 0 ? option.setAt(path, sides) : option.set(sides)
    }

    spacing: metrics.height * 0.4

    FontMetrics { id: metrics }

    RowLayout {
        visible: control.hasSides
        spacing: metrics.averageCharacterWidth * 2

        Loader {
            objectName: "everySide"
            active: control.hasSides
            visible: control.together
            sourceComponent: NumberControl {
                option: control.option
                path: control.path.concat([control.fields[0].name])
                compact: true
                store: v => control.setSides(v)
                accessibleName: qsTr("%1, every side").arg(ControlUtil.partName(control.option, control.path))
            }
        }
        CheckBox {
            objectName: "sameSides"
            text: qsTr("The same on every side")
            enabled: control.option.editable && !control.option.target.busy
            checked: control.together
            Accessible.name: qsTr("%1: the same on every side").arg(ControlUtil.partName(control.option, control.path))
            onToggled: {
                control.apart = !checked
                if (checked && !control.equalSides)
                    control.setSides(ControlUtil.partOf(control.option.effectiveValue,
                                                        control.path.concat([control.fields[0].name]), control.fields[0]))
                checked = Qt.binding(() => control.together)
            }
        }
    }

    GridLayout {
        id: grid
        Layout.fillWidth: true
        visible: !control.together
        columns: 2 * control.fieldWidth + columnSpacing <= control.width ? 2 : 1
        columnSpacing: metrics.averageCharacterWidth * 4
        rowSpacing: metrics.height * 0.4

        Repeater {
            id: rows
            model: control.fields

            RowLayout {
                id: field

                required property int index
                required property ValueSchema modelData
                readonly property real nameWidth: name.implicitWidth

                objectName: "groupField"
                // The second column starts where the first one ends.
                Layout.fillWidth: index % grid.columns === grid.columns - 1
                Layout.alignment: Qt.AlignTop
                spacing: metrics.averageCharacterWidth * 1.5

                PlainLabel {
                    id: name
                    objectName: "fieldName"
                    Layout.preferredWidth: control.nameWidth
                    Layout.alignment: Qt.AlignTop
                    Layout.topMargin: metrics.height * 0.25
                    opacity: 0.85
                    text: field.modelData.title
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2

                    PartLoader {
                        Layout.fillWidth: wide
                        option: control.option
                        path: control.path.concat([field.modelData.name])
                    }
                    PlainLabel {
                        objectName: "fieldDescription"
                        Layout.fillWidth: true
                        // It takes the width that there is, but asks for none.
                        Layout.preferredWidth: 1
                        visible: text.length > 0
                        wrapMode: Text.Wrap
                        opacity: 0.72
                        text: field.modelData.description
                    }
                }
            }
        }
    }
}
