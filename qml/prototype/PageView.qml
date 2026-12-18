pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// One page of options: title, explanation and its sections, scrolling.
Flickable {
    id: pageView

    required property var page
    property var view: null

    function scrollToItem(item) {
        const p = item.mapToItem(column, 0, 0)
        contentY = Math.max(0, Math.min(p.y + column.y - 60, contentHeight - height))
    }

    contentWidth: width
    contentHeight: column.implicitHeight + 48
    clip: true
    boundsBehavior: Flickable.StopAtBounds
    ScrollBar.vertical: ScrollBar {}
    onPageChanged: contentY = 0
    Component.onCompleted: if (view) view.pageView = pageView

    FontMetrics { id: metrics }

    ColumnLayout {
        id: column
        x: 24
        y: 20
        width: Math.max(320, Math.min(pageView.width - 48, metrics.averageCharacterWidth * 124))
        spacing: metrics.height * 1.6

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 4

            PlainLabel {
                text: pageView.page ? pageView.page.title : ""
                font.bold: true
                font.pointSize: metrics.font.pointSize * 1.5
            }
            PlainLabel {
                Layout.fillWidth: true
                visible: text.length > 0
                wrapMode: Text.Wrap
                opacity: 0.72
                text: pageView.page && pageView.page.description ? pageView.page.description : ""
            }
        }

        Repeater {
            model: pageView.page ? pageView.page.sections : []

            SectionView {
                required property var modelData
                section: modelData
                pageKey: pageView.page.key
                view: pageView.view
                Layout.fillWidth: true
            }
        }
    }
}
