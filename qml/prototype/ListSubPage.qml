import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "Util.js" as Util

// Sub-page for a list whose items have several fields (e.g. the panel entries). Items can be
// edited, moved, removed and added, except in lists that contain commands.
Flickable {
    id: sub

    required property var option
    signal backRequested()

    readonly property var items: option.effectiveValue || []
    readonly property var fields: option.schema.itemFields || []
    readonly property bool structureLocked: option.containsExecutes
    readonly property var labels: {
        const key = option.schema.itemKey
        if (!key)
            return items.map((item, i) => qsTr("Item %1").arg(i + 1))
        const total = {}, seen = {}
        for (const item of items)
            total[item[key]] = (total[item[key]] || 0) + 1
        return items.map(item => {
            const k = String(item[key])
            seen[k] = (seen[k] || 0) + 1
            return total[k] > 1 ? k + " (" + seen[k] + ")" : k
        })
    }

    function store(list) {
        option.set(list)
    }
    function moveItem(from, to) {
        const l = items.slice()
        l.splice(to, 0, l.splice(from, 1)[0])
        store(l)
    }
    function newItem() {
        const item = {}
        for (const f of fields)
            item[f.name] = f.kind === "bool" ? true : f.kind === "int" ? (f.min || 0) : ""
        return item
    }

    contentWidth: width
    contentHeight: column.implicitHeight + 48
    clip: true
    boundsBehavior: Flickable.StopAtBounds
    ScrollBar.vertical: ScrollBar {}

    ColumnLayout {
        id: column
        x: 24
        y: 16
        width: Math.max(320, Math.min(sub.width - 48, 860))
        spacing: 14

        Button {
            text: qsTr("‹ Back to %1").arg(sub.option.page.title)
            onClicked: sub.backRequested()
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 4

            PlainLabel {
                text: sub.option.page.title + " › " + sub.option.title
                font.bold: true
                font.pointSize: Qt.application.font.pointSize * 1.5
            }
            PlainLabel {
                Layout.fillWidth: true
                visible: text.length > 0
                wrapMode: Text.Wrap
                opacity: 0.72
                text: sub.option.description
            }
            PlainLabel {
                visible: sub.option.target.hasMonitorScope
                opacity: 0.72
                text: sub.option.scope === "" ? qsTr("Values for all monitors.")
                                              : qsTr("Values for %1.").arg(sub.option.scope)
            }
        }

        MessageStrip {
            Layout.fillWidth: true
            visible: sub.structureLocked
            type: "info"
            text: qsTr("This list contains commands. HyprConfig never creates, removes or moves a command, so items can't be added, removed or moved here. The other fields can still be changed.")
        }

        Repeater {
            model: sub.items

            Rectangle {
                id: itemBox
                required property int index
                required property var modelData

                Layout.fillWidth: true
                implicitHeight: itemColumn.implicitHeight + 20
                radius: 4
                color: sub.palette.base
                border.color: sub.palette.mid

                ColumnLayout {
                    id: itemColumn
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.margins: 10
                    spacing: 6

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 2

                        PlainLabel {
                            Layout.fillWidth: true
                            text: sub.labels[itemBox.index]
                            font.bold: true
                        }
                        ToolButton {
                            text: "↑"
                            visible: !sub.structureLocked && sub.option.schema.ordered === true
                            enabled: itemBox.index > 0
                            onClicked: sub.moveItem(itemBox.index, itemBox.index - 1)
                        }
                        ToolButton {
                            text: "↓"
                            visible: !sub.structureLocked && sub.option.schema.ordered === true
                            enabled: itemBox.index < sub.items.length - 1
                            onClicked: sub.moveItem(itemBox.index, itemBox.index + 1)
                        }
                        ToolButton {
                            text: "✕"
                            visible: !sub.structureLocked
                            ToolTip.visible: hovered
                            ToolTip.delay: 600
                            ToolTip.text: qsTr("Remove")
                            onClicked: {
                                const l = sub.items.slice()
                                l.splice(itemBox.index, 1)
                                sub.store(l)
                            }
                        }
                    }

                    Repeater {
                        model: sub.fields

                        RowLayout {
                            id: fieldRow
                            required property var modelData
                            readonly property var fieldValue: itemBox.modelData[modelData.name]
                            Layout.fillWidth: true
                            spacing: 10

                            PlainLabel {
                                Layout.preferredWidth: 90
                                text: fieldRow.modelData.title
                                opacity: 0.85
                            }
                            Loader {
                                sourceComponent: fieldRow.modelData.kind === "bool" ? boolField
                                               : fieldRow.modelData.kind === "int" ? intField
                                               : fieldRow.modelData.kind === "command" ? commandField : textField
                            }
                            PlainLabel {
                                visible: fieldRow.modelData.kind === "command"
                                Layout.fillWidth: true
                                wrapMode: Text.Wrap
                                opacity: 0.72
                                text: qsTr("Only in %1's own file.").arg(sub.option.target.title)
                            }

                            Component {
                                id: textField
                                TextField {
                                    implicitWidth: 220
                                    enabled: sub.option.editable
                                    text: String(fieldRow.fieldValue !== undefined ? fieldRow.fieldValue : "")
                                    onEditingFinished: if (text !== String(fieldRow.fieldValue))
                                        sub.option.setAt([itemBox.index, fieldRow.modelData.name], text)
                                }
                            }
                            Component {
                                id: boolField
                                Switch {
                                    enabled: sub.option.editable
                                    checked: fieldRow.fieldValue === true
                                    onToggled: sub.option.setAt([itemBox.index, fieldRow.modelData.name], checked)
                                }
                            }
                            Component {
                                id: intField
                                SpinBox {
                                    editable: true
                                    enabled: sub.option.editable
                                    from: fieldRow.modelData.min !== undefined ? fieldRow.modelData.min : 0
                                    to: fieldRow.modelData.max !== undefined ? fieldRow.modelData.max : 2147483647
                                    value: Number(fieldRow.fieldValue || 0)
                                    onValueModified: sub.option.setAt([itemBox.index, fieldRow.modelData.name], value)
                                }
                            }
                            Component {
                                id: commandField
                                TextField {
                                    implicitWidth: 220
                                    readOnly: true
                                    font.family: "monospace"
                                    text: Util.commandText(fieldRow.fieldValue)
                                }
                            }
                        }
                    }
                }
            }
        }

        Button {
            visible: !sub.structureLocked
            enabled: sub.option.editable
            text: qsTr("+ Add item")
            onClicked: sub.store(sub.items.concat([sub.newItem()]))
        }
    }
}
