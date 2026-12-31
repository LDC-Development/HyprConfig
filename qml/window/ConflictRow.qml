import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprConfig.Core
import HyprConfig.Controls

// An option that the user and another program both changed (ui-bridge.md §10.2): both values, each
// with a button that keeps it.
ColumnLayout {
    id: conflictRow

    required property Conflict conflict
    readonly property Option option: conflict.option
    readonly property string scope: conflict.scopeMonitor

    spacing: metrics.height * 0.4

    // Both buttons are as wide as the longer one.
    readonly property real buttonWidth: Math.max(keepButton.implicitWidth, useButton.implicitWidth)

    FontMetrics { id: metrics }

    ReviewTitle {
        Layout.fillWidth: true
        option: conflictRow.option
    }
    PlainLabel {
        objectName: "conflictNote"
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        text: conflictRow.option.target.hasMonitorScope
              ? qsTr("Another program changed this one too (%1).").arg(WindowUtil.scopeText(conflictRow.scope))
              : qsTr("Another program changed this one too.")
    }
    GridLayout {
        Layout.fillWidth: true
        Layout.leftMargin: metrics.averageCharacterWidth * 2
        columns: 3
        columnSpacing: metrics.averageCharacterWidth * 1.5
        rowSpacing: metrics.height * 0.3
        enabled: !conflictRow.option.target.busy

        PlainLabel {
            opacity: 0.8
            text: qsTr("Your value:")
        }
        PlainLabel {
            objectName: "mine"
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: ControlUtil.valueText(conflictRow.option, conflictRow.scope,
                                        conflictRow.conflict.mineSet ? conflictRow.conflict.mine : undefined)
        }
        PlainButton {
            id: keepButton
            objectName: "keepMine"
            Layout.preferredWidth: conflictRow.buttonWidth
            text: qsTr("Keep mine")
            Accessible.name: qsTr("Keep my value of %1").arg(conflictRow.option.title)
            onClicked: conflictRow.conflict.resolve(true)
        }

        PlainLabel {
            opacity: 0.8
            text: qsTr("In the file:")
        }
        PlainLabel {
            objectName: "theirs"
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: ControlUtil.valueText(conflictRow.option, conflictRow.scope,
                                        conflictRow.conflict.theirsSet ? conflictRow.conflict.theirs : undefined)
        }
        PlainButton {
            id: useButton
            objectName: "useTheirs"
            Layout.preferredWidth: conflictRow.buttonWidth
            text: qsTr("Use this one")
            Accessible.name: qsTr("Use the value in the file for %1").arg(conflictRow.option.title)
            onClicked: conflictRow.conflict.resolve(false)
        }
    }
}
