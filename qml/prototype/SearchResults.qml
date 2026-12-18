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

    ColumnLayout {
        id: column
        x: 24
        y: 20
        width: Math.max(320, Math.min(results.width - 48, 860))
        spacing: 4

        PlainLabel {
            Layout.bottomMargin: 8
            font.bold: true
            font.pointSize: Qt.application.font.pointSize * 1.5
            text: results.found.length === 1
                  ? qsTr("1 option found in %1").arg(results.target.title)
                  : qsTr("%1 options found in %2").arg(results.found.length).arg(results.target.title)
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
                Layout.fillWidth: true
                contentItem: ColumnLayout {
                    spacing: 2
                    PlainLabel {
                        text: hit.modelData.title + (hit.modelData.advanced ? "  " + qsTr("(advanced)") : "")
                        font.bold: true
                    }
                    PlainLabel {
                        opacity: 0.72
                        text: hit.modelData.page.title
                              + (hit.modelData.section.title ? " › " + hit.modelData.section.title : "")
                    }
                }
                onClicked: results.picked(hit.modelData)
            }
        }
    }
}
