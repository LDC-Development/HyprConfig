pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "Util.js" as Util

// Everything inside one program's tab: list on the left, messages, monitor picker, the page,
// and the bar at the bottom.
Item {
    id: targetView

    required property var target
    property var others: []
    property int pageIndex: 0
    property string mode: "page"   // page, review, list
    property var listOption: null
    property var pageView: null
    property var rows: ({})
    property var sectionItems: new Map()
    readonly property var currentPage: target.pages[pageIndex] || null
    readonly property bool searching: sidebar.searchText.trim().length > 0
    readonly property string contentKind: searching ? "search"
        : mode !== "page" ? mode
        : currentPage && currentPage.special === "displays" ? "displays" : "page"
    // The monitor picture only shows on pages with at least one per-monitor option.
    readonly property bool pageHasMonitorOptions: pageNeedsMonitors(currentPage)
    // The monitor picked before moving to a page without the picture, restored on the way back.
    property string rememberedMonitor: ""
    // Messages at the top. Issues carry no severity: Util.severityFor() derives it from the code.
    readonly property var strips: {
        const s = []
        if (target.versionState === "VersionUntested" && !target.untestedConfirmed)
            s.push({ type: "warning", id: "untested", action: qsTr("Use anyway"),
                     text: qsTr("%1 %2 has not been tested with HyprConfig yet (tested: %3 to %4). Some options may not match this version.")
                           .arg(target.title).arg(target.detectedVersion).arg(target.schemaMin).arg(target.schemaMax) })
        for (const n of target.notices)
            s.push({ type: Util.severityFor(n.code), text: n.message,
                     // The line to add is fixed by the contract for this code (ui-bridge.md §5.1).
                     line: n.code === "OwnFileNotLoaded" ? "require(\"hyprconfig\")" : "" })
        if (target.restartOptions.length > 0)
            s.push({ type: "info",
                     text: qsTr("Saved. Takes effect after %1 restarts: %2.").arg(target.title)
                           .arg(target.restartOptions.map(o => o.title).join(", ")) })
        return s
    }

    function pageNeedsMonitors(page) {
        return page !== null && page !== undefined
               && page.sections.some(s => s.options.some(o => o.scopes.indexOf("monitor") >= 0))
    }
    // Reads pageIndex and mode directly: in their change handlers, bindings built on them may
    // not be updated yet.
    function syncScope() {
        if (mode !== "page" || sidebar.searchText.trim().length > 0)
            return
        const needsMonitors = pageNeedsMonitors(target.pages[pageIndex])
        if (!needsMonitors && target.scopeMonitor !== "") {
            rememberedMonitor = target.scopeMonitor
            target.setScopeMonitor("")
        } else if (needsMonitors && rememberedMonitor !== "" && target.scopeMonitor === "") {
            target.setScopeMonitor(rememberedMonitor)
            rememberedMonitor = ""
        }
    }
    function registerRow(key, item) { rows[key] = item }
    function unregisterRow(key, item) { if (rows[key] === item) delete rows[key] }
    function registerSection(key, item) { sectionItems.set(key, item) }
    function unregisterSection(key, item) { if (sectionItems.get(key) === item) sectionItems.delete(key) }
    function openList(option) { listOption = option; mode = "list" }
    function showPage(index) { sidebar.searchText = ""; pageIndex = index; mode = "page" }
    function navigateTo(option) {
        sidebar.searchText = ""
        pageIndex = Math.max(0, target.pages.findIndex(p => p.key === option.page.key))
        mode = "page"
        Qt.callLater(function() {
            const sectionItem = targetView.sectionItems.get(option.page.key + "/" + option.section.key)
            if (option.advanced && sectionItem)
                sectionItem.showAdvanced = true
            Qt.callLater(function() {
                const r = targetView.rows[option.key]
                if (r && targetView.pageView) {
                    targetView.pageView.scrollToItem(r)
                    r.flash()
                }
            })
        })
    }

    onPageIndexChanged: syncScope()
    onModeChanged: syncScope()

    FontMetrics { id: metrics }

    Rectangle {
        anchors.fill: parent
        color: targetView.palette.window
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        StatusPage {
            visible: !targetView.target.ready
            target: targetView.target
            Layout.fillWidth: true
            Layout.fillHeight: true
        }

        RowLayout {
            visible: targetView.target.ready
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0

            Sidebar {
                id: sidebar
                target: targetView.target
                currentIndex: targetView.pageIndex
                pageSelected: targetView.mode === "page" && !targetView.searching
                Layout.preferredWidth: metrics.averageCharacterWidth * 26
                Layout.fillHeight: true
                onPageClicked: index => targetView.showPage(index)
            }
            Rectangle {
                Layout.fillHeight: true
                implicitWidth: 1
                color: targetView.palette.mid
            }

            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 0

                ColumnLayout {
                    visible: targetView.strips.length > 0
                    Layout.fillWidth: true
                    Layout.margins: 12
                    Layout.bottomMargin: 0
                    spacing: 6

                    Repeater {
                        model: targetView.strips

                        MessageStrip {
                            required property var modelData
                            Layout.fillWidth: true
                            type: modelData.type
                            text: modelData.text
                            line: modelData.line || ""
                            actionText: modelData.action || ""
                            onActionClicked: if (modelData.id === "untested") targetView.target.confirmUntestedVersion()
                        }
                    }
                }

                ColumnLayout {
                    visible: targetView.pageHasMonitorOptions && targetView.contentKind === "page"
                    Layout.fillWidth: true
                    spacing: 0

                    MonitorMap {
                        Layout.fillWidth: true
                        Layout.margins: 12
                        Layout.bottomMargin: 4
                        monitors: targetView.target.monitors
                        selected: targetView.target.scopeMonitor
                        hasOverrides: name => targetView.target.monitorHasOverrides(name)
                        onPicked: name => {
                            targetView.rememberedMonitor = ""
                            targetView.target.setScopeMonitor(name)
                        }
                    }
                    PlainLabel {
                        Layout.leftMargin: 14
                        Layout.bottomMargin: 8
                        opacity: 0.72
                        text: targetView.target.scopeMonitor === ""
                              ? qsTr("Showing the values for all monitors.")
                              : qsTr("Showing the values for %1. Options without their own value use the global one.")
                                .arg(targetView.target.scopeMonitor)
                    }
                    Rectangle {
                        Layout.fillWidth: true
                        implicitHeight: 1
                        color: targetView.palette.mid
                    }
                }

                Loader {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    sourceComponent: {
                        switch (targetView.contentKind) {
                        case "search": return searchComp
                        case "review": return reviewComp
                        case "list": return listComp
                        case "displays": return displaysComp
                        default: return pageComp
                        }
                    }
                }
            }
        }

        BottomBar {
            visible: targetView.target.ready
            Layout.fillWidth: true
            target: targetView.target
            others: targetView.others
            reviewing: targetView.contentKind === "review"
            onReviewRequested: {
                sidebar.searchText = ""
                targetView.mode = "review"
            }
        }
    }

    Component { id: pageComp; PageView { page: targetView.currentPage; view: targetView } }
    Component { id: displaysComp; DisplaysPage { page: targetView.currentPage; view: targetView } }
    Component { id: reviewComp; ReviewPage { target: targetView.target; onBackRequested: targetView.mode = "page" } }
    Component { id: listComp; ListSubPage { option: targetView.listOption; onBackRequested: targetView.mode = "page" } }
    Component {
        id: searchComp
        SearchResults {
            target: targetView.target
            query: sidebar.searchText
            onPicked: option => targetView.navigateTo(option)
        }
    }
}
