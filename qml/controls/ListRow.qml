import QtQuick
import QtQuick.Layouts
import HyprConfig.Core

// An item of a list (ListControl): its control and its buttons in one line. An item with fields of
// its own is a box, with its name and the buttons at the top.
Rectangle {
    id: row

    required property int index
    required property Option option
    required property var path
    required property string name
    property bool boxed: false
    property bool fixed: false // no button may change the list
    property bool active: true
    property int count: 0
    property bool ordered: false
    property bool removable: true
    readonly property alias buttons: buttons

    signal movePicked(to: int)
    signal removePicked()

    readonly property real edge: boxed ? metrics.height * 0.7 : 0

    implicitWidth: content.implicitWidth + 2 * edge
    implicitHeight: content.implicitHeight + 2 * edge
    radius: 6
    color: boxed ? palette.base : "transparent"
    border.color: boxed ? palette.mid : "transparent"
    Accessible.role: Accessible.Grouping
    Accessible.name: name
    Accessible.ignored: !boxed

    FontMetrics { id: metrics }

    ColumnLayout {
        id: content
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: row.edge
        spacing: metrics.height * 0.4

        RowLayout {
            Layout.fillWidth: true
            spacing: metrics.averageCharacterWidth

            PlainLabel {
                objectName: "itemName"
                Layout.fillWidth: true
                visible: row.boxed
                elide: Text.ElideRight
                font.bold: true
                text: row.name
            }
            PartLoader {
                active: !row.boxed
                visible: active
                option: row.option
                path: row.path
            }
            ItemButtons {
                id: buttons
                visible: !row.fixed
                enabled: row.active
                name: row.name
                index: row.index
                count: row.count
                ordered: row.ordered
                removable: row.removable
                onMovePicked: to => row.movePicked(to)
                onRemovePicked: row.removePicked()
            }
            Item { Layout.fillWidth: !row.boxed }
        }
        PartLoader {
            Layout.fillWidth: true
            active: row.boxed
            visible: active
            option: row.option
            path: row.path
        }
    }
}
