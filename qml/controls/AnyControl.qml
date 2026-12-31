pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import HyprConfig.Core

// A value of one of several types (schema contract §5.8): the control for the type it has, and a
// choice of the others. Whole and other numbers are one entry here, because the core tells them
// apart by the number itself.
RowLayout {
    id: control

    required property Option option
    property var path: []
    readonly property ValueSchema node: path.length > 0 ? option.schemaAt(path) : option.schema
    readonly property var current: ControlUtil.partOf(option.effectiveValue, path, node)
    readonly property string type: familyOf(node.typeOf(current))
    readonly property var types: Array.from(node.anyTypes, t => familyOf(t)).filter((t, i, all) => all.indexOf(t) === i)
    property string error: ""

    function familyOf(type: string): string {
        return type === "integer" ? "number" : type
    }
    function nameOf(type: string): string {
        switch (type) {
        case "boolean": return qsTr("On or off")
        case "number": return qsTr("Number")
        case "string": return qsTr("Text")
        case "array-of-string": return qsTr("List")
        default: return type
        }
    }
    // The value to start with in another type. Where it can't be empty, it takes the old one along.
    function startOf(type: string): var {
        switch (type) {
        case "boolean":
            return false
        case "number":
            return node.minimum > 0 ? node.minimum : node.maximum < 0 ? node.maximum : 0
        case "string":
            return node.minLength > 0 ? String(current) : ""
        default:
            return node.minItems > 0 ? [String(current)] : []
        }
    }
    function pick(type: string) {
        if (type === control.type)
            return
        const start = startOf(type)
        const result = path.length > 0 ? option.setAt(path, start) : option.set(start)
        error = ControlUtil.issueText(option, result.issues)
    }

    spacing: metrics.averageCharacterWidth

    FontMetrics { id: metrics }

    ChoiceBox {
        id: typeBox
        objectName: "typeBox"
        Layout.alignment: Qt.AlignTop
        implicitWidth: metrics.averageCharacterWidth * 16
        visible: control.types.length > 1
        enabled: control.option.editable && !control.option.target.busy && !control.node.readOnly
        model: control.types.map(t => control.nameOf(t))
        currentIndex: control.types.indexOf(control.type)
        Accessible.name: qsTr("%1, type").arg(ControlUtil.partName(control.option, control.path))
        onActivated: index => {
            control.pick(control.types[index])
            currentIndex = Qt.binding(() => control.types.indexOf(control.type))
        }
    }
    ColumnLayout {
        Layout.fillWidth: true
        spacing: 2

        Loader {
            objectName: "typeControl"
            Layout.fillWidth: control.type === "array-of-string"
            sourceComponent: {
                switch (control.type) {
                case "boolean": return boolComp
                case "number": return numberComp
                case "string": return textComp
                case "array-of-string": return listComp
                default: return null
                }
            }
        }
        FieldError {
            Layout.fillWidth: true
            text: control.error
        }
    }

    Component { id: boolComp; BoolControl { option: control.option; path: control.path } }
    Component { id: numberComp; NumberText { option: control.option; path: control.path } }
    Component { id: textComp; TextControl { option: control.option; path: control.path } }
    Component { id: listComp; ListControl { option: control.option; path: control.path } }
}
