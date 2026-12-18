import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// The bar at the bottom of a tab: what is not saved yet, and the buttons. It saves and undoes only
// this tab's program.
Rectangle {
    id: bar

    required property var target
    property var others: []
    property bool reviewing: false
    signal reviewRequested()

    readonly property bool dirty: target.hasUnsavedChanges
    readonly property string statusText: {
        target.revision
        if (dirty) {
            const n = target.changeCount
            return n === 1 ? qsTr("%1: 1 unsaved change").arg(target.title)
                           : qsTr("%1: %2 unsaved changes").arg(target.title).arg(n)
        }
        return target.lastMessage.length > 0 ? target.lastMessage : qsTr("Everything is saved.")
    }
    readonly property string detailText: {
        if (dirty && target.saveBlocked)
            return qsTr("Confirm the %1 version in the message above to save.").arg(target.title)
        const lines = []
        for (const o of others) {
            o.revision
            if (o.hasUnsavedChanges)
                lines.push(o.changeCount === 1 ? qsTr("%1 also has 1 unsaved change.").arg(o.title)
                                               : qsTr("%1 also has %2 unsaved changes.").arg(o.title).arg(o.changeCount))
        }
        return lines.join(" ")
    }

    implicitHeight: layout.implicitHeight + 16
    color: palette.window

    Rectangle {
        anchors.top: parent.top
        width: parent.width
        height: 1
        color: bar.palette.mid
    }

    RowLayout {
        id: layout
        anchors.fill: parent
        anchors.margins: 8
        anchors.leftMargin: 14
        anchors.rightMargin: 14
        spacing: 8

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 0

            PlainLabel {
                Layout.fillWidth: true
                elide: Text.ElideRight
                text: bar.statusText
                font.bold: bar.dirty
            }
            PlainLabel {
                Layout.fillWidth: true
                elide: Text.ElideRight
                visible: text.length > 0
                opacity: 0.72
                text: bar.detailText
            }
        }

        Button {
            visible: !bar.dirty
            enabled: bar.target.canUndo
            text: qsTr("Undo last save")
            onClicked: bar.target.undoLastSave()
        }
        Button {
            visible: bar.dirty && !bar.reviewing
            text: qsTr("Review")
            onClicked: bar.reviewRequested()
        }
        Button {
            visible: bar.dirty
            text: qsTr("Discard")
            onClicked: discardDialog.open()
        }
        Button {
            visible: bar.dirty
            enabled: !bar.target.saveBlocked
            highlighted: true
            text: qsTr("Save")
            onClicked: bar.target.save()
        }
    }

    Dialog {
        id: discardDialog
        width: 420
        parent: Overlay.overlay
        anchors.centerIn: parent
        modal: true
        title: qsTr("Discard changes?")
        standardButtons: Dialog.Discard | Dialog.Cancel
        onDiscarded: {
            bar.target.discardChanges()
            close()
        }

        PlainLabel {
            width: 360
            wrapMode: Text.Wrap
            text: bar.target.changeCount === 1
                  ? qsTr("The unsaved change to %1 will be lost.").arg(bar.target.title)
                  : qsTr("All %1 unsaved changes to %2 will be lost.").arg(bar.target.changeCount).arg(bar.target.title)
        }
    }
}
