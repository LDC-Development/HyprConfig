pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Search results for the tab's program. Clicking one opens its page and points at it.
Flickable {
    id: results

    required property var target
    required property string query
    signal picked(var option)

    readonly property var found: target.findOptions(query)

    contentWidth: width
    contentHeight: column.implicitHeight + 48
    clip: true
    boundsBehavior: Flickable.StopAtBounds
    ScrollBar.vertical: ScrollBar {}

    FontMetrics { id: metrics }

    ColumnLayout {
        id: column
        x: 24
        y: 20
        width: Math.max(320, Math.min(results.width - 48, metrics.averageCharacterWidth * 124))
        spacing: 4

        PlainLabel {
            Layout.bottomMargin: 8
            font.bold: true
            font.pointSize: metrics.font.pointSize * 1.5
            text: qsTr("%n option(s) found in %1", "", results.found.length).arg(results.target.title)
        }
        PlainLabel {
            Layout.fillWidth: true
            visible: results.found.length === 0
            wrapMode: Text.Wrap
            opacity: 0.72
            text: qsTr("Nothing matches “%1”. The option may belong to another program: try the other tab.")
                  .arg(results.query.trim())
        }

        Repeater {
            model: results.found

            ItemDelegate {
                id: hit
                required property var modelData
                readonly property string where: modelData.page.title
                                                + (modelData.section.title ? " › " + modelData.section.title : "")
                Layout.fillWidth: true
                Accessible.name: modelData.title + ", " + where
                contentItem: ColumnLayout {
                    spacing: 2
                    PlainLabel {
                        text: hit.modelData.title + (hit.modelData.advanced ? "  " + qsTr("(advanced)") : "")
                        font.bold: true
                    }
                    PlainLabel {
                        opacity: 0.72
                        text: hit.where
                    }
                }
                onClicked: results.picked(hit.modelData)
            }
        }
    }
}
