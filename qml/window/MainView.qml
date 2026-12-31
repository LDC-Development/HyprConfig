pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprConfig.Core
import HyprConfig.Controls

// Everything inside the main window (docs/ui-design.md §3): one tab per program, in the order of
// the bridge, and the view of the open one.
Item {
    id: mainView

    required property var targets // Target objects

    // The programs that have a tab: all but the ones that are not installed. The ids come first, as
    // one text, so the tabs are only made again when the set of programs changes, not whenever a
    // status does.
    readonly property string tabIds: targets.filter(t => isInstalled(t)).map(t => t.id).join(" ")
    readonly property var tabTargets: tabIds.split(" ").map(id => targets.find(t => t.id === id))
                                                       .filter(t => t !== undefined)
    // The tab the user picked. The open one is another when that program has no tab (any more).
    property Target pickedTarget: null
    readonly property Target currentTarget: tabTargets.includes(pickedTarget) ? pickedTarget
                                          : tabTargets.length > 0 ? tabTargets[0] : null

    // The window can close now, after mayClose() said that it could not yet.
    signal closeAgreed()

    readonly property bool busy: targets.some(t => t.busy)
    property bool waitingToClose: false // for an operation that runs
    property bool closing: false        // the user agreed to lose the changes

    onBusyChanged: {
        if (busy || !waitingToClose)
            return
        waitingToClose = false
        // Not before the tab of that program has shown how the operation ended.
        Qt.callLater(() => {
            if (mayClose())
                closeAgreed()
        })
    }

    // Whether the window can close now. When it can't, this asks the user about the unsaved changes,
    // or waits for a save to end: closing in the middle of one could lose it without a word.
    function mayClose(): bool {
        if (closing)
            return true
        WindowUtil.takeWhatIsTyped(mainView)
        waitingToClose = busy
        if (busy)
            return false
        if (!targets.some(t => t.hasUnsavedChanges))
            return true
        closeDialog.open()
        return false
    }

    // While the core is still looking, a program counts as installed.
    function isInstalled(target: Target): bool {
        return target.status !== Target.Unsupported
               || !target.problems.some(p => p.code === Issue.NotInstalled)
    }

    FontMetrics { id: metrics }

    MessagePage {
        objectName: "emptyPage"
        anchors.fill: parent
        visible: mainView.currentTarget === null
        heading: qsTr("Nothing to configure")
        lines: mainView.targets.length === 0
               ? [qsTr("HyprConfig is in early development and can't configure any program yet.")]
               : [qsTr("None of the programs HyprConfig can configure is installed: %1.")
                  .arg(mainView.targets.map(t => t.title).join(", "))]
    }

    ColumnLayout {
        anchors.fill: parent
        visible: mainView.currentTarget !== null
        spacing: 0

        TabBar {
            id: tabBar

            function pick(index: int) {
                if (index < 0 || index >= count)
                    return
                mainView.pickedTarget = mainView.tabTargets[index]
                const tab = itemAt(index) as TabButton
                tab.forceActiveFocus(Qt.TabFocusReason)
                // The bar has moved the focus with its current item, but not said why.
                tab.focusReason = Qt.TabFocusReason
            }

            objectName: "tabBar"
            Layout.fillWidth: true
            currentIndex: mainView.tabTargets.indexOf(mainView.currentTarget)

            Repeater {
                model: mainView.tabTargets

                // Like the sidebar, the bar is one stop for the keyboard: Tab goes to the open tab,
                // Left and Right pick another. The bar's own keys would only move its mark.
                TabButton {
                    id: tab

                    required property int index
                    required property Target modelData

                    objectName: "tab"
                    width: Math.max(implicitWidth, metrics.averageCharacterWidth * 20)
                    horizontalPadding: metrics.averageCharacterWidth * 2
                    verticalPadding: metrics.height * 0.4
                    focusPolicy: modelData === mainView.currentTarget ? Qt.StrongFocus : Qt.ClickFocus
                    text: modelData.title
                    Accessible.name: modelData.hasUnsavedChanges ? qsTr("%1, unsaved changes").arg(modelData.title)
                                                                 : modelData.title
                    contentItem: RowLayout {
                        spacing: 6

                        PlainLabel {
                            Layout.fillWidth: true
                            text: tab.text
                            font: tab.font
                            color: tab.palette.buttonText
                            horizontalAlignment: Text.AlignHCenter
                        }
                        PlainLabel {
                            objectName: "changedMarker"
                            visible: tab.modelData.hasUnsavedChanges
                            text: "●"
                            color: tab.palette.highlight
                            Accessible.ignored: true
                        }
                    }
                    onClicked: mainView.pickedTarget = modelData
                    Keys.onLeftPressed: tabBar.pick(index - 1)
                    Keys.onRightPressed: tabBar.pick(index + 1)

                    FocusFrame { control: tab }
                }
            }
        }

        // Every program keeps its view, so going back to a tab finds the page as it was left.
        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true

            Repeater {
                model: mainView.targets

                TargetView {
                    required property Target modelData

                    objectName: "targetView"
                    anchors.fill: parent
                    target: modelData
                    others: mainView.tabTargets.filter(t => t !== modelData)
                    visible: modelData === mainView.currentTarget
                }
            }
        }
    }

    ConfirmDialog {
        id: closeDialog
        objectName: "closeDialog"
        title: qsTr("Quit without saving?")
        message: qsTr("These programs have unsaved changes: %1.")
                 .arg(mainView.targets.filter(t => t.hasUnsavedChanges)
                              .map(t => t.title + " (" + WindowUtil.changeCount(t) + ")").join(", "))
        confirmText: qsTr("Quit without saving")
        onConfirmed: {
            mainView.closing = true
            mainView.closeAgreed()
        }
    }
}
