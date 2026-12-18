pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// The list on the left: search for this tab's program, then its pages as plain text.
Rectangle {
    id: sidebar

    required property var target
    property int currentIndex: 0
    property bool pageSelected: true
    property alias searchText: search.text
    signal pageClicked(int index)

    color: palette.base

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 8
        spacing: 8

        TextField {
            id: search
            Layout.fillWidth: true
            placeholderText: qsTr("Search %1…").arg(sidebar.target.title)
            selectByMouse: true
            Accessible.name: qsTr("Search the options of %1").arg(sidebar.target.title)
        }

        ListView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            model: sidebar.target.pages

            delegate: ItemDelegate {
                id: entry
                required property int index
                required property var modelData
                readonly property bool hasChanges: {
                    sidebar.target.revision
                    return sidebar.target.modifiedOptions.some(o => o.page && o.page.key === entry.modelData.key)
                }

                width: ListView.view.width
                highlighted: sidebar.pageSelected && index === sidebar.currentIndex
                text: modelData.title
                Accessible.name: modelData.title + (hasChanges ? qsTr(", unsaved changes") : "")
                contentItem: RowLayout {
                    spacing: 6
                    PlainLabel {
                        Layout.fillWidth: true
                        text: entry.modelData.title
                        elide: Text.ElideRight
                        color: entry.highlighted ? entry.palette.highlightedText : entry.palette.windowText
                    }
                    PlainLabel {
                        visible: entry.hasChanges
                        text: "●"
                        color: entry.highlighted ? entry.palette.highlightedText : entry.palette.highlight
                        Accessible.ignored: true
                    }
                }
                onClicked: sidebar.pageClicked(index)
            }
        }
    }
}
