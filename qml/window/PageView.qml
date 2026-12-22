pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprConfig.Core
import HyprConfig.Controls

// One page of options: title, explanation and its sections, scrolling.
Flickable {
    id: pageView

    required property OptionPage page

    // What has the keyboard focus, on this page or anywhere else in the window.
    readonly property Item focusItem: Window.activeFocusItem

    // Scrolls just enough to show `item`, with a line of space around it.
    function reveal(item: Item) {
        const top = item.mapToItem(contentItem, 0, 0).y - metrics.height
        const bottom = top + item.height + 2 * metrics.height
        const lowest = Math.max(0, contentHeight - height)
        if (top < contentY)
            contentY = Math.max(0, top)
        else if (bottom > contentY + height)
            contentY = Math.min(lowest, bottom - height)
    }

    contentWidth: width
    contentHeight: column.implicitHeight + 2 * column.y
    clip: true
    boundsBehavior: Flickable.StopAtBounds
    ScrollBar.vertical: ScrollBar {}

    onPageChanged: contentY = 0
    // Tab can go to a control that is scrolled out of sight.
    onFocusItemChanged: {
        for (let item = focusItem; item; item = item.parent) {
            if (item === column) {
                reveal(focusItem)
                return
            }
        }
    }

    FontMetrics { id: metrics }

    ColumnLayout {
        id: column
        x: metrics.averageCharacterWidth * 3
        y: metrics.height
        width: Math.min(pageView.width - 2 * x, metrics.averageCharacterWidth * 124)
        spacing: metrics.height * 1.6

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 4

            PlainLabel {
                objectName: "pageTitle"
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                font.bold: true
                font.pointSize: metrics.font.pointSize * 1.5
                text: pageView.page?.title ?? ""
                Accessible.role: Accessible.Heading
            }
            PlainLabel {
                objectName: "pageDescription"
                Layout.fillWidth: true
                visible: text.length > 0
                wrapMode: Text.Wrap
                opacity: 0.72
                text: pageView.page?.description ?? ""
            }
        }

        Repeater {
            model: pageView.page?.sections ?? []

            SectionView {
                required property OptionSection modelData

                objectName: "section"
                Layout.fillWidth: true
                section: modelData
            }
        }
    }
}
