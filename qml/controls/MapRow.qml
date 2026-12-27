import QtQuick
import QtQuick.Layouts
import HyprConfig.Core

// An entry of a map (MapControl): its name, its value and the button that removes it. A value with
// parts of its own goes under the name.
ColumnLayout {
    id: row

    required property int index
    required property Option option
    required property var path
    required property string key
    property bool fixed: false // no button may change the map
    property bool active: true
    property bool removable: true
    readonly property alias buttons: buttons
    readonly property bool tall: value.node !== null && ControlUtil.isWide(value.node)

    signal renamed(name: string)
    signal removePicked()

    function focusName() {
        name.forceActiveFocus(Qt.TabFocusReason)
    }
    function keepName() {
        name.showCurrent()
    }
    // The core did not take the new name. The user can go on from what they typed.
    function refuseName(why: string) {
        name.error = why
    }

    spacing: metrics.height * 0.2

    FontMetrics { id: metrics }

    GridLayout {
        Layout.fillWidth: true
        columns: row.tall ? 2 : 4
        columnSpacing: metrics.averageCharacterWidth
        rowSpacing: metrics.height * 0.4

        DraftField {
            id: name
            objectName: "entryName"
            // Shorter in a small window, so the value and the button still fit.
            Layout.preferredWidth: {
                const others = row.tall ? 0 : value.implicitWidth + buttons.implicitWidth
                return metrics.averageCharacterWidth
                       * Math.max(12, Math.min(34, (row.width - others) / metrics.averageCharacterWidth - 4))
            }
            enabled: row.active && !row.fixed
            font.family: "monospace"
            current: row.key
            modified: row.option.isModified
            Accessible.name: qsTr("%1, name").arg(ControlUtil.partName(row.option, row.path))
            onSubmitted: draft => row.renamed(draft.trim())
        }
        PartLoader {
            id: value
            // Under the name, next to nothing else.
            Layout.row: row.tall ? 1 : 0
            Layout.column: row.tall ? 0 : 1
            Layout.columnSpan: row.tall ? 2 : 1
            Layout.fillWidth: row.tall
            Layout.leftMargin: row.tall ? metrics.averageCharacterWidth * 3 : 0
            option: row.option
            path: row.path
        }
        ItemButtons {
            id: buttons
            Layout.row: 0
            Layout.column: row.tall ? 1 : 2
            visible: !row.fixed
            enabled: row.active
            name: row.key
            removable: row.removable
            onRemovePicked: row.removePicked()
        }
    }
    FieldError {
        objectName: "nameError"
        Layout.fillWidth: true
        text: name.error
    }
}
