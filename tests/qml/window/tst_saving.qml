import QtQuick
import QtQuick.Controls
import QtTest
import HyprConfig.Core
import HyprConfig.Window

// Saving in the main window (docs/ui-design.md §7 and §9): the bar, the messages, the review page and
// the questions. Every test has new targets with real files in a temporary folder (bench.h).
Item {
    id: root
    width: 1000
    height: 700

    Component { id: mainComp; MainView { anchors.fill: parent } }
    TextField { id: elsewhere }

    WindowTestCase {
        id: testCase
        name: "Saving"
        stage: root

        // The view of new targets. `view.currentTarget` is the first one.
        function show(...targets) {
            const view = createTemporaryObject(mainComp, root, { targets: targets })
            verify(view !== null)
            settle()
            return view
        }
        function edit(target, id, value) {
            const result = target.option(id).set(value)
            verify(result.ok, id)
            settle()
        }
        function status(view) { return texts(view, "barStatus").join(" | ") }
        function detail(view) { return texts(view, "barDetail").join(" | ") }
        // The buttons of the bar that the user can see, with () around those that are off.
        function buttons(view) {
            const bar = shown(view, "bottomBar")[0]
            const all = []
            for (const name of ["undoLastSave", "review", "discard", "save"])
                for (const button of shown(bar, name))
                    all.push(button.enabled ? button.text : "(" + button.text + ")")
            return all.join(" ")
        }
        function press(view, name) {
            const items = shown(view, name)
            verify(items.length > 0, "there is a " + name)
            mouseClick(items[0])
            settle()
        }
        function save(view) {
            press(view, "save")
            tryCompare(view.currentTarget, "busy", false)
            settle()
        }
        function messages(view) { return texts(view, "messageText") }
        // The text of the only message there is.
        function message(view) {
            const all = messages(view)
            compare(all.length, 1, all.join("\n"))
            return all[0]
        }
        function dialog(view, name) {
            // Dialogs are in the overlay of the window, not in the view.
            const question = shown(view.Overlay.overlay, "question")
            compare(question.length, 1, name)
            return question[0].text
        }
        function answer(view, button) {
            const items = shown(view.Overlay.overlay, button)
            compare(items.length, 1, button)
            mouseClick(items[0])
            tryVerify(() => shown(view.Overlay.overlay, "question").length === 0)
            settle()
        }
        function json(text) { return JSON.parse(text) }
        // What the review page lists: "Title | Page › Section" and "scope: before → after".
        function review(view) {
            const page = shown(view, "reviewPage")
            if (page.length === 0)
                return null
            const lines = []
            for (const row of shown(page[0], "change")) {
                if (shown(row, "reviewTitle").length > 0)
                    lines.push(texts(row, "reviewTitle")[0] + " | " + texts(row, "reviewPlace")[0])
                lines.push(texts(row, "changeScope")[0] + ": " + texts(row, "changeValues")[0])
            }
            return lines
        }

        // ---- The bar -------------------------------------------------------------------------

        function test_nothingToSave() {
            const view = show(Bench.target())
            compare(status(view), "Everything is saved.")
            compare(detail(view), "")
            compare(buttons(view), "(Undo last save)")
            compare(messages(view), [])
        }

        function test_countsTheChanges() {
            const target = Bench.target()
            const view = show(target)
            edit(target, "panel.height", 5)
            compare(status(view), "Bench: 1 unsaved change")
            compare(buttons(view), "Review Discard Save")
            // The same option on a monitor is another change.
            verify(target.setScopeMonitor("DP-1").ok)
            edit(target, "panel.height", 6)
            compare(status(view), "Bench: 2 unsaved changes")
            verify(target.option("panel.height").revert().ok)
            verify(target.setScopeMonitor("").ok)
            verify(target.option("panel.height").revert().ok)
            settle()
            compare(status(view), "Everything is saved.")
        }

        function test_namesTheOtherPrograms() {
            const first = Bench.target()
            const second = Bench.target("", "Other")
            const view = show(first, second)
            edit(second, "panel.height", 5)
            compare(status(view), "Everything is saved.")
            compare(detail(view), "", "the mark on the other tab is enough")
            edit(first, "panel.height", 5)
            compare(detail(view), "Other also has 1 unsaved change.")
            edit(second, "panel.gap", 5)
            compare(detail(view), "Other also has 2 unsaved changes.")
            clickOn(view, "tab", "Other")
            compare(status(view), "Other: 2 unsaved changes")
            compare(detail(view), "Bench also has 1 unsaved change.")
            // It saves only its own tab.
            save(view)
            verify(second.ownContent().length > 0)
            compare(first.content(), "")
            verify(first.hasUnsavedChanges)
        }

        // The page must not move up and down while the user edits.
        function test_barKeepsItsHeight() {
            const first = Bench.target()
            const second = Bench.target("", "Other")
            const view = show(first, second)
            const bar = shown(view, "bottomBar")[0]
            const height = bar.height
            edit(first, "panel.height", 5)
            compare(bar.height, height)
            edit(second, "panel.height", 5)
            compare(bar.height, height)
        }

        // ---- Saving and undoing --------------------------------------------------------------

        function test_saveAndUndo() {
            const target = Bench.target('{"height": 3, "other": true}')
            const view = show(target)
            edit(target, "panel.height", 5)
            save(view)
            compare(json(target.content()), { height: 5, other: true })
            verify(/^Saved at .+\.$/.test(status(view)), status(view))
            compare(buttons(view), "Undo last save")
            compare(messages(view), [])

            press(view, "undoLastSave")
            tryCompare(target, "busy", false)
            settle()
            compare(json(target.content()), { height: 3, other: true })
            verify(/^The last save was undone at .+\.$/.test(status(view)), status(view))

            // Another undo would only bring the save back, and the button says so.
            compare(buttons(view), "Redo last save")
            press(view, "undoLastSave")
            tryCompare(target, "busy", false)
            settle()
            compare(json(target.content()), { height: 5, other: true })
            verify(/^Saved again at .+\.$/.test(status(view)), status(view))
            compare(buttons(view), "Undo last save")

            // After a new save, undo is about that one.
            press(view, "undoLastSave")
            tryCompare(target, "busy", false)
            edit(target, "panel.height", 8)
            save(view)
            compare(buttons(view), "Undo last save")
        }

        // One that something else started, as a migration will be, is no save.
        function test_operationOfSomethingElse() {
            const target = Bench.target()
            const view = show(target)
            edit(target, "panel.height", 5)
            save(view)
            verify(/^Saved at/.test(status(view)))
            verify(target.undoLastSave().ok)
            tryCompare(target, "busy", false)
            settle()
            compare(status(view), "Everything is saved.")
        }

        function test_whileASaveRuns() {
            const target = Bench.target()
            target.holdAnswer()
            const view = show(target)
            edit(target, "panel.height", 5)
            press(view, "save")
            verify(target.busy)
            compare(status(view), "Saving…")
            compare(detail(view), "")
            tryCompare(target, "hasUnsavedChanges", false)
            settle()
            compare(status(view), "Saving…", "until the program has the values too")
            compare(buttons(view), "(Undo last save)")
            target.answer()
            tryVerify(() => /^Saved at/.test(status(view)))
            target.holdAnswer()
            press(view, "undoLastSave")
            compare(status(view), "Restoring the backup…")
            tryVerify(() => json(target.content() || "{}").height === undefined)
            target.answer()
        }

        function test_saveFromTheKeyboard() {
            const target = Bench.target()
            const view = show(target)
            // Without a change it does nothing.
            keyClick(Qt.Key_S, Qt.ControlModifier)
            verify(!target.busy)
            compare(messages(view), [])
            // A text counts as a change once the focus leaves its field, so this has to take care
            // of one that is being typed. The user stays in the field.
            const row = shown(view, "optionRow").find(r => r.option.id === "panel.name")
            const field = shown(row, "field")[0]
            field.forceActiveFocus()
            field.selectAll()
            for (const letter of ["b", "a", "r"])
                keyClick(letter)
            verify(!target.hasUnsavedChanges)
            keyClick(Qt.Key_S, Qt.ControlModifier)
            tryVerify(() => /^Saved at/.test(status(view)))
            compare(json(target.content()), { name: "bar" })
            verify(field.activeFocus)
        }

        // A button that goes away must not keep the keyboard.
        function test_focusAfterSaving() {
            const target = Bench.target()
            const view = show(target)
            edit(target, "panel.height", 5)
            const button = shown(view, "save")[0]
            button.forceActiveFocus(Qt.TabFocusReason)
            keyClick(Qt.Key_Space)
            tryVerify(() => /^Saved at/.test(status(view)))
            verify(!button.activeFocus)
            keyClick(Qt.Key_Tab)
            verify(shown(view, "undoLastSave")[0].activeFocus, "the next button of the bar")
        }

        function test_discardAsks() {
            const target = Bench.target()
            const view = show(target)
            edit(target, "panel.height", 5)
            edit(target, "panel.gap", 5)
            press(view, "discard")
            compare(dialog(view), "2 unsaved changes to Bench will be lost.")
            answer(view, "cancel")
            verify(target.hasUnsavedChanges)
            press(view, "discard")
            answer(view, "confirm")
            verify(!target.hasUnsavedChanges)
            compare(target.content(), "")
            compare(status(view), "Everything is saved.")
        }

        // A question in several lines makes the dialog higher, and nothing is cut.
        function test_longQuestion() {
            const title = "A program with a name that does not fit in one line of the question, whatever the font is"
            const target = Bench.target("", title)
            const view = show(target)
            view.anchors.fill = undefined
            view.width = 700
            view.height = 500
            settle()
            edit(target, "panel.height", 5)
            press(view, "discard")
            compare(dialog(view), "1 unsaved change to " + title + " will be lost.")
            const question = shown(view.Overlay.overlay, "question")[0]
            verify(question.lineCount > 1)
            const bottom = question.mapToItem(root, 0, question.height).y
            verify(shown(view.Overlay.overlay, "cancel")[0].mapToItem(root, 0, 0).y >= bottom, "the buttons are under it")
            answer(view, "cancel")
        }

        // Enter must not lose anything.
        function test_enterCancels() {
            const target = Bench.target()
            const view = show(target)
            edit(target, "panel.height", 5)
            press(view, "discard")
            tryVerify(() => shown(view.Overlay.overlay, "cancel")[0].activeFocus)
            keyClick(Qt.Key_Space)
            tryVerify(() => shown(view.Overlay.overlay, "question").length === 0)
            verify(target.hasUnsavedChanges)
        }

        // ---- Messages ------------------------------------------------------------------------

        function test_untestedVersion() {
            const target = Bench.target("", "", true)
            const view = show(target)
            compare(message(view), "Bench 2.5.0 has not been tested with HyprConfig yet (tested: from 1.0.0, before 2.0.0). Some options may not match this version.")
            edit(target, "panel.height", 5)
            compare(buttons(view), "Review Discard (Save)")
            compare(detail(view), "To save, accept this version of Bench in the message above.")
            keyClick(Qt.Key_S, Qt.ControlModifier)
            verify(!target.busy)
            clickOn(view, "messageAction", "Use anyway")
            compare(messages(view), [])
            compare(detail(view), "")
            save(view)
            compare(json(target.content()), { height: 5 })
        }

        function test_noticeWithALine() {
            const target = Bench.target()
            target.sayAfterSaving(true, [Issue.OwnFileNotLoaded])
            const view = show(target)
            edit(target, "panel.gap", 5)
            save(view)
            verify(message(view).length > 0)
            const strip = shown(view, "message")[0]
            compare(strip.severity, MessageStrip.Warning)
            compare(texts(strip, "messageLine"), ['require("hyprconfig")'])
            press(view, "copyLine")
            elsewhere.clear()
            elsewhere.paste()
            compare(elsewhere.text, 'require("hyprconfig")')
            // Gone once the module no longer says it.
            target.sayAfterSaving(true)
            edit(target, "panel.gap", 6)
            save(view)
            compare(messages(view), [])
        }

        function test_failedReload() {
            const target = Bench.target()
            target.sayAfterSaving(false)
            const view = show(target)
            edit(target, "panel.gap", 5)
            save(view)
            verify(/^Saved at/.test(status(view)), "the values are in the file")
            compare(message(view), target.notices[0].message, "only once")
            compare(shown(view, "message")[0].severity, MessageStrip.Error)
        }

        function test_failedSave() {
            const target = Bench.target()
            const view = show(target)
            target.breakBackups()
            edit(target, "panel.height", 5)
            save(view)
            compare(message(view), "The backup could not be made, so nothing was changed.")
            compare(shown(view, "message")[0].severity, MessageStrip.Error)
            compare(status(view), "Bench: 1 unsaved change")
            compare(target.content(), "")
            press(view, "closeMessage")
            compare(messages(view), [])
            // And it goes away when there is nothing left to save.
            save(view)
            compare(messages(view).length, 1)
            press(view, "discard")
            answer(view, "confirm")
            compare(messages(view), [])
        }

        function test_restartNeeded() {
            const target = Bench.target()
            const view = show(target)
            edit(target, "system.slow", true)
            save(view)
            compare(message(view), "Saved. Takes effect after Bench restarts: Slow.")
            compare(shown(view, "message")[0].severity, MessageStrip.Information)
        }

        // Many of them must leave room for the options.
        function test_manyMessagesScroll() {
            const target = Bench.target("", "", true)
            target.sayAfterSaving(false, [Issue.OwnFileNotLoaded, Issue.OwnFileNotLoaded, Issue.OwnFileNotLoaded,
                                          Issue.OwnFileNotLoaded, Issue.OwnFileNotLoaded])
            const view = show(target)
            clickOn(view, "messageAction", "Use anyway")
            edit(target, "panel.gap", 5)
            save(view)
            compare(messages(view).length, 6)
            const page = shown(view, "pageView")[0]
            verify(page.height > view.height * 0.35, page.height + " of " + view.height)
            const list = shown(view, "messages")[0]
            verify(list.contentHeight > list.height)
        }

        // ---- The review page -----------------------------------------------------------------

        function test_review() {
            const target = Bench.target('{"height": 30, "secret": "abc"}')
            const view = show(target)
            edit(target, "panel.height", 40)
            verify(target.setScopeMonitor("DP-1").ok)
            edit(target, "panel.height", 50)
            verify(target.setScopeMonitor("").ok)
            verify(target.option("panel.name").set("bar").ok)
            verify(target.option("system.slow").set(true).ok)
            verify(target.option("system.secret").set("xyz").ok)
            press(view, "review")
            compare(texts(view, "reviewHeading"), ["Changes to Bench"])
            compare(review(view), [
                "Height | Panel › Look",
                "All monitors: 30 px  →  40 px",
                "DP-1: the global value  →  50 px",
                "Name | Panel › Look",
                "All monitors: the default, “none”  →  “bar”",
                "Slow | System",
                "All monitors: the default, Off  →  On",
                "Secret | System",
                "All monitors: ••••••  →  ••••••",
            ])
            compare(texts(view, "reviewApply"), ["needs a restart"])
            compare(shown(view, "pageView").length, 0)
            compare(buttons(view), "Discard Save", "Review is open already")
            verify(shown(view, "pageEntry").every(e => !e.highlighted))
            verify(!shown(view, "back")[0].visualFocus, "opened with the mouse")
            press(view, "back")
            compare(review(view), null)
            keyClick(Qt.Key_Tab)
            verify(shown(view, "review")[0].activeFocus, "back where the user came from")
            compare(shown(view, "pageView").length, 1)
            compare(shown(view, "pageEntry").map(e => e.highlighted), [true, false])
        }

        // A page gets the focus when it opens, before it has a height. That must not scroll it.
        function test_reviewStartsAtTheTop() {
            const target = Bench.target()
            const view = show(target)
            view.anchors.fill = undefined
            view.width = 1000
            view.height = 300
            for (const id of ["panel.height", "panel.gap"])
                edit(target, id, 5)
            edit(target, "system.slow", true)
            press(view, "review")
            const page = shown(view, "reviewPage")[0]
            verify(page.contentHeight > page.height, "it scrolls")
            compare(page.contentY, 0)
        }

        function test_reviewClosesWithAPage() {
            const target = Bench.target()
            const view = show(target)
            edit(target, "panel.height", 5)
            press(view, "review")
            clickOn(view, "pageEntry", "Panel") // the page that was open
            compare(review(view), null)
            press(view, "review")
            clickOn(view, "pageEntry", "System")
            compare(review(view), null)
            compare(texts(view, "pageTitle"), ["System"])
        }

        function test_undoOneChange() {
            const target = Bench.target('{"height": 30}')
            const view = show(target)
            edit(target, "panel.height", 40)
            verify(target.setScopeMonitor("DP-1").ok)
            edit(target, "panel.height", 50)
            verify(target.setScopeMonitor("").ok)
            edit(target, "panel.gap", 5)
            shown(view, "review")[0].forceActiveFocus(Qt.TabFocusReason)
            keyClick(Qt.Key_Space)
            settle()
            verify(shown(view, "back")[0].visualFocus)
            // From the keyboard, the focus goes on to the next one.
            const second = shown(view, "undoChange")[1]
            second.forceActiveFocus(Qt.TabFocusReason)
            keyClick(Qt.Key_Space)
            settle()
            compare(review(view), ["Height | Panel › Look", "All monitors: 30 px  →  40 px",
                                   "Gap | Panel › Look", "All monitors: the default, 2  →  5"])
            compare(target.scopeMonitor, "", "without another scope")
            verify(shown(view, "undoChange")[1].visualFocus)
            keyClick(Qt.Key_Space)
            settle()
            verify(shown(view, "undoChange")[0].visualFocus, "the last one that is left")
            keyClick(Qt.Key_Space)
            settle()
            verify(shown(view, "back")[0].visualFocus)
            compare(review(view), [])
            compare(texts(view, "reviewNote"), ["There is nothing left to review."])
            compare(status(view), "Everything is saved.")
        }

        function test_saveFromTheReview() {
            const target = Bench.target()
            const view = show(target)
            edit(target, "panel.height", 5)
            press(view, "review")
            save(view)
            compare(review(view), null, "back to the options")
            compare(json(target.content()), { height: 5 })
        }

        // ---- Files that another program changes ----------------------------------------------

        function test_readsAChangedFile() {
            const target = Bench.target('{"height": 3}')
            const view = show(target)
            target.put('{"height": 4}')
            tryVerify(() => target.option("panel.height").value === 4)
            settle()
            verify(/^Another program changed .*shell\.json at .+\.$/.test(status(view)), status(view))
            compare(messages(view), [])
        }

        function test_changeOfAnotherOption() {
            const target = Bench.target('{"height": 3}')
            const view = show(target)
            edit(target, "panel.name", "bar")
            target.put('{"height": 4}')
            tryCompare(target, "changedOnDisk", true)
            settle()
            compare(message(view), "Another program changed the settings of Bench. Your unsaved changes stay, and saving puts them on top.")
            compare(shown(view, "message")[0].severity, MessageStrip.Information)
            // The core looks at the file again first, and writes nothing (ui-bridge.md §10.2).
            save(view)
            verify(/so nothing was saved yet/.test(message(view)), message(view))
            compare(review(view), null, "there is nothing to choose")
            compare(json(target.content()), { height: 4 })
            save(view)
            compare(json(target.content()), { height: 4, name: "bar" })
            compare(messages(view), [])
        }

        // Both changed the height: 5 here, and 4 in the file, which had 3.
        function conflict() {
            const target = Bench.target('{"height": 3}')
            const view = show(target)
            edit(target, "panel.height", 5)
            edit(target, "panel.name", "bar")
            target.put('{"height": 4}')
            save(view)
            compare(target.conflicts.length, 1)
            return view
        }

        function test_conflict() {
            const view = conflict()
            const target = view.currentTarget
            // It leads to the choice by itself.
            compare(texts(view, "conflictNote"), ["Another program changed this one too (All monitors)."])
            compare(texts(view, "mine"), ["5 px"])
            compare(texts(view, "theirs"), ["4 px"])
            compare(review(view), ["Name | Panel › Look", "All monitors: the default, “none”  →  “bar”"])
            compare(message(view), "Another program changed 1 option that you changed too. Choose which values to keep, then save.")
            compare(shown(view, "messageAction").length, 0, "the choice is open")
            compare(buttons(view), "Discard (Save)")
            compare(detail(view), "Choose which values to keep before you save.")
            compare(json(target.content()), { height: 4 })
            press(view, "back")
            clickOn(view, "messageAction", "Choose")
            press(view, "keepMine")
            compare(shown(view, "conflict").length, 0)
            compare(review(view)[1], "All monitors: 4 px  →  5 px", "it is a change like the others now")
            save(view)
            compare(json(target.content()), { height: 5, name: "bar" })
            compare(messages(view), [])
        }

        function test_conflictForTheFile() {
            const view = conflict()
            const target = view.currentTarget
            press(view, "useTheirs")
            compare(target.conflicts.length, 0)
            compare(status(view), "Bench: 1 unsaved change")
            save(view)
            compare(json(target.content()), { height: 4, name: "bar" })
        }

        // A removed value has no value to show.
        function test_conflictWithARemovedValue() {
            const target = Bench.target('{"height": 3}')
            const view = show(target)
            verify(target.option("panel.height").reset().ok)
            target.put('{"height": 4}')
            save(view)
            compare(texts(view, "mine"), ["the default, 1 px"])
            compare(texts(view, "theirs"), ["4 px"])
        }

        // hyprconfig.lua, edited by hand.
        function test_changedOwnFile() {
            const target = Bench.target()
            const view = show(target)
            edit(target, "panel.gap", 5)
            save(view)
            const saved = target.ownContent()
            target.putOwn("-- by hand")
            edit(target, "panel.gap", 6)
            save(view)
            const question = dialog(view)
            verify(/own\.lua was changed outside HyprConfig/.test(question), question)
            verify(/The backup keeps/.test(question), question)
            answer(view, "cancel")
            compare(target.ownContent(), "-- by hand")
            compare(status(view), "Bench: 1 unsaved change")
            compare(messages(view).length, 1, "it still says why nothing was saved")
            save(view)
            answer(view, "confirm")
            tryVerify(() => !target.busy && !target.hasUnsavedChanges)
            settle()
            verify(target.ownContent() !== "-- by hand")
            compare(messages(view), [])
            // The version of the user is one undo away.
            press(view, "undoLastSave")
            tryCompare(target, "busy", false)
            compare(target.ownContent(), "-- by hand")
        }

        // ---- A program without options to show -----------------------------------------------

        function test_brokenFile() {
            const target = Bench.target('{"height": 3}')
            const view = show(target)
            edit(target, "panel.height", 5)
            save(view)
            target.put("{ broken")
            tryCompare(target, "status", Target.Failed)
            settle()
            compare(shown(view, "statusPage").length, 1)
            verify(/^The newest backup is from .+\.$/.test(status(view)), status(view))
            compare(buttons(view), "Restore it")
            press(view, "undoLastSave")
            tryCompare(target, "status", Target.Ready)
            compare(json(target.content()), { height: 3 })
        }

        function test_brokenFileWithChanges() {
            const target = Bench.target('{"height": 3}')
            const view = show(target)
            edit(target, "panel.height", 5)
            target.put("{ broken")
            save(view)
            compare(target.status, Target.Failed)
            compare(messages(view), [], "the page says what is wrong")
            compare(status(view), "Bench: 1 unsaved change")
            compare(detail(view), "They can be saved once the file can be read again.")
            compare(buttons(view), "Discard")
            press(view, "discard")
            answer(view, "confirm")
            compare(shown(view, "bottomBar").length, 0)
        }

        // ---- Closing the window --------------------------------------------------------------

        SignalSpy { id: agreed; signalName: "closeAgreed" }

        function test_closeWithoutChanges() {
            const view = show(Bench.target())
            verify(view.mayClose())
        }

        function test_closeAsks() {
            const first = Bench.target()
            const second = Bench.target("", "Other")
            const view = show(first, second)
            agreed.target = view
            agreed.clear()
            edit(second, "panel.height", 5)
            edit(second, "panel.gap", 5)
            verify(!view.mayClose())
            compare(dialog(view), "These programs have unsaved changes: Other (2).")
            answer(view, "cancel")
            compare(agreed.count, 0)
            verify(!view.mayClose())
            answer(view, "confirm")
            compare(agreed.count, 1)
            verify(view.mayClose(), "the window closes for good now")
            compare(second.content(), "")
        }

        // What is typed in a field is not a change yet, but the user sees it as one.
        function test_closeWhileTyping() {
            const target = Bench.target()
            const view = show(target)
            const row = shown(view, "optionRow").find(r => r.option.id === "panel.name")
            const field = shown(row, "field")[0]
            field.forceActiveFocus()
            keyClick("x")
            verify(!target.hasUnsavedChanges)
            verify(!view.mayClose())
            answer(view, "cancel")
            verify(field.activeFocus, "the user goes on typing")
        }

        // Closing in the middle of a save waits for its end.
        function test_closeDuringASave() {
            const target = Bench.target()
            target.holdAnswer()
            const view = show(target)
            agreed.target = view
            agreed.clear()
            edit(target, "panel.height", 5)
            press(view, "save")
            verify(!view.mayClose())
            compare(shown(view.Overlay.overlay, "question").length, 0)
            tryCompare(target, "hasUnsavedChanges", false)
            compare(agreed.count, 0)
            target.answer()
            tryCompare(agreed, "count", 1)
        }

        function test_closeDuringASaveThatFails() {
            const target = Bench.target()
            const view = show(target)
            agreed.target = view
            agreed.clear()
            target.breakBackups()
            edit(target, "panel.height", 5)
            press(view, "save")
            verify(!view.mayClose())
            tryVerify(() => shown(view.Overlay.overlay, "question").length === 1)
            compare(agreed.count, 0)
            answer(view, "cancel")
            compare(messages(view).length, 1)
        }

        // ---- Everywhere ----------------------------------------------------------------------

        // Qt's default would read markup in a text of the bridge (docs/ui-design.md §4.2).
        function test_everyTextIsPlain() {
            const target = Bench.target('{"name": "a"}', "<b>Bench</b>", true)
            target.sayAfterSaving(false, [Issue.OwnFileNotLoaded])
            const view = show(target)
            clickOn(view, "messageAction", "Use anyway")
            edit(target, "system.slow", true)
            save(view)
            edit(target, "panel.name", "<i>x</i>")
            target.put('{"name": "<u>y</u>"}')
            save(view)
            compare(shown(view, "conflict").length, 1)
            press(view, "discard")
            let count = 0
            const check = item => {
                if (item instanceof Text) {
                    ++count
                    // Fixed texts of the UI may be read as markup: there is none in them.
                    verify(item.textFormat === Text.PlainText || !item.text.includes("<"), item.text)
                }
                for (const child of item.children)
                    check(child)
            }
            check(view)
            check(view.Overlay.overlay)
            verify(count > 30, count + " texts")
            answer(view, "cancel")
        }
    }
}
