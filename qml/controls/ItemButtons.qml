import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// The buttons of an item in a list or a map: move it up or down when the order counts, and remove it.
RowLayout {
    id: buttons

    required property string name // of the item, for a screen reader and the tooltip
    property int index: 0
    property int count: 1
    property bool ordered: false
    property bool removable: true

    // Why the button in use has the focus, or -1 when none of them has it.
    readonly property int focusedReason: {
        const button = [upButton, downButton, removeButton].find(b => b.activeFocus)
        return button ? button.focusReason : -1
    }

    signal movePicked(to: int)
    signal removePicked()

    // After a move, the focus stays on the item: on the same button, or on the other one at an end.
    function focusMove(up: bool, reason: int) {
        const button = up ? (upButton.enabled ? upButton : downButton) : (downButton.enabled ? downButton : upButton)
        button.forceActiveFocus(reason)
    }
    function focusRemove(reason: int) {
        removeButton.forceActiveFocus(reason)
    }

    spacing: 0

    ToolButton {
        id: upButton
        objectName: "moveUp"
        visible: buttons.ordered
        enabled: buttons.index > 0
        text: "↑"
        Accessible.name: qsTr("Move %1 up").arg(buttons.name)
        onClicked: buttons.movePicked(buttons.index - 1)
        PlainToolTip {
            visible: upButton.hovered
            text: qsTr("Move up")
        }
    }
    ToolButton {
        id: downButton
        objectName: "moveDown"
        visible: buttons.ordered
        enabled: buttons.index < buttons.count - 1
        text: "↓"
        Accessible.name: qsTr("Move %1 down").arg(buttons.name)
        onClicked: buttons.movePicked(buttons.index + 1)
        PlainToolTip {
            visible: downButton.hovered
            text: qsTr("Move down")
        }
    }
    ToolButton {
        id: removeButton
        objectName: "remove"
        enabled: buttons.removable
        text: "×"
        Accessible.name: qsTr("Remove %1").arg(buttons.name)
        onClicked: buttons.removePicked()
        PlainToolTip {
            visible: removeButton.hovered
            text: qsTr("Remove")
        }
    }
}
