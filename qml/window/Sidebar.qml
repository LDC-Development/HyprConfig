pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprConfig.Core
import HyprConfig.Controls

// The list on the left: the pages of the open tab as plain text. It only says which page the user
// picks; the open one comes from outside.
//
// For the keyboard the list is one stop: Tab goes to the open page, Up and Down pick another.
Rectangle {
    id: sidebar

    required property var pages // OptionPage objects
    required property OptionPage currentPage
    // Something else has the place of the open page, which is a click away.
    property bool pageCovered: false

    signal pagePicked(page: OptionPage)

    color: palette.base

    ListView {
        id: list

        function pick(index: int) {
            if (index < 0 || index >= count)
                return
            sidebar.pagePicked(sidebar.pages[index])
            positionViewAtIndex(index, ListView.Contain)
            const entry = itemAtIndex(index) as ItemDelegate
            entry.forceActiveFocus(Qt.TabFocusReason)
            // The list has moved the focus with its current item, but not said why.
            entry.focusReason = Qt.TabFocusReason
        }

        objectName: "pageList"
        anchors.fill: parent
        anchors.margins: 8
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        model: sidebar.pages
        currentIndex: sidebar.pages.indexOf(sidebar.currentPage)
        // The Up and Down below also move the focus, which the list's own ones do not.
        keyNavigationEnabled: false
        Accessible.role: Accessible.List
        Accessible.name: qsTr("Pages")
        Keys.onUpPressed: pick(currentIndex - 1)
        Keys.onDownPressed: pick(currentIndex + 1)

        ScrollBar.vertical: ScrollBar {}

        delegate: ItemDelegate {
            id: entry

            required property int index
            required property OptionPage modelData
            readonly property bool current: modelData === sidebar.currentPage
            readonly property bool hasChanges: Array.from(modelData.sections)
                                                .some(s => s.options.some(o => o.isModifiedInAnyScope))

            objectName: "pageEntry"
            width: ListView.view.width
            highlighted: current && !sidebar.pageCovered
            focusPolicy: current ? Qt.StrongFocus : Qt.ClickFocus
            text: modelData.title
            Accessible.name: hasChanges ? qsTr("%1, unsaved changes").arg(modelData.title) : modelData.title
            Accessible.selectable: true
            Accessible.selected: highlighted
            contentItem: RowLayout {
                spacing: 6

                PlainLabel {
                    Layout.fillWidth: true
                    text: entry.text
                    font: entry.font
                    elide: Text.ElideRight
                    color: entry.highlighted ? entry.palette.highlightedText : entry.palette.text
                }
                PlainLabel {
                    objectName: "changedMarker"
                    visible: entry.hasChanges
                    text: "●"
                    color: entry.highlighted ? entry.palette.highlightedText : entry.palette.highlight
                    Accessible.ignored: true
                }
            }
            onClicked: sidebar.pagePicked(modelData)

            FocusFrame { control: entry; border.color: entry.palette.highlightedText }
        }
    }
}
