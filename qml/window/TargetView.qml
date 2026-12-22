pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import HyprConfig.Core

// What the tab of one program shows: its pages on the left and the open page, or, while there are
// no options to show, why.
Item {
    id: targetView

    required property Target target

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

    FontMetrics { id: metrics }

    StatusPage {
        objectName: "statusPage"
        anchors.fill: parent
        visible: !targetView.ready
        title: targetView.target.title
        status: targetView.target.status
        problems: targetView.target.problems
    }

    RowLayout {
        anchors.fill: parent
        visible: targetView.ready
        spacing: 0

        Sidebar {
            objectName: "sidebar"
            Layout.preferredWidth: metrics.averageCharacterWidth * 26
            Layout.fillHeight: true
            pages: targetView.pages
            currentPage: targetView.currentPage
            onPagePicked: page => targetView.pickedPage = page
        }
        Rectangle {
            Layout.fillHeight: true
            implicitWidth: 1
            color: targetView.palette.mid
        }
        PageView {
            objectName: "pageView"
            Layout.fillWidth: true
            Layout.fillHeight: true
            page: targetView.currentPage
        }
    }
}
