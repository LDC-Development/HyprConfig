pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprConfig.Core

// Choice between fixed values: radio buttons for up to 3 values, a combo box for more. A value
// read without regard to case shows its matching entry (ui-bridge.md §6.6).
Item {
    id: control

    required property Option option
    property var path: []
    readonly property ValueSchema node: path.length > 0 ? option.schemaAt(path) : option.schema
    readonly property var current: Core.valueAt(option.effectiveValue, path)
    readonly property var values: node ? node.enumValues : []
    readonly property var labels: node && node.enumLabels.length === values.length ? node.enumLabels : values.map(String)
    readonly property int currentIndex: node ? node.enumIndexOf(current) : -1
    readonly property bool useRadios: values.length <= 3
    readonly property string accessibleName: path.length > 0 && node ? option.title + ", " + node.title : option.title

    function pick(index: int): void {
        // Picking the entry that is already set changes nothing, so a value read as "icons" is
        // not rewritten as "Icons" (schema contract §5.4).
        if (index === currentIndex && Core.valueAt(option.value, path) !== undefined)
            return
        if (path.length > 0)
            option.setAt(path, values[index])
        else
            option.set(values[index])
    }

    implicitWidth: useRadios ? radios.implicitWidth : combo.implicitWidth
    implicitHeight: useRadios ? radios.implicitHeight : combo.implicitHeight
    enabled: option.editable && !option.target.busy && node !== null && !node.readOnly && !node.executes

    FontMetrics { id: metrics }
    ButtonGroup { id: group }

    ColumnLayout {
        id: radios
        visible: control.useRadios
        spacing: 0

        Repeater {
            model: control.useRadios ? control.labels : []

            RadioButton {
                id: radio
                required property int index
                required property string modelData

                objectName: "choice" + index
                // The first one lines up with the option's title.
                topPadding: index === 0 ? 0 : 3
                bottomPadding: 3
                text: modelData
                checked: index === control.currentIndex
                ButtonGroup.group: group
                Accessible.name: control.accessibleName + ": " + modelData
                contentItem: PlainLabel {
                    leftPadding: radio.indicator.width + radio.spacing
                    text: radio.text
                    verticalAlignment: Text.AlignVCenter
                }
                onClicked: {
                    control.pick(index)
                    checked = Qt.binding(() => radio.index === control.currentIndex)
                }
            }
        }
    }

    ComboBox {
        id: combo
        objectName: "combo"
        visible: !control.useRadios
        implicitWidth: metrics.averageCharacterWidth * 32
        model: control.useRadios ? [] : control.labels
        currentIndex: control.currentIndex
        Accessible.name: control.accessibleName
        delegate: ItemDelegate {
            id: entry
            required property int index
            required property string modelData
            width: ListView.view ? ListView.view.width : implicitWidth
            highlighted: combo.highlightedIndex === index
            contentItem: PlainLabel {
                text: entry.modelData
                color: entry.highlighted ? entry.palette.highlightedText : entry.palette.text
            }
        }
        onActivated: index => {
            control.pick(index)
            currentIndex = Qt.binding(() => control.currentIndex)
        }
    }
}
