pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprConfig.Core
import HyprConfig.Controls

// The bar at the bottom of a tab (docs/ui-design.md §7): what is not saved yet in its program, and
// the buttons. It only says what the user picks; TargetView does it.
Rectangle {
    id: bar

    required property Target target
    property var others: []         // the programs of the other tabs
    property bool reviewing: false  // the review page is open
    property string workingText: "" // what the target is doing while it is busy
    property string resultText: ""  // what it did last

    signal reviewRequested()
    signal discardRequested()
    signal saveRequested()
    signal undoRequested()

    readonly property bool ready: target.status === Target.Ready
    readonly property bool dirty: target.hasUnsavedChanges
    readonly property bool untested: target.versionState === Target.VersionUntested && !target.untestedConfirmed
    readonly property bool conflicted: WindowUtil.count(target.conflicts) > 0
    readonly property bool hasBackups: WindowUtil.count(target.backups) > 0
    readonly property bool canSave: ready && dirty && !target.busy && !untested && !conflicted
    // Undoing makes a backup of what it takes back, so after it the newest backup has that. The next
    // undo puts it there again, the one after that takes it back, and so on.
    readonly property bool undone: {
        let restores = 0
        for (const backup of target.backups) {
            if (backup.reason !== Backup.Restore)
                break
            ++restores
        }
        return restores % 2 === 1
    }
    readonly property string statusText: {
        if (target.busy)
            return workingText
        if (dirty)
            return qsTr("%1: %n unsaved change(s)", "", WindowUtil.changeCount(target)).arg(target.title)
        if (!ready && hasBackups)
            return qsTr("The newest backup is from %1.")
                   .arg(target.backups[0].time.toLocaleString(Qt.locale(), Locale.ShortFormat))
        return resultText.length > 0 ? resultText : qsTr("Everything is saved.")
    }
    readonly property string detailText: {
        if (!dirty || target.busy)
            return ""
        if (!ready)
            return qsTr("They can be saved once the file can be read again.")
        if (conflicted)
            return qsTr("Choose which values to keep before you save.")
        if (untested)
            return qsTr("To save, accept this version of %1 in the message above.").arg(target.title)
        return others.filter(t => t.hasUnsavedChanges)
                     .map(t => qsTr("%1 also has %n unsaved change(s).", "", WindowUtil.changeCount(t)).arg(t.title))
                     .join(" ")
    }

    // The bar takes the focus of a button that goes away, so the next Tab finds the button that came
    // instead. Otherwise it would start at the top of the window. A button that is off, as while a
    // save runs, has `focus` but no `activeFocus`.
    function takeFocusFrom(button: Button) {
        if (!button.visible && button.focus)
            forceActiveFocus()
    }

    // Two lines of text or one, the bar stays as high as it is.
    implicitHeight: Math.max(layout.implicitHeight, metrics.height * 2.2) + metrics.height
    color: palette.window
    // Tab goes on from here while the bar has the focus, but never stops here by itself.
    activeFocusOnTab: activeFocus
    Accessible.role: Accessible.StatusBar
    Accessible.name: statusText + " " + detailText

    FontMetrics { id: metrics }

    Rectangle {
        width: parent.width
        height: 1
        color: bar.palette.mid
    }

    RowLayout {
        id: layout
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        anchors.leftMargin: metrics.averageCharacterWidth * 2
        anchors.rightMargin: metrics.averageCharacterWidth * 2
        spacing: metrics.averageCharacterWidth

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 2

            PlainLabel {
                objectName: "barStatus"
                Layout.fillWidth: true
                elide: Text.ElideRight
                font.bold: bar.dirty
                text: bar.statusText
            }
            PlainLabel {
                objectName: "barDetail"
                Layout.fillWidth: true
                visible: text.length > 0
                elide: Text.ElideRight
                opacity: 0.72
                text: bar.detailText
            }
        }

        PlainButton {
            id: undoButton
            objectName: "undoLastSave"
            visible: !bar.dirty && (bar.ready || bar.hasBackups)
            enabled: bar.target.canUndo
            text: !bar.ready ? qsTr("Restore it") : bar.undone ? qsTr("Redo last save") : qsTr("Undo last save")
            onClicked: bar.undoRequested()
            onVisibleChanged: bar.takeFocusFrom(undoButton)
        }
        PlainButton {
            id: reviewButton
            objectName: "review"
            visible: bar.dirty && bar.ready && !bar.reviewing
            text: qsTr("Review")
            Accessible.name: qsTr("Review the changes to %1").arg(bar.target.title)
            onClicked: bar.reviewRequested()
            onVisibleChanged: bar.takeFocusFrom(reviewButton)
        }
        PlainButton {
            id: discardButton
            objectName: "discard"
            visible: bar.dirty
            enabled: !bar.target.busy
            text: qsTr("Discard")
            Accessible.name: qsTr("Discard the changes to %1").arg(bar.target.title)
            onClicked: bar.discardRequested()
            onVisibleChanged: bar.takeFocusFrom(discardButton)
        }
        PlainButton {
            id: saveButton
            objectName: "save"
            visible: bar.dirty && bar.ready
            enabled: bar.canSave
            highlighted: true
            text: qsTr("Save")
            Accessible.name: qsTr("Save the changes to %1").arg(bar.target.title)
            onClicked: bar.saveRequested()
            onVisibleChanged: bar.takeFocusFrom(saveButton)
        }
    }
}
