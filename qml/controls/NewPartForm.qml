pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import HyprConfig.Core

// Asks for what a new item or entry needs and the schema has no value for. The core takes only
// complete ones (ui-bridge.md §6.7), so nothing is added before the user has given all of it.
ColumnLayout {
    id: form

    required property string title // of what gets the new part
    property var questions: []     // { key, title, node, hint } for each one (NewPartQuestion)
    property string error: ""

    signal submitted(answers: var) // the answers, by their key
    signal canceled()

    readonly property real nameWidth: {
        let width = 0
        for (let i = 0; i < rows.count; ++i) {
            const row = rows.itemAt(i) as NewPartQuestion
            if (row)
                width = Math.max(width, row.wantedNameWidth)
        }
        return width
    }

    // Empties the form, and the user can type at once.
    function start() {
        error = ""
        for (let i = rows.count - 1; i >= 0; --i) {
            const row = rows.itemAt(i) as NewPartQuestion
            row.clear()
            row.focusInput()
        }
    }
    function submit() {
        const answers = {}
        for (let i = 0; i < rows.count; ++i) {
            const row = rows.itemAt(i) as NewPartQuestion
            const answer = row.answer()
            if (answer === undefined) {
                error = qsTr("%1: this is not a number.").arg(row.title)
                row.focusInput()
                return
            }
            answers[row.key] = answer
        }
        submitted(answers)
    }

    spacing: metrics.height * 0.4

    FontMetrics { id: metrics }

    Repeater {
        id: rows
        model: form.questions

        NewPartQuestion {
            required property var modelData

            key: modelData.key
            title: modelData.title
            node: modelData.node ?? null
            hint: modelData.hint ?? ""
            nameWidth: form.nameWidth
            onAccepted: form.submit()
            onEscaped: form.canceled()
        }
    }
    RowLayout {
        spacing: metrics.averageCharacterWidth

        PlainButton {
            objectName: "addNew"
            text: qsTr("Add")
            Accessible.name: qsTr("Add to %1").arg(form.title)
            onClicked: form.submit()
        }
        PlainButton {
            objectName: "cancelNew"
            text: qsTr("Cancel")
            onClicked: form.canceled()
        }
    }
    FieldError {
        objectName: "newError"
        Layout.fillWidth: true
        text: form.error
    }
}
