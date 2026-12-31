import QtQuick
import QtQuick.Controls

// Content that can be taller than its place. It scrolls with the mouse, and by itself to what gets
// the keyboard focus, because Tab can go to a control that is scrolled out of sight.
Flickable {
    id: scrollPage

    // What has the keyboard focus, in here or anywhere else in the window.
    readonly property Item focusItem: Window.activeFocusItem

    // Scrolls just enough to show `item`, with a line of space around it. A page that was just made
    // has no height yet, and starts at the top.
    function reveal(item: Item) {
        if (height <= 0)
            return
        const top = item.mapToItem(contentItem, 0, 0).y - metrics.height
        const bottom = top + item.height + 2 * metrics.height
        const lowest = Math.max(0, contentHeight - height)
        if (top < contentY)
            contentY = Math.max(0, top)
        else if (bottom > contentY + height)
            contentY = Math.min(lowest, bottom - height)
    }

    contentWidth: width
    clip: true
    boundsBehavior: Flickable.StopAtBounds
    ScrollBar.vertical: ScrollBar {}

    onFocusItemChanged: {
        for (let item = focusItem; item; item = item.parent) {
            if (item === contentItem) {
                reveal(focusItem)
                return
            }
        }
    }

    FontMetrics { id: metrics }
}
