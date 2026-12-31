pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import HyprConfig.Controls

// Asks before something that loses work (docs/ui-design.md §9).
Dialog {
    id: dialog

    required property string message
    required property string confirmText

    signal confirmed()

    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(metrics.averageCharacterWidth * 64,
                    (parent ? parent.width : 0) - metrics.averageCharacterWidth * 4)
    modal: true
    focus: true // and it gives the focus back when it closes
    // The keyboard starts on the safe answer.
    onOpened: cancelButton.forceActiveFocus(Qt.TabFocusReason)
    onAccepted: confirmed()

    readonly property real edge: metrics.height * 0.9

    padding: edge
    // The one of the style has no visible edge on a dark palette.
    background: Rectangle {
        color: dialog.palette.window
        radius: 6
        border.color: Qt.alpha(dialog.palette.windowText, 0.25)
    }
    Overlay.modal: Rectangle { color: Qt.alpha("black", 0.4) }
    // The one of the style reads markup in the title.
    header: PlainLabel {
        padding: dialog.edge
        bottomPadding: 0
        elide: Text.ElideRight
        font.bold: true
        text: dialog.title
        Accessible.ignored: true // the dialog has this name
    }
    footer: DialogButtonBox {
        padding: dialog.edge
        topPadding: 0
        PlainButton {
            objectName: "confirm"
            text: dialog.confirmText
            DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole
        }
        PlainButton {
            id: cancelButton
            objectName: "cancel"
            text: qsTr("Cancel")
            DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
        }
    }

    FontMetrics { id: metrics }

    // Only made while the dialog is open. The height of a text in several lines follows its width, and
    // a dialog that is not in the window yet has none: it would change its height while it works it
    // out.
    Loader {
        active: dialog.visible
        sourceComponent: PlainLabel {
            objectName: "question"
            width: dialog.availableWidth
            wrapMode: Text.Wrap
            text: dialog.message
        }
    }
}
