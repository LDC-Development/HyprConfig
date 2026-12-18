pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "Util.js" as Util

// "Review changes": takes the place of the page. Every unsaved change of this tab's program, per
// monitor, before and after, with an undo button for each. Undoing a change of another monitor
// uses revertIn(), which is requested from the bridge (v1 only has revert() in the current scope).
Flickable {
    id: review

    required property var target
    signal backRequested()

    function describe(option, scope, v) {
        if (v !== undefined)
            return Util.formatValue(option, v)
        if (scope !== "" && option.scopes.indexOf("global") >= 0)
            return qsTr("global value")
        if (option.defaultFromTarget)
            return qsTr("automatic")
        return qsTr("default (%1)").arg(Util.formatValue(option, option.defaultValue))
    }
    function scopeName(scope) {
        return scope === "" ? qsTr("All monitors") : scope
    }

    readonly property var restartChanges: target.modifiedOptions.filter(o => o.applyMode === "Restart")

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
        width: Math.max(320, Math.min(review.width - 48, metrics.averageCharacterWidth * 124))
        spacing: 16

        Button {
            text: qsTr("‹ Back")
            onClicked: review.backRequested()
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 4

            PlainLabel {
                text: qsTr("Review changes to %1").arg(review.target.title)
                font.bold: true
                font.pointSize: metrics.font.pointSize * 1.5
            }
            PlainLabel {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                opacity: 0.72
                text: review.target.hasUnsavedChanges
                      ? qsTr("Nothing is written until you press Save.")
                      : qsTr("There is nothing to review: everything is saved.")
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 0

            Repeater {
                model: review.target.modifiedOptions

                ColumnLayout {
                    id: entry
                    required property var modelData
                    Layout.fillWidth: true
                    spacing: 4

                    Rectangle {
                        Layout.fillWidth: true
                        implicitHeight: 1
                        color: review.palette.mid
                        opacity: 0.5
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        Layout.topMargin: 6
                        spacing: 10

                        PlainLabel {
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                            font.bold: true
                            text: entry.modelData.page.title + " › "
                                  + (entry.modelData.reviewTitle.length > 0 ? entry.modelData.reviewTitle
                                                                           : entry.modelData.title)
                        }
                        PlainLabel {
                            visible: entry.modelData.applyMode !== "Live"
                            opacity: 0.8
                            text: entry.modelData.applyMode === "Restart"
                                  ? qsTr("needs a restart") : qsTr("reloads %1").arg(review.target.title)
                        }
                    }
                    Repeater {
                        model: entry.modelData.modifiedScopes

                        RowLayout {
                            id: change
                            required property string modelData
                            readonly property string before: review.describe(entry.modelData, modelData,
                                                                             entry.modelData.savedValueIn(modelData))
                            readonly property string after: review.describe(entry.modelData, modelData,
                                                                            entry.modelData.valueIn(modelData))
                            Layout.fillWidth: true
                            Layout.leftMargin: metrics.averageCharacterWidth * 2
                            Layout.bottomMargin: 4
                            spacing: 10

                            PlainLabel {
                                visible: review.target.hasMonitorScope
                                Layout.preferredWidth: metrics.averageCharacterWidth * 17
                                opacity: 0.8
                                text: review.scopeName(change.modelData) + ":"
                            }
                            PlainLabel {
                                Layout.fillWidth: true
                                wrapMode: Text.Wrap
                                text: change.before + "  →  " + change.after
                            }
                            ToolButton {
                                id: undoButton
                                text: "↺"
                                font.pointSize: metrics.font.pointSize * 1.3
                                Accessible.name: qsTr("Undo the change to %1 for %2")
                                                 .arg(entry.modelData.title).arg(review.scopeName(change.modelData))
                                onClicked: entry.modelData.revertIn(change.modelData)
                                PlainToolTip {
                                    visible: undoButton.hovered
                                    text: qsTr("Undo this change")
                                }
                            }
                        }
                    }
                }
            }
        }

        PlainLabel {
            Layout.fillWidth: true
            visible: review.restartChanges.length > 0
            wrapMode: Text.Wrap
            text: qsTr("%n change(s) only take effect after %1 restarts.", "", review.restartChanges.length)
                  .arg(review.target.title)
        }
    }
}
