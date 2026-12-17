import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ApplicationWindow {
    id: window
    width: 960
    height: 640
    visible: true
    title: qsTr("HyprConfig")

    ColumnLayout {
        anchors.centerIn: parent
        spacing: 12

        Label {
            text: qsTr("HyprConfig")
            font.pixelSize: 32
            Layout.alignment: Qt.AlignHCenter
        }

        Label {
            text: qsTr("Early development — nothing to configure yet.")
            opacity: 0.7
            Layout.alignment: Qt.AlignHCenter
        }
    }
}
