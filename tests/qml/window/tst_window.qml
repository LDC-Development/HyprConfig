import QtQuick
import QtQuick.Controls
import QtTest
import HyprConfig.Core
import HyprConfig.Window

// The main window on the real bridge: tabs, sidebar, pages, sections and status pages
// (docs/ui-design.md §3 and §4.6). The targets come from tst_qmlwindow.cpp: "example_shell" is the
// example schema and "other" can be put in any state.
Item {
    id: root
    width: 1000
    height: 700

    readonly property Target example: Core.target("example_shell")
    readonly property Target other: Core.target("other")

    Component { id: mainComp; MainView { anchors.fill: parent } }
    TextField { id: elsewhere }

    TestCase {
        id: testCase
        name: "Window"
        when: windowShown

        function init() {
            failOnWarning(/.?/)
        }
        function cleanup() {
            root.other.become(Target.Ready)
            root.other.hasUnsavedChanges = false
        }

        function removeOther() {
            root.other.become(Target.Unsupported, [{ code: Issue.NotInstalled, message: "Not here." }])
        }

        // Every item below `item` with that name that the user can see, in reading order.
        function shown(item, name) {
            const found = []
            const look = i => {
                if (!i.visible)
                    return
                if (i.objectName === name)
                    found.push(i)
                for (const child of i.children)
                    look(child)
            }
            look(item)
            const place = i => i.mapToItem(root, 0, 0)
            return found.sort((a, b) => place(a).y - place(b).y || place(a).x - place(b).x)
        }
        function show(targets) {
            const view = createTemporaryObject(mainComp, root, { targets: targets })
            verify(view !== null)
            settle()
            return view
        }
        // Lists and layouts place their items on the next polish.
        function settle() {
            verify(waitForPolish(root.Window.window))
        }
        function texts(item, name) { return shown(item, name).map(i => i.text) }
        function tabs(view) { return texts(view, "tab").join(" | ") }
        function pages(view) { return texts(view, "pageEntry").join(" | ") }
        function openPage(view) { return texts(view, "pageTitle").join(" | ") }
        function clickOn(view, name, text) {
            const item = shown(view, name).find(i => i.text === text)
            verify(item, "there is a " + name + " called " + text)
            mouseClick(item)
            settle()
        }
        function section(view, title) {
            return shown(view, "section").find(s => s.section.title === title)
        }
        function options(item) { return shown(item, "optionRow").map(r => r.option.id).join(" ") }

        // ---- Tabs ----------------------------------------------------------------------------

        function test_noTargets() {
            const view = show([])
            compare(shown(view, "tabBar").length, 0)
            const empty = shown(view, "emptyPage")
            compare(empty.length, 1)
            compare(texts(empty[0], "heading"), ["Nothing to configure"])
        }

        function test_oneTabPerTarget() {
            const view = show(Core.targets)
            compare(tabs(view), "Example Shell (development example) | Other Shell")
            compare(shown(view, "emptyPage").length, 0)
            compare(view.currentTarget, root.example)
            compare(openPage(view), "Panel")
        }

        function test_eachTabKeepsItsPage() {
            const view = show(Core.targets)
            clickOn(view, "pageEntry", "Behavior")
            clickOn(view, "tab", "Other Shell")
            compare(view.currentTarget, root.other)
            compare(shown(view, "tabBar")[0].currentIndex, 1)
            compare(openPage(view), "Mixed")
            clickOn(view, "tab", "Example Shell (development example)")
            compare(openPage(view), "Behavior")
        }

        function test_notInstalledHasNoTab() {
            removeOther()
            const view = show([root.other, root.example])
            compare(tabs(view), "Example Shell (development example)")
            compare(view.currentTarget, root.example)
        }

        function test_nothingInstalled() {
            removeOther()
            const view = show([root.other])
            compare(shown(view, "tabBar").length, 0)
            compare(texts(view, "line"), ["None of the programs HyprConfig can configure is installed: Other Shell."])
        }

        // At startup every program has a tab, and one goes away when the core did not find it.
        function test_tabGoesAwayAfterDetection() {
            root.other.become(Target.Detecting)
            const view = show([root.other, root.example])
            compare(view.currentTarget, root.other)
            clickOn(view, "tab", "Example Shell (development example)")
            clickOn(view, "pageEntry", "System")
            removeOther()
            settle()
            compare(tabs(view), "Example Shell (development example)")
            compare(shown(view, "tabBar")[0].currentIndex, 0)
            compare(openPage(view), "System", "the other tab stays as it was")
        }

        function test_openTabGoesAway() {
            root.other.become(Target.Detecting)
            const view = show([root.example, root.other])
            clickOn(view, "tab", "Other Shell")
            removeOther()
            settle()
            compare(view.currentTarget, root.example)
            compare(shown(view, "tabBar")[0].currentIndex, 0)
            compare(openPage(view), "Panel")
        }

        function test_tabsStayWhenAStatusChanges() {
            const view = show(Core.targets)
            const before = shown(view, "tab")
            root.other.become(Target.Loading)
            root.other.become(Target.Failed, [{ code: Issue.ParseFailed, message: "Broken." }])
            compare(shown(view, "tab"), before, "the same buttons, so the focus stays")
        }

        function test_tabsFromTheKeyboard() {
            const view = show(Core.targets)
            const bar = shown(view, "tabBar")[0]
            const [first, second] = shown(view, "tab")
            first.forceActiveFocus(Qt.TabFocusReason)
            keyClick(Qt.Key_Left)
            compare(view.currentTarget, root.example, "nothing left of the first tab")
            keyClick(Qt.Key_Right)
            verify(second.visualFocus, "and the focus is seen")
            compare(view.currentTarget, root.other)
            compare(bar.currentIndex, 1)
            keyClick(Qt.Key_Right)
            compare(view.currentTarget, root.other, "nothing right of the last tab")
            keyClick(Qt.Key_Left)
            compare(view.currentTarget, root.example)
            compare(bar.currentIndex, 0)
            // The bar is one stop: the next Tab goes to the open page in the sidebar.
            keyClick(Qt.Key_Tab)
            verify(shown(view, "pageEntry")[0].activeFocus)
        }

        function test_tabShowsUnsavedChanges() {
            const view = show(Core.targets)
            const tab = shown(view, "tab")[1]
            compare(shown(tab, "changedMarker").length, 0)
            compare(tab.Accessible.name, "Other Shell")
            root.other.hasUnsavedChanges = true
            compare(shown(tab, "changedMarker").length, 1)
            compare(tab.Accessible.name, "Other Shell, unsaved changes")
        }

        // ---- Sidebar -------------------------------------------------------------------------

        function test_sidebarListsThePages() {
            const view = show([root.example])
            compare(pages(view), "Panel | Appearance | Behavior | System")
            clickOn(view, "pageEntry", "Appearance")
            compare(openPage(view), "Appearance")
            const entries = shown(view, "pageEntry")
            compare(entries.map(e => e.highlighted), [false, true, false, false])
        }

        function test_pageWithoutOptionsIsNotListed() {
            const view = show([root.other])
            compare(pages(view), "Mixed | Last", "every option of the page Gone is hidden")
            compare(openPage(view), "Mixed")
        }

        function test_sidebarFromTheKeyboard() {
            const view = show([root.example])
            shown(view, "pageEntry")[0].forceActiveFocus(Qt.TabFocusReason)
            keyClick(Qt.Key_Up)
            compare(openPage(view), "Panel", "nothing above the first page")
            keyClick(Qt.Key_Down)
            keyClick(Qt.Key_Down)
            compare(openPage(view), "Behavior")
            verify(shown(view, "pageEntry")[2].visualFocus, "and the focus is seen")
            keyClick(Qt.Key_Down)
            keyClick(Qt.Key_Down)
            compare(openPage(view), "System", "nothing below the last page")
            // The list is one stop: the next Tab leaves it.
            keyClick(Qt.Key_Tab)
            verify(shown(view, "pageEntry").every(e => !e.activeFocus))
            keyClick(Qt.Key_Backtab)
            verify(shown(view, "pageEntry")[3].activeFocus)
        }

        // ---- Pages and sections --------------------------------------------------------------

        function test_pageShowsItsSections() {
            const view = show([root.example])
            compare(texts(view, "pageDescription"), ["The bar at the edge of the screen."])
            compare(texts(view, "sectionTitle"), ["Layout", "Content", "Look"])
            compare(texts(view, "sectionDescription"), ["What the panel shows, from start to end."])
            compare(options(section(view, "Content")), "panel.entries panel.hidden_items")
        }

        function test_everyOptionIsOnItsPage() {
            const view = show([root.example])
            let count = 0
            for (const page of root.example.pages) {
                clickOn(view, "pageEntry", page.title)
                for (const button of shown(view, "advancedButton"))
                    button.clicked()
                settle()
                const wanted = []
                for (const s of page.sections)
                    wanted.push(...s.options.filter(o => !o.hidden).map(o => o.id))
                compare(options(view).split(" ").sort(), wanted.sort())
                count += wanted.length
            }
            verify(count > 30, count + " options")
        }

        function test_hiddenOptionsAreNotShown() {
            const view = show([root.example])
            verify(root.example.option("panel.autohide").hidden, "deprecated and not set")
            verify(!options(view).includes("panel.autohide"))
            clickOn(view, "pageEntry", "System")
            verify(root.example.option("media.visualizer_rate").hidden, "newer than version 1.1")
            compare(options(section(view, "Media")), "media.players")
        }

        function test_sectionWithoutOptionsIsNotShown() {
            const view = show([root.other])
            compare(texts(view, "sectionTitle"), ["Expert"])
        }

        function test_advancedOptions() {
            const view = show([root.example])
            const look = section(view, "Look")
            compare(options(look), "panel.accent panel.border")
            compare(shown(view, "advancedButton").length, 1, "only in the section that has some")
            const button = shown(look, "advancedButton")[0]
            compare(button.text, "Show 1 advanced option")
            button.clicked()
            settle()
            compare(options(look), "panel.accent panel.border panel.inactive_border")
            compare(button.text, "Hide advanced options")
            button.clicked()
            settle()
            compare(options(look), "panel.accent panel.border")
        }

        function test_advancedCountLeavesOutHiddenOptions() {
            const view = show([root.other])
            compare(shown(view, "advancedButton")[0].text, "Show 1 advanced option")
        }

        function test_advancedCountInThePlural() {
            const view = show([root.other])
            clickOn(view, "pageEntry", "Last")
            compare(texts(view, "advancedButton"), ["Show 3 advanced options"])
        }

        function test_pageStartsAtTheTop() {
            const view = show([root.example])
            const page = shown(view, "pageView")[0]
            verify(page.contentHeight > page.height, "the page scrolls")
            page.contentY = 200
            clickOn(view, "pageEntry", "Behavior")
            compare(page.contentY, 0)
        }

        // Tab must never take the focus to a control the user can't see.
        function test_focusIsScrolledIntoView() {
            const view = show([root.example])
            clickOn(view, "pageEntry", "Behavior")
            const page = shown(view, "pageView")[0]
            shown(view, "pageEntry")[2].forceActiveFocus(Qt.TabFocusReason)
            let onPage = 0
            let scrolled = false
            for (const key of [Qt.Key_Tab, Qt.Key_Backtab]) {
                for (let i = 0; i < 40; ++i) {
                    keyClick(key)
                    const item = root.Window.activeFocusItem
                    let parent = item
                    while (parent && parent !== page.contentItem)
                        parent = parent.parent
                    if (!parent)
                        break
                    ++onPage
                    const y = item.mapToItem(page, 0, 0).y
                    verify(y >= 0 && y + item.height <= page.height, item + " at " + y)
                    scrolled = scrolled || page.contentY > 0
                }
            }
            verify(onPage > 10, onPage + " stops on the page")
            verify(scrolled)
        }

        // ---- Status pages --------------------------------------------------------------------

        function test_tabShowsTheStatus() {
            const view = show([root.other])
            clickOn(view, "pageEntry", "Last")
            compare(shown(view, "statusPage").length, 0)
            root.other.become(Target.Failed, [{ code: Issue.ParseFailed, message: "shell.json is not valid." }])
            settle()
            compare(shown(view, "sidebar").length, 0)
            compare(shown(view, "pageView").length, 0)
            compare(tabs(view), "Other Shell", "the tab stays")
            compare(texts(view, "heading"), ["The settings of Other Shell can't be read"])
            compare(texts(view, "line")[0], "shell.json is not valid.")
            root.other.become(Target.Ready)
            settle()
            compare(shown(view, "statusPage").length, 0)
            compare(openPage(view), "Last", "the page is still open")
        }

        function test_status_data() {
            const problem = (code, message) => ({ code: code, message: message })
            return [
                { tag: "detecting", status: Target.Detecting, problems: [], working: true,
                  heading: "Looking for Other Shell…", lines: [] },
                { tag: "loading", status: Target.Loading, problems: [], working: true,
                  heading: "Loading the options of Other Shell…", lines: [] },
                { tag: "too old", status: Target.Unsupported, problems: [problem(Issue.TooOld, "1.0 is too old.")],
                  heading: "Other Shell can't be configured",
                  lines: ["1.0 is too old.", "Update Other Shell, then open HyprConfig again."] },
                { tag: "no version", status: Target.Unsupported, problems: [problem(Issue.NotDetected, "No version.")],
                  heading: "Other Shell can't be configured", lines: ["No version."] },
                { tag: "unreadable", status: Target.Failed, problems: [problem(Issue.ReadFailed, "a.json"),
                                                                       problem(Issue.ParseFailed, "b.json")],
                  heading: "The settings of Other Shell can't be read",
                  lines: ["a.json", "b.json", "HyprConfig won't change anything until it can read the file again. Once the file is fixed, the options come back by themselves."] },
                { tag: "bad schema", status: Target.Failed, problems: [problem(Issue.SchemaInvalid, "1.0.json")],
                  heading: "Other Shell can't be configured",
                  lines: ["1.0.json", "This is a mistake in HyprConfig. Your files were not changed."] },
                { tag: "a status of a newer bridge", status: 99, problems: [], heading: "Other Shell can't be configured",
                  lines: [] },
            ]
        }
        function test_status(data) {
            root.other.become(data.status, data.problems)
            const view = show([root.other])
            compare(tabs(view), "Other Shell")
            compare(texts(view, "heading"), [data.heading])
            compare(texts(view, "line"), data.lines)
            compare(shown(view, "working").length, data.working ? 1 : 0)
        }

        // ---- Everywhere ----------------------------------------------------------------------

        // Qt's default would read markup in a text of the bridge (docs/ui-design.md §4.2). The rows
        // have their own test, and buttons with a fixed text.
        function test_everyTextIsPlain() {
            const view = show(Core.targets)
            root.other.hasUnsavedChanges = true
            let count = 0
            const check = item => {
                if (item.objectName === "optionRow")
                    return
                if (item instanceof Text) {
                    ++count
                    compare(item.textFormat, Text.PlainText, item.text)
                }
                for (const child of item.children)
                    check(child)
            }
            check(view)
            root.other.become(Target.Failed, [{ code: Issue.ParseFailed, message: "<b>Broken</b>" }])
            settle()
            check(view)
            verify(count > 20, count + " texts")
        }
    }
}
