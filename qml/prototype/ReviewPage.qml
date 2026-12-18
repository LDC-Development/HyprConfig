import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "Util.js" as Util

// "Review changes": takes the place of the page. Every unsaved change of this tab's program, per
// monitor, before and after, with an undo button for each.
Flickable {
    id: review

    required property var target
    signal backRequested()

    function describe(option, scope, v) {
        if (v !== undefined)
            return Util.formatValue(option, v)
        if (scope !== "" && option.scopes.indexOf("global") >= 0)
            return qsTr("global value")
        return qsTr("default (%1)").arg(Util.formatValue(option, option.defaultValue))
    }
    function scopeName(scope) {
        return scope === "" ? qsTr("All monitors") : scope
    }

    readonly property var restartChanges: target.modifiedOptions.filter(o => o.applyMode === "restart")

    contentWidth: width
    contentHeight: column.implicitHeight + 48
    clip: true
    boundsBehavior: Flickable.StopAtBounds
    ScrollBar.vertical: ScrollBar {}

    ColumnLayout {
        id: column
        x: 24
        y: 16
        width: Math.max(320, Math.min(review.width - 48, 860))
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
                font.pointSize: Qt.application.font.pointSize * 1.5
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
                            text: entry.modelData.reviewTitle.length > 0
                                  ? entry.modelData.page.title + " › " + entry.modelData.reviewTitle
                                  : entry.modelData.page.title + " › " + entry.modelData.title
                        }
                        PlainLabel {
                            visible: entry.modelData.applyMode !== "live"
                            opacity: 0.8
                            text: entry.modelData.applyMode === "restart"
                                  ? qsTr("needs a restart") : qsTr("reloads %1").arg(review.target.title)
                        }
                    }
                    Repeater {
                        model: entry.modelData.modifiedScopes

                        RowLayout {
                            id: change
                            required property string modelData
                            Layout.fillWidth: true
                            Layout.leftMargin: 18
                            Layout.bottomMargin: 4
                            spacing: 10

                            PlainLabel {
                                visible: review.target.hasMonitorScope
                                Layout.preferredWidth: 130
                                opacity: 0.8
                                text: review.scopeName(change.modelData) + ":"
                            }
                            PlainLabel {
                                Layout.fillWidth: true
                                wrapMode: Text.Wrap
                                text: review.describe(entry.modelData, change.modelData,
                                                      entry.modelData.savedValueIn(change.modelData))
                                      + "  →  "
                                      + review.describe(entry.modelData, change.modelData,
                                                        entry.modelData.valueIn(change.modelData))
                            }
                            ToolButton {
                                text: "↺"
                                font.pixelSize: 18
                                ToolTip.visible: hovered
                                ToolTip.delay: 400
                                ToolTip.text: qsTr("Undo this change")
                                onClicked: entry.modelData.revertIn(change.modelData)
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
            text: review.restartChanges.length === 1
                  ? qsTr("1 change only takes effect after %1 restarts.").arg(review.target.title)
                  : qsTr("%1 changes only take effect after %2 restarts.").arg(review.restartChanges.length)
                                                                      .arg(review.target.title)
        }
    }
}
