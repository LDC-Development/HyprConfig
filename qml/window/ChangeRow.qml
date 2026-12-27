import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprConfig.Core
import HyprConfig.Controls

// An unsaved change on the review page: the value before and after, and a button that undoes it.
ColumnLayout {
    id: changeRow

    required property Option option
    required property string scope // "" for all monitors
    required property bool titled  // the name of the option comes first
    readonly property alias undoButton: undoButton
    readonly property string before: ControlUtil.valueText(option, scope, option.savedValueIn(scope))
    readonly property string after: ControlUtil.valueText(option, scope, option.valueIn(scope))

    signal undoPicked()

    spacing: 4

    FontMetrics { id: metrics }

    ReviewTitle {
        Layout.fillWidth: true
        visible: changeRow.titled
        option: changeRow.option
    }
    RowLayout {
        Layout.fillWidth: true
        Layout.leftMargin: metrics.averageCharacterWidth * 2
        spacing: metrics.averageCharacterWidth * 1.5

        PlainLabel {
            objectName: "changeScope"
            Layout.preferredWidth: metrics.averageCharacterWidth * 17
            visible: changeRow.option.target.hasMonitorScope
            elide: Text.ElideRight
            opacity: 0.8
            text: WindowUtil.scopeText(changeRow.scope)
        }
        PlainLabel {
            objectName: "changeValues"
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: changeRow.before + "  →  " + changeRow.after
            Accessible.name: qsTr("Before: %1. After: %2.").arg(changeRow.before).arg(changeRow.after)
        }
        ToolButton {
            id: undoButton
            objectName: "undoChange"
            enabled: !changeRow.option.target.busy
            text: "↺"
            font.pointSize: metrics.font.pointSize * 1.3
            Accessible.name: changeRow.option.target.hasMonitorScope
                             ? qsTr("Undo the change to %1 for %2").arg(changeRow.option.title)
                               .arg(WindowUtil.scopeText(changeRow.scope))
                             : qsTr("Undo the change to %1").arg(changeRow.option.title)
            onClicked: changeRow.undoPicked()

            PlainToolTip {
                visible: undoButton.hovered
                text: qsTr("Undo this change")
            }
        }
    }
}
