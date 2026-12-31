pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprConfig.Core
import HyprConfig.Controls

// An unsaved change on the review page: the value before and after, and a button that undoes it. For
// a value with parts of its own, only the parts that changed.
ColumnLayout {
    id: changeRow

    required property Option option
    required property string scope // "" for all monitors
    required property bool titled  // the name of the option comes first
    readonly property alias undoButton: undoButton
    readonly property var saved: option.savedValueIn(scope)
    readonly property var edited: option.valueIn(scope)
    readonly property var parts: {
        const all = [{ name: "", before: ControlUtil.valueText(option, scope, saved),
                       after: ControlUtil.valueText(option, scope, edited) }]
        // What applied before, where the scope had no value of its own.
        const old = saved ?? (scope.length > 0 ? option.savedValueIn("") : undefined)
                    ?? (option.defaultFromTarget ? undefined : option.defaultValue)
        if (!ControlUtil.isComposite(option.schema) || old === undefined || edited === undefined || ControlUtil.same(old, edited))
            return all
        return ControlUtil.changedParts(option, option.schema, old, edited)
    }
    readonly property int most: 8 // parts that are shown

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
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 2

            Repeater {
                model: changeRow.parts.slice(0, changeRow.most)

                PlainLabel {
                    required property var modelData
                    readonly property string prefix: modelData.name.length > 0 ? modelData.name + ":  " : ""

                    objectName: "changeValues"
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: prefix + modelData.before + "  →  " + modelData.after
                    Accessible.name: prefix + qsTr("Before: %1. After: %2.").arg(modelData.before).arg(modelData.after)
                }
            }
            PlainLabel {
                objectName: "changeMore"
                visible: changeRow.parts.length > changeRow.most
                opacity: 0.72
                text: qsTr("And %n more change(s).", "", changeRow.parts.length - changeRow.most)
            }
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
