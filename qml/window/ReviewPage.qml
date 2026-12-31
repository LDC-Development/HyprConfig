pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprConfig.Core
import HyprConfig.Controls

// The review page (docs/ui-design.md §7), in the place of the open page: every unsaved change of the
// program. Above them, the options that another program changed too, where the user picks one of the
// two values.
ScrollPage {
    id: review

    required property Target target

    signal backRequested()

    // Each option and scope with an unsaved change, but for the ones in conflict. Only the first one
    // of an option has its name.
    readonly property var changes: {
        const list = []
        const conflicts = Array.from(target.conflicts)
        for (const option of target.modifiedOptions) {
            for (const scope of option.modifiedScopes) {
                if (conflicts.some(c => c.option === option && c.scopeMonitor === scope))
                    continue
                const titled = list.length === 0 || list[list.length - 1].option !== option
                list.push({ option: option, scope: scope, titled: titled })
            }
        }
        return list
    }

    function takeFocus(reason: int) {
        backButton.forceActiveFocus(reason)
    }
    // The rows are made again after this, so the focus goes to the one that took the place.
    function undo(index: int) {
        const button = (rows.itemAt(index) as ChangeRow).undoButton
        const hadFocus = button.activeFocus
        const reason = button.focusReason
        changes[index].option.revertIn(changes[index].scope)
        if (!hadFocus)
            return
        const next = rows.itemAt(Math.min(index, rows.count - 1)) as ChangeRow
        if (next)
            next.undoButton.forceActiveFocus(reason)
        else
            takeFocus(reason)
    }

    contentHeight: column.implicitHeight + 2 * column.y

    FontMetrics { id: metrics }

    ColumnLayout {
        id: column
        x: metrics.averageCharacterWidth * 3
        y: metrics.height
        width: Math.min(review.width - 2 * x, metrics.averageCharacterWidth * 124)
        spacing: metrics.height

        PlainButton {
            id: backButton
            objectName: "back"
            text: qsTr("‹ Back")
            Accessible.name: qsTr("Back to the options")
            onClicked: review.backRequested()
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 4

            PlainLabel {
                objectName: "reviewHeading"
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                font.bold: true
                font.pointSize: metrics.font.pointSize * 1.5
                text: qsTr("Changes to %1").arg(review.target.title)
                Accessible.role: Accessible.Heading
            }
            PlainLabel {
                objectName: "reviewNote"
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                opacity: 0.72
                text: review.target.hasUnsavedChanges ? qsTr("Nothing is written until you press Save.")
                                                      : qsTr("There is nothing left to review.")
            }
        }

        Repeater {
            model: review.target.conflicts

            ConflictRow {
                required property Conflict modelData

                objectName: "conflict"
                Layout.fillWidth: true
                conflict: modelData
            }
        }

        Repeater {
            id: rows
            model: review.changes

            ChangeRow {
                required property int index
                required property var modelData

                objectName: "change"
                Layout.fillWidth: true
                // The other scopes of an option belong together.
                Layout.topMargin: titled ? 0 : -metrics.height * 0.8
                option: modelData.option
                scope: modelData.scope
                titled: modelData.titled
                onUndoPicked: review.undo(index)
            }
        }
    }
}
