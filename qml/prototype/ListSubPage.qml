pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "Util.js" as Util

// Sub-page for a list whose items have several fields (e.g. the panel entries). Items can be
// edited, moved, removed and added, except in lists that contain commands.
// The prototype moves, removes and adds by replacing the whole list with set(); the real bridge
// uses move, removeAt and insertAt, so the core can follow each item. The boxes are made per
// index, so editing a field does not rebuild them and keeps the keyboard focus.
Flickable {
    id: sub

    required property var option
    signal backRequested()

    readonly property var items: option.effectiveValue || []
    readonly property var itemSchema: option.schema.items
    readonly property bool structureLocked: option.containsExecutes
    readonly property var labels: {
        const key = option.schema.itemKey
        if (!key)
            return items.map((item, i) => qsTr("Item %1").arg(i + 1))
        const field = (itemSchema.fields || []).find(f => f.name === key)
        const total = {}, seen = {}
        for (const item of items)
            total[item[key]] = (total[item[key]] || 0) + 1
        return items.map(item => {
            const k = String(item[key])
            const shown = field && Util.controlKind(field) === "choice" ? Util.formatValue(sub.option, item[key], field) : k
            seen[k] = (seen[k] || 0) + 1
            return total[k] > 1 ? shown + " (" + seen[k] + ")" : shown
        })
    }
    property string error: ""

    function store(list) {
        const result = option.set(list)
        error = result.ok ? "" : result.issues[0].message
    }
    function moveItem(from, to) {
        const l = items.slice()
        l.splice(to, 0, l.splice(from, 1)[0])
        store(l)
    }

    contentWidth: width
    contentHeight: column.implicitHeight + 48
    clip: true
    boundsBehavior: Flickable.StopAtBounds
    ScrollBar.vertical: ScrollBar {}

    FontMetrics { id: metrics }

    ColumnLayout {
        id: column
        x: 24
        y: 16
        width: Math.max(320, Math.min(sub.width - 48, metrics.averageCharacterWidth * 124))
        spacing: 14

        PlainButton {
            text: qsTr("‹ Back to %1").arg(sub.option.page.title)
            onClicked: sub.backRequested()
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 4

            PlainLabel {
                text: sub.option.page.title + " › " + sub.option.title
                font.bold: true
                font.pointSize: metrics.font.pointSize * 1.5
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
            model: sub.items.length

            Rectangle {
                id: itemBox
                required property int index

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
                            text: sub.labels[itemBox.index] || ""
                            font.bold: true
                        }
                        ToolButton {
                            text: "↑"
                            visible: !sub.structureLocked && sub.option.schema.ordered === true
                            enabled: itemBox.index > 0
                            Accessible.name: qsTr("Move %1 up").arg(sub.labels[itemBox.index] || "")
                            onClicked: sub.moveItem(itemBox.index, itemBox.index - 1)
                        }
                        ToolButton {
                            text: "↓"
                            visible: !sub.structureLocked && sub.option.schema.ordered === true
                            enabled: itemBox.index < sub.items.length - 1
                            Accessible.name: qsTr("Move %1 down").arg(sub.labels[itemBox.index] || "")
                            onClicked: sub.moveItem(itemBox.index, itemBox.index + 1)
                        }
                        ToolButton {
                            id: removeButton
                            text: "✕"
                            visible: !sub.structureLocked
                            Accessible.name: qsTr("Remove %1").arg(sub.labels[itemBox.index] || "")
                            onClicked: {
                                const l = sub.items.slice()
                                l.splice(itemBox.index, 1)
                                sub.store(l)
                            }
                            PlainToolTip {
                                visible: removeButton.hovered
                                text: qsTr("Remove")
                            }
                        }
                    }

                    Repeater {
                        model: sub.itemSchema.fields || []

                        RowLayout {
                            id: fieldRow
                            required property var modelData
                            Layout.fillWidth: true
                            spacing: 10

                            PlainLabel {
                                Layout.preferredWidth: metrics.averageCharacterWidth * 12
                                Layout.alignment: Qt.AlignTop
                                Layout.topMargin: 4
                                text: fieldRow.modelData.title
                                opacity: 0.85
                            }
                            FieldControl {
                                option: sub.option
                                path: [itemBox.index, fieldRow.modelData.name]
                            }
                            PlainLabel {
                                visible: fieldRow.modelData.executes === true
                                Layout.fillWidth: true
                                wrapMode: Text.Wrap
                                opacity: 0.72
                                text: qsTr("Only in %1's own file.").arg(sub.option.target.title)
                            }
                            Item { Layout.fillWidth: fieldRow.modelData.executes !== true }
                        }
                    }
                }
            }
        }

        FieldError {
            Layout.fillWidth: true
            text: sub.error
        }

        Button {
            visible: !sub.structureLocked
            enabled: sub.option.editable
            text: qsTr("+ Add item")
            Accessible.name: qsTr("Add an item to %1").arg(sub.option.title)
            onClicked: sub.store(sub.items.concat([Util.newValue(sub.itemSchema)]))
        }
    }
}
