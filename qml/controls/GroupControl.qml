pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprConfig.Core

// The fields of a group, in two columns when they fit (docs/ui-design.md §4.5). Editing one leaves
// the others, and the fields that the schema does not know, as they are.
//
// Some fields only count for certain values of another one, such as a direction for a shortcut that
// moves a window. The others are hidden and keep their values. There is a row for every field all the
// time, so picking another value makes no row again and the focus stays.
ColumnLayout {
    id: control

    required property Option option
    property var path: []
    readonly property ValueSchema node: path.length > 0 ? option.schemaAt(path) : option.schema
    readonly property var fields: Array.from(node.fields)
    readonly property var counting: Array.from(node.fieldsFor(ControlUtil.partAt(option, path)), f => f.name)
    readonly property bool active: option.editable && !option.target.busy

    // The space around something. Most people want the same number on its four sides, so that is one
    // number until the sides differ or the user wants to see them.
    readonly property bool hasSides: ControlUtil.hasSides(node)
    readonly property bool equalSides: {
        const sides = fields.map(f => ControlUtil.partAt(option, path.concat([f.name])))
        return typeof sides[0] === "number" && sides.every(v => v === sides[0])
    }
    property bool apart: false
    readonly property bool together: hasSides && equalSides && !apart

    // The widest name, and the widest field with its name, of the ones that count.
    readonly property real nameWidth: widest(row => row.counts ? row.nameWidth : 0)
    readonly property real fieldWidth: widest(row => row.counts ? row.implicitWidth : 0)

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
        return ControlUtil.store(option, path, sides)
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
                    control.setSides(ControlUtil.partAt(control.option, control.path.concat([control.fields[0].name])))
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

                required property ValueSchema modelData
                readonly property var path: control.path.concat([modelData.name])
                // Its place among the ones that count, or -1.
                readonly property int place: control.counting.indexOf(modelData.name)
                readonly property bool counts: place >= 0
                readonly property bool isThere: Core.valueAt(control.option.effectiveValue, path) !== undefined
                readonly property real nameWidth: name.implicitWidth

                objectName: "groupField"
                visible: counts
                // The second column starts where the first one ends, and the texts under the fields use
                // the whole width of theirs.
                Layout.fillWidth: place % grid.columns === grid.columns - 1
                Layout.preferredWidth: Layout.fillWidth ? -1 : control.fieldWidth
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
                    // Without this, it is as narrow as what is in it, and not at the start of its place.
                    Layout.maximumWidth: Infinity
                    spacing: 2

                    RowLayout {
                        Layout.fillWidth: part.wide
                        spacing: 0

                        PartLoader {
                            id: part
                            Layout.fillWidth: wide
                            active: field.counts
                            option: control.option
                            path: field.path
                        }
                        ToolButton {
                            id: clearButton
                            objectName: "clearField"
                            Layout.alignment: Qt.AlignTop
                            visible: ControlUtil.needsClear(field.modelData)
                            // It keeps its place, so nothing moves when the field gets a value.
                            opacity: field.isThere ? 1 : 0
                            enabled: field.isThere && control.active && !field.modelData.readOnly
                            text: "×"
                            Accessible.name: qsTr("Clear %1").arg(ControlUtil.partName(control.option, field.path))
                            Accessible.ignored: !field.isThere
                            onClicked: {
                                // The button goes away, so the focus goes to the control next to it.
                                const reason = focusReason
                                const before = visualFocus ? nextItemInFocusChain(false) : null
                                if (ControlUtil.store(control.option, field.path, undefined).ok && before)
                                    before.forceActiveFocus(reason)
                            }
                            PlainToolTip {
                                visible: clearButton.hovered && clearButton.enabled
                                text: qsTr("Clear")
                            }
                        }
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
