import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// List of short texts, right under the option: one row per item, add and remove in place.
// The prototype replaces the whole list; the real bridge uses insertAt, removeAt and move.
ColumnLayout {
    id: control

    required property var option
    readonly property var items: option.effectiveValue || []
    readonly property bool ordered: option.schema.ordered === true
    property bool adding: false

    spacing: 2
    enabled: option.editable

    function store(list) {
        option.set(list)
    }
    function add() {
        const t = newItem.text.trim()
        if (t.length > 0)
            store(items.concat([t]))
        newItem.text = ""
        adding = false
    }

    PlainLabel {
        visible: control.items.length === 0
        text: qsTr("No items.")
        opacity: 0.72
    }

    Repeater {
        model: control.items

        RowLayout {
            id: item
            required property int index
            required property string modelData
            Layout.fillWidth: true
            spacing: 2

            PlainLabel {
                text: item.modelData
                Layout.fillWidth: true
            }
            ToolButton {
                text: "↑"
                visible: control.ordered
                enabled: item.index > 0
                onClicked: {
                    const l = control.items.slice()
                    l.splice(item.index - 1, 0, l.splice(item.index, 1)[0])
                    control.store(l)
                }
            }
            ToolButton {
                text: "↓"
                visible: control.ordered
                enabled: item.index < control.items.length - 1
                onClicked: {
                    const l = control.items.slice()
                    l.splice(item.index + 1, 0, l.splice(item.index, 1)[0])
                    control.store(l)
                }
            }
            ToolButton {
                text: "✕"
                ToolTip.visible: hovered
                ToolTip.delay: 600
                ToolTip.text: qsTr("Remove")
                onClicked: {
                    const l = control.items.slice()
                    l.splice(item.index, 1)
                    control.store(l)
                }
            }
        }
    }

    RowLayout {
        visible: control.adding
        spacing: 6

        TextField {
            id: newItem
            placeholderText: qsTr("New item")
            Layout.preferredWidth: 240
            onAccepted: control.add()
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
            }
        }
    }

    Button {
        visible: !control.adding
        flat: true
        text: qsTr("+ Add")
        onClicked: {
            control.adding = true
            newItem.forceActiveFocus()
        }
    }
}
