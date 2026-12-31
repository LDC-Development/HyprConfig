pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import HyprConfig.Core

// A list (docs/ui-design.md §4.5): its items one under the other, each with the buttons that move
// and remove it, and a button that adds one. An item with fields of its own is a box with its name.
//
// Every change is about one item, never the whole list: this way the core knows which item keeps the
// fields that the schema does not know (ui-bridge.md §6.7). There is a row for each position, so
// editing an item makes no row again and the focus stays.
ColumnLayout {
    id: control

    required property Option option
    property var path: []
    readonly property ValueSchema node: path.length > 0 ? option.schemaAt(path) : option.schema
    readonly property var current: ControlUtil.partAt(option, path)
    readonly property var items: ControlUtil.isList(current) ? Array.from(current) : []
    readonly property var names: ControlUtil.itemNames(option, node, items)
    readonly property bool boxed: ControlUtil.isComposite(node.items)
    readonly property bool active: option.editable && !option.target.busy && !node.readOnly
    // Adding, moving or removing an item would do the same to a command in it, and HyprConfig never
    // does that (schema contract §13, rule 4). The row of the option, or the page, says so.
    readonly property bool fixed: node.containsExecutes
    property string error: ""
    property bool asking: false // the form for a new item is open

    function finish(result: var): bool {
        error = ControlUtil.issueText(option, result.issues)
        return result.ok
    }
    function rowAt(index: int): ListRow {
        return rows.itemAt(index) as ListRow
    }
    // A field with a default shows that list until the user changes it. The core only moves and removes
    // items of a list that is there.
    function makeSure() {
        if (Core.valueAt(option.effectiveValue, path) === undefined)
            ControlUtil.store(option, path, items)
    }
    function move(from: int, to: int) {
        makeSure()
        const buttons = rowAt(from).buttons
        const reason = buttons.focusedReason
        if (finish(option.move(path, from, to)) && reason >= 0)
            rowAt(to).buttons.focusMove(to < from, reason)
    }
    function removeItem(index: int) {
        makeSure()
        const reason = rowAt(index).buttons.focusedReason
        if (!finish(option.removeAt(path.concat([index]))) || reason < 0)
            return
        if (rows.count > 0)
            rowAt(Math.min(index, rows.count - 1)).buttons.focusRemove(reason)
        else
            addButton.forceActiveFocus(reason)
    }
    // A list that is not there yet starts with this item, after those of its default.
    function insert(item: var): var {
        return Core.valueAt(option.effectiveValue, path) !== undefined ? option.insertAt(path, items.length, item)
                                                                       : ControlUtil.store(option, path, items.concat([item]))
    }
    function add() {
        const start = ControlUtil.startValue(node.items)
        const open = ControlUtil.openQuestions(node.items, start)
        if (open.length === 0) {
            finish(insert(start))
            return
        }
        form.questions = open.map(q => ({ key: q.name, node: q, title: q.title.length > 0 ? q.title : qsTr("New item") }))
        error = ""
        asking = true
        form.start()
    }
    function addAnswered(answers: var) {
        const item = boxed ? Object.assign(ControlUtil.startValue(node.items), answers) : answers[""]
        const result = insert(item)
        form.error = ControlUtil.issueText(option, result.issues)
        if (result.ok)
            closeForm()
    }
    function closeForm() {
        asking = false
        addButton.forceActiveFocus(Qt.TabFocusReason)
    }

    spacing: metrics.height * (boxed ? 0.6 : 0.2)

    FontMetrics { id: metrics }

    PlainLabel {
        objectName: "emptyList"
        visible: control.items.length === 0
        opacity: 0.72
        text: qsTr("No items.")
    }

    Repeater {
        id: rows
        model: control.items.length

        ListRow {
            objectName: "listRow"
            Layout.fillWidth: true
            option: control.option
            path: control.path.concat([index])
            name: control.names[index] ?? ""
            boxed: control.boxed
            fixed: control.fixed
            count: control.items.length
            ordered: control.node.ordered
            removable: control.items.length > control.node.minItems
            active: control.active
            onMovePicked: to => control.move(index, to)
            onRemovePicked: control.removeItem(index)
        }
    }

    FieldError {
        objectName: "listError"
        Layout.fillWidth: true
        text: control.error
    }

    NewPartForm {
        id: form
        objectName: "newItemForm"
        Layout.fillWidth: true
        visible: control.asking
        title: ControlUtil.partName(control.option, control.path)
        onSubmitted: answers => control.addAnswered(answers)
        onCanceled: control.closeForm()
    }

    RowLayout {
        visible: !control.fixed && !control.asking
        spacing: metrics.averageCharacterWidth * 1.5

        PlainButton {
            id: addButton
            objectName: "addItem"
            enabled: control.active && control.items.length < control.node.maxItems
            flat: true
            // The text starts where the fields above it do.
            implicitWidth: implicitContentWidth + leftPadding + rightPadding
            Layout.leftMargin: -leftPadding
            text: qsTr("+ Add")
            Accessible.name: qsTr("Add to %1").arg(ControlUtil.partName(control.option, control.path))
            onClicked: control.add()
        }
        PlainLabel {
            objectName: "listFull"
            visible: control.items.length >= control.node.maxItems
            opacity: 0.72
            text: qsTr("There can be at most %n item(s).", "", control.node.maxItems)
        }
    }
}
