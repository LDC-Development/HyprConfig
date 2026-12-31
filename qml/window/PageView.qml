pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import HyprConfig.Core
import HyprConfig.Controls

// One page of options: title, explanation and its sections, scrolling.
ScrollPage {
    id: pageView

    required property OptionPage page

    // As in SectionView.
    signal listRequested(option: Option)

    contentHeight: column.implicitHeight + 2 * column.y

    onPageChanged: contentY = 0

    FontMetrics { id: metrics }

    ColumnLayout {
        id: column
        x: metrics.averageCharacterWidth * 3
        y: metrics.height
        width: Math.min(pageView.width - 2 * x, metrics.averageCharacterWidth * 124)
        spacing: metrics.height * 1.6

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 4

            PlainLabel {
                objectName: "pageTitle"
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                font.bold: true
                font.pointSize: metrics.font.pointSize * 1.5
                text: pageView.page?.title ?? ""
                Accessible.role: Accessible.Heading
            }
            PlainLabel {
                objectName: "pageDescription"
                Layout.fillWidth: true
                visible: text.length > 0
                wrapMode: Text.Wrap
                opacity: 0.72
                text: pageView.page?.description ?? ""
            }
        }

        Repeater {
            model: pageView.page?.sections ?? []

            SectionView {
                required property OptionSection modelData

                objectName: "section"
                Layout.fillWidth: true
                section: modelData
                onListRequested: option => pageView.listRequested(option)
            }
        }
    }
}
