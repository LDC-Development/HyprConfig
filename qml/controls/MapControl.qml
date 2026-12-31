pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import HyprConfig.Core

// A map (docs/ui-design.md §4.5): entries that the user names. Each one has its name, which can be
// changed, its value, and a button that removes it. Another name keeps everything that is in the
// entry (ui-bridge.md §6.7, renameKey()).
ColumnLayout {
    id: control

    required property Option option
    property var path: []
    readonly property ValueSchema node: path.length > 0 ? option.schemaAt(path) : option.schema
    readonly property var current: ControlUtil.partAt(option, path)
    // The names, as one text: the rows are only made again when these change, not with each value.
    readonly property string keyText: JSON.stringify(ControlUtil.isObject(current) ? Object.keys(current) : [])
    readonly property var keys: JSON.parse(keyText)
    readonly property bool active: option.editable && !option.target.busy && !node.readOnly
    // As in ListControl: no command is ever added, renamed or removed.
    readonly property bool fixed: node.containsExecutes
    property string error: ""
    property bool asking: false // the form for a new entry is open

    // The place of a name after a change, for the focus.
    function rowOf(key: string): MapRow {
        return rows.itemAt(Math.max(0, keys.indexOf(key))) as MapRow
    }
    // As in ListControl: the core only changes a map that is there, not the default of a field.
    function makeSure() {
        if (Core.valueAt(option.effectiveValue, path) === undefined)
            ControlUtil.store(option, path, current)
    }
    function rename(row: MapRow, name: string) {
        if (name === row.key) {
            row.keepName()
            return
        }
        makeSure()
        const result = option.renameKey(path, row.key, name)
        if (!result.ok) {
            row.refuseName(ControlUtil.issueText(option, result.issues))
            return
        }
        // The rows are new now.
        rowOf(name).focusName()
    }
    function removeEntry(row: MapRow) {
        const index = row.index
        const reason = row.buttons.focusedReason
        makeSure()
        const result = option.removeAt(path.concat([row.key]))
        error = ControlUtil.issueText(option, result.issues)
        if (!result.ok || reason < 0)
            return
        if (keys.length > 0)
            (rows.itemAt(Math.min(index, keys.length - 1)) as MapRow).buttons.focusRemove(reason)
        else
            addButton.forceActiveFocus(reason)
    }
    // How a name looks, for the formats that are not just a word.
    function hintFor(format: int): string {
        switch (format) {
        case ValueSchema.HyprlandOption: return "decoration:rounding"
        case ValueSchema.MonitorName: return "DP-1"
        default: return ""
        }
    }
    function add() {
        const start = ControlUtil.startValue(node.entries)
        const open = ControlUtil.openQuestions(node.entries, start)
        form.questions = [{ key: "name", title: qsTr("Name"), hint: hintFor(node.keyFormat) }].concat(
            open.map(q => ({ key: "value." + q.name, node: q, title: q.title.length > 0 ? q.title : qsTr("Value") })))
        error = ""
        asking = true
        form.start()
    }
    function addAnswered(answers: var) {
        let value = ControlUtil.startValue(node.entries)
        for (const key in answers) {
            if (key === "value.")
                value = answers[key]
            else if (key !== "name")
                value[key.slice("value.".length)] = answers[key]
        }
        const name = answers.name.trim()
        let result
        if (Core.valueAt(option.effectiveValue, path) !== undefined)
            result = option.addEntry(path, name, value)
        else
            result = ControlUtil.store(option, path, Object.assign({}, current, { [name]: value }))
        form.error = ControlUtil.issueText(option, result.issues)
        if (!result.ok)
            return
        asking = false
        rowOf(name).focusName()
    }
    function closeForm() {
        asking = false
        addButton.forceActiveFocus(Qt.TabFocusReason)
    }

    spacing: metrics.height * 0.3

    FontMetrics { id: metrics }

    PlainLabel {
        objectName: "emptyMap"
        visible: control.keys.length === 0
        opacity: 0.72
        text: qsTr("No entries.")
    }

    Repeater {
        id: rows
        model: control.keys

        MapRow {
            id: row

            required property string modelData

            objectName: "mapRow"
            Layout.fillWidth: true
            option: control.option
            path: control.path.concat([modelData])
            key: modelData
            fixed: control.fixed
            active: control.active
            removable: control.keys.length > control.node.minEntries
            onRenamed: name => control.rename(row, name)
            onRemovePicked: control.removeEntry(row)
        }
    }

    FieldError {
        objectName: "mapError"
        Layout.fillWidth: true
        text: control.error
    }

    NewPartForm {
        id: form
        objectName: "newEntryForm"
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
            objectName: "addEntry"
            enabled: control.active && control.keys.length < control.node.maxEntries
            flat: true
            // The text starts where the fields above it do.
            implicitWidth: implicitContentWidth + leftPadding + rightPadding
            Layout.leftMargin: -leftPadding
            text: qsTr("+ Add")
            Accessible.name: qsTr("Add to %1").arg(ControlUtil.partName(control.option, control.path))
            onClicked: control.add()
        }
        PlainLabel {
            objectName: "mapFull"
            visible: control.keys.length >= control.node.maxEntries
            opacity: 0.72
            text: qsTr("There can be at most %n item(s).", "", control.node.maxEntries)
        }
    }
}
