import QtQuick
import QtQuick.Layouts
import HyprConfig.Core
import HyprConfig.Controls

// The page of a list whose items have several fields (docs/ui-design.md §4.5), in the place of the
// page with its option.
ScrollPage {
    id: listPage

    required property Option option
    readonly property bool hasCommands: option.schema.containsExecutes
    readonly property string scope: option.target.scopeMonitor

    signal backRequested()

    function takeFocus(reason: int) {
        backButton.forceActiveFocus(reason)
    }

    contentHeight: column.implicitHeight + 2 * column.y

    FontMetrics { id: metrics }

    ColumnLayout {
        id: column
        x: metrics.averageCharacterWidth * 3
        y: metrics.height
        width: Math.min(listPage.width - 2 * x, metrics.averageCharacterWidth * 124)
        spacing: metrics.height

        PlainButton {
            id: backButton
            objectName: "back"
            text: qsTr("‹ Back")
            Accessible.name: qsTr("Back to %1").arg(listPage.option.page.title)
            onClicked: listPage.backRequested()
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 4

            PlainLabel {
                objectName: "listHeading"
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                font.bold: true
                font.pointSize: metrics.font.pointSize * 1.5
                text: listPage.option.title
                Accessible.role: Accessible.Heading
            }
            PlainLabel {
                objectName: "listPlace"
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                opacity: 0.72
                text: WindowUtil.placeOf(listPage.option)
            }
            PlainLabel {
                Layout.fillWidth: true
                Layout.topMargin: metrics.height * 0.4
                visible: text.length > 0
                wrapMode: Text.Wrap
                text: listPage.option.description
            }
            PlainLabel {
                objectName: "listScope"
                Layout.fillWidth: true
                visible: listPage.option.target.hasMonitorScope
                wrapMode: Text.Wrap
                opacity: 0.72
                text: listPage.scope.length > 0 ? qsTr("The items for %1.").arg(listPage.scope)
                                                : qsTr("The items for all monitors.")
            }
        }

        MessageStrip {
            objectName: "listCommands"
            Layout.fillWidth: true
            visible: listPage.hasCommands
            // The core takes no change at all while the file does not have the list, because then it
            // would write the commands of the default too (ui-bridge.md §6.6).
            text: listPage.option.isSet
                  ? qsTr("This list has commands. HyprConfig never adds, moves or removes a command, so the items stay as they are. You can change their other fields.")
                  : qsTr("This list has commands, and HyprConfig never writes one. So it can only be changed here once it is in %1's own file.").arg(listPage.option.target.title)
        }

        ListControl {
            objectName: "listItems"
            Layout.fillWidth: true
            enabled: !listPage.hasCommands || listPage.option.isSet
            option: listPage.option
        }
    }
}
