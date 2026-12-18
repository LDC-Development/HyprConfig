import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Shown in place of a tab when its program is installed but can't be configured.
Item {
    id: status

    required property var target

    ColumnLayout {
        anchors.centerIn: parent
        width: Math.min(parent.width - 80, 560)
        spacing: 12

        PlainLabel {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            font.bold: true
            font.pointSize: Qt.application.font.pointSize * 1.5
            text: status.target.status === "tooOld"
                  ? qsTr("%1 %2 is too old").arg(status.target.title).arg("2.4.1")
                  : qsTr("%1's settings file can't be read").arg(status.target.title)
        }
        PlainLabel {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: status.target.status === "tooOld"
                  ? qsTr("HyprConfig can configure %1 2.6.0 and newer. Update %1, then open HyprConfig again.")
                        .arg(status.target.title)
                  : qsTr("~/.config/caelestia/shell.json is not valid JSON (line 12). HyprConfig won't change it until it can be read again. Fix the file, or restore one of HyprConfig's backups.")
        }
        Button {
            visible: status.target.status === "broken"
            text: qsTr("Restore a backup…")
            onClicked: ToolTip.show(qsTr("Prototype: the backup list is not drawn yet."), 3000)
        }
    }
}
