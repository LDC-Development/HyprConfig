pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "Util.js" as Util

// List of short texts, right under the option: one row per item, add and remove in place.
// The prototype replaces the whole list with set(); the real bridge uses insertAt, removeAt and
// move, so the core can follow each item. The rows are made per index, so editing a value
// does not rebuild them.
ColumnLayout {
    id: control

    required property var option
    property var path: []
    readonly property var node: (path.length > 0 ? Util.schemaAt(option.schema, path) : option.schema) || ({})
    readonly property var items: Util.valueAt(option.effectiveValue, path) || []
    readonly property bool ordered: node.ordered === true
    property bool adding: false
    property string error: ""

    function store(list) {
        const result = path.length > 0 ? option.setAt(path, list) : option.set(list)
        error = result.ok ? "" : result.issues[0].message
        return result.ok
    }
    function add() {
        const t = newItem.text.trim()
        if (t.length === 0 || store(items.concat([t]))) {
            newItem.text = ""
            adding = false
        }
    }
    function moveItem(from, to) {
        const l = items.slice()
        l.splice(to, 0, l.splice(from, 1)[0])
        store(l)
    }

    spacing: 2
    enabled: option.editable && node.readOnly !== true

    FontMetrics { id: metrics }

    PlainLabel {
        visible: control.items.length === 0
        text: qsTr("No items.")
        opacity: 0.72
    }

    Repeater {
        model: control.items.length

        RowLayout {
            id: item
            required property int index
            readonly property string text: String(control.items[index])
            Layout.fillWidth: true
            spacing: 2

            PlainLabel {
                text: item.text
                Layout.fillWidth: true
            }
            ToolButton {
                text: "↑"
                visible: control.ordered
                enabled: item.index > 0
                Accessible.name: qsTr("Move %1 up").arg(item.text)
                onClicked: control.moveItem(item.index, item.index - 1)
            }
            ToolButton {
                text: "↓"
                visible: control.ordered
                enabled: item.index < control.items.length - 1
                Accessible.name: qsTr("Move %1 down").arg(item.text)
                onClicked: control.moveItem(item.index, item.index + 1)
            }
            ToolButton {
                id: removeButton
                text: "✕"
                Accessible.name: qsTr("Remove %1").arg(item.text)
                onClicked: {
                    const l = control.items.slice()
                    l.splice(item.index, 1)
                    control.store(l)
                }
                PlainToolTip {
                    visible: removeButton.hovered
                    text: qsTr("Remove")
                }
            }
        }
    }

    RowLayout {
        visible: control.adding
        spacing: metrics.averageCharacterWidth

        TextField {
            id: newItem
            placeholderText: qsTr("New item")
            Layout.preferredWidth: metrics.averageCharacterWidth * 32
            Accessible.name: qsTr("New item for %1").arg(control.option.title)
            onAccepted: control.add()
            Keys.onEscapePressed: {
                text = ""
                control.adding = false
                control.error = ""
            }
        }
        Button {
            text: qsTr("Add")
            onClicked: control.add()
        }
        Button {
            text: qsTr("Cancel")
            onClicked: {
                newItem.text = ""
                control.adding = false
                control.error = ""
            }
        }
    }

    FieldError {
        Layout.fillWidth: true
        text: control.error
    }

    Button {
        visible: !control.adding
        flat: true
        text: qsTr("+ Add")
        Accessible.name: qsTr("Add an item to %1").arg(control.option.title)
        onClicked: {
            control.adding = true
            newItem.forceActiveFocus()
        }
    }
}
