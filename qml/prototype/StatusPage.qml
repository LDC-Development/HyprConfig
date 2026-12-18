import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Shown in place of a tab when its program is installed but can't be configured. The details
// come from the target: status, unsupportedReason, versions and problems.
Item {
    id: status

    required property var target

    FontMetrics { id: metrics }

    ColumnLayout {
        anchors.centerIn: parent
        width: Math.min(parent.width - 80, metrics.averageCharacterWidth * 72)
        spacing: 12

        PlainLabel {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            font.bold: true
            font.pointSize: metrics.font.pointSize * 1.5
            text: status.target.status === "Failed"
                  ? qsTr("%1's settings can't be read").arg(status.target.title)
                  : qsTr("%1 can't be configured").arg(status.target.title)
        }
        Repeater {
            model: status.target.problems

            PlainLabel {
                required property var modelData
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: modelData.message
            }
        }
        PlainLabel {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            opacity: 0.8
            text: status.target.status === "Failed"
                  ? qsTr("HyprConfig won't change the file until it can be read again. Fix it, or restore one of HyprConfig's backups.")
                  : status.target.unsupportedReason === "TooOld"
                    ? qsTr("Update %1 to %2 or newer, then open HyprConfig again.").arg(status.target.title)
                                                                                  .arg(status.target.schemaMin)
                    : ""
        }
        Button {
            visible: status.target.status === "Failed"
            text: qsTr("Restore a backup…")
            onClicked: restoreTip.show(qsTr("Prototype: the backup list is not drawn yet."), 3000)
            PlainToolTip { id: restoreTip }
        }
    }
}
