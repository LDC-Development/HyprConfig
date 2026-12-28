pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import QtQuick.Templates as T
import HyprConfig.Core

// What the tab of one program shows: its pages on the left, the messages, the open page, and the bar
// that saves. While there are no options to show, it says why instead.
Item {
    id: targetView

    required property Target target
    property var others: [] // the programs of the other tabs

    // A status the UI does not know counts as not ready (ui-bridge.md §13).
    readonly property bool ready: target.status === Target.Ready
    // A page with nothing to show has no entry: every option on it may be hidden, for example
    // because the installed version does not have them.
    readonly property var pages: Array.from(target.pages)
                                 .filter(p => p.sections.some(s => s.options.some(o => !o.hidden)))
    // The page the user picked. The open one is another while that one is not there.
    property OptionPage pickedPage: null
    readonly property OptionPage currentPage: pages.includes(pickedPage) ? pickedPage
                                            : pages.length > 0 ? pages[0] : null
    // What has the place of the open page: the review page, or the page of a list with its items.
    property bool reviewing: false
    property Option openList: null
    property Item listOpener: null // what opened the list, which gets the focus back

    // The operation that runs (ui-bridge.md §9.3): what to say meanwhile, and once it is done.
    property string workingText: ""
    property string doneText: ""
    // What the last one did, or why it did nothing.
    property string resultText: ""
    property list<issue> resultIssues: []

    function save() {
        workingText = qsTr("Saving…")
        doneText = qsTr("Saved at %1.")
        resultIssues = target.save().issues
    }
    function undoLastSave() {
        workingText = qsTr("Restoring the backup…")
        doneText = bar.undone ? qsTr("Saved again at %1.") : qsTr("The last save was undone at %1.")
        resultIssues = target.undoLastSave().issues
    }
    function discard() {
        target.discardChanges()
        resultIssues = []
        reviewing = false
    }
    // Why the control in use has the focus. A page that opens goes on with it: after the keyboard,
    // the user sees where the focus is.
    function reasonOfFocus(): int {
        const item = Window.activeFocusItem as T.Control
        return item ? item.focusReason : Qt.OtherFocusReason
    }
    function openReview() {
        const reason = reasonOfFocus()
        openList = null
        reviewing = true
        const page = reviewLoader.item as ReviewPage
        page.takeFocus(reason)
    }
    function closeReview() {
        reviewing = false
        bar.forceActiveFocus()
    }
    function showList(option: Option) {
        const reason = reasonOfFocus()
        listOpener = Window.activeFocusItem
        openList = option
        const page = listLoader.item as ListPage
        page.takeFocus(reason)
    }
    function closeList() {
        const reason = reasonOfFocus()
        openList = null
        if (listOpener)
            listOpener.forceActiveFocus(reason)
    }
    function now(): string {
        return new Date().toLocaleTimeString(Qt.locale(), Locale.ShortFormat)
    }

    Connections {
        target: targetView.target

        function onOperationFinished(result: operationResult) {
            const done = result.outcome === Operation.Done
            // With Done, the issues are notes that the target has in its notices too.
            targetView.resultIssues = done ? [] : result.issues
            if (done) {
                // Something else may have started this one, and then there is nothing to say.
                targetView.resultText = targetView.doneText.length > 0 ? targetView.doneText.arg(targetView.now()) : ""
                targetView.doneText = ""
                targetView.reviewing = false
            } else if (result.outcome === Operation.NeedsConfirmation && result.operation === Operation.Save) {
                replaceDialog.message = qsTr("%1 The backup keeps the version that is there now.").arg(result.issues[0].message)
                replaceDialog.open()
            } else if (WindowUtil.count(targetView.target.conflicts) > 0) {
                targetView.openReview()
            }
        }
        function onReloadedFromDisk(files: list<string>) {
            targetView.resultText = qsTr("Another program changed %1 at %2.").arg(files.join(", ")).arg(targetView.now())
        }
    }

    Shortcut {
        sequences: [StandardKey.Save]
        enabled: targetView.visible && targetView.ready
        onActivated: {
            WindowUtil.takeWhatIsTyped(bar)
            if (bar.canSave)
                targetView.save()
        }
    }

    FontMetrics { id: metrics }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0

            Sidebar {
                objectName: "sidebar"
                Layout.preferredWidth: metrics.averageCharacterWidth * 26
                Layout.fillHeight: true
                visible: targetView.ready
                pages: targetView.pages
                currentPage: targetView.currentPage
                pageCovered: targetView.reviewing
                onPagePicked: page => {
                    targetView.pickedPage = page
                    targetView.reviewing = false
                    targetView.openList = null
                }
            }
            Rectangle {
                Layout.fillHeight: true
                visible: targetView.ready
                implicitWidth: 1
                color: targetView.palette.mid
            }

            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 0

                Messages {
                    objectName: "messages"
                    Layout.fillWidth: true
                    // Many messages scroll, so there is always room for the options.
                    Layout.maximumHeight: targetView.height * 0.4
                    target: targetView.target
                    resultIssues: targetView.resultIssues
                    reviewing: targetView.reviewing
                    onReviewRequested: targetView.openReview()
                    onResultClosed: targetView.resultIssues = []
                }
                StatusPage {
                    objectName: "statusPage"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    visible: !targetView.ready
                    title: targetView.target.title
                    status: targetView.target.status
                    problems: targetView.target.problems
                }
                PageView {
                    objectName: "pageView"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    visible: targetView.ready && !targetView.reviewing && targetView.openList === null
                    page: targetView.currentPage
                    onListRequested: option => targetView.showList(option)
                }
                Loader {
                    id: listLoader
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    active: targetView.openList !== null
                    visible: targetView.ready && active
                    sourceComponent: ListPage {
                        objectName: "listPage"
                        option: targetView.openList
                        onBackRequested: targetView.closeList()
                    }
                }
                Loader {
                    id: reviewLoader
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    active: targetView.reviewing
                    visible: targetView.ready && active
                    sourceComponent: ReviewPage {
                        objectName: "reviewPage"
                        target: targetView.target
                        onBackRequested: targetView.closeReview()
                    }
                }
            }
        }

        BottomBar {
            id: bar
            objectName: "bottomBar"
            Layout.fillWidth: true
            // Without options to show, only when there is something to discard or to put back.
            visible: targetView.ready || targetView.target.hasUnsavedChanges || hasBackups
            target: targetView.target
            others: targetView.others
            reviewing: targetView.reviewing
            workingText: targetView.workingText
            resultText: targetView.resultText
            onReviewRequested: targetView.openReview()
            onDiscardRequested: discardDialog.open()
            onSaveRequested: targetView.save()
            onUndoRequested: targetView.undoLastSave()
        }
    }

    ConfirmDialog {
        id: discardDialog
        objectName: "discardDialog"
        title: qsTr("Discard the changes?")
        message: qsTr("%n unsaved change(s) to %1 will be lost.", "", WindowUtil.changeCount(targetView.target))
                 .arg(targetView.target.title)
        confirmText: qsTr("Discard")
        onConfirmed: targetView.discard()
    }
    // The user, or another program, changed a file that HyprConfig writes (ui-bridge.md §10.3).
    ConfirmDialog {
        id: replaceDialog
        objectName: "replaceDialog"
        title: qsTr("Replace the changed file?")
        message: ""
        confirmText: qsTr("Replace it")
        onConfirmed: {
            targetView.target.acceptChangedOwnFile()
            targetView.save()
        }
    }
}
