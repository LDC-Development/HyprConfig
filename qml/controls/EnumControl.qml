pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprConfig.Core

// Choice between fixed values: radio buttons for up to 3 values, a combo box for more. A value
// read without regard to case shows its matching entry (ui-bridge.md §6.6).
//
// Also for a field that may stay without a value, on or off included: it is a combo box then, and its
// first entry says "Not set".
Item {
    id: control

    required property Option option
    property var path: []
    readonly property ValueSchema node: path.length > 0 ? option.schemaAt(path) : option.schema
    readonly property var current: ControlUtil.partAt(option, path)
    readonly property bool canBeUnset: ControlUtil.canBeUnset(node)
    readonly property bool isBool: node !== null && node.kind === ValueSchema.Boolean
    // The entries, as values and as texts. `undefined` stands for "not set".
    readonly property var values: (canBeUnset ? [undefined] : []).concat(isBool ? [true, false] : ownValues)
    readonly property var labels: (canBeUnset ? [qsTr("Not set")] : []).concat(isBool ? [qsTr("On"), qsTr("Off")] : ownLabels)
    readonly property var ownValues: node ? Array.from(node.enumValues) : []
    readonly property var ownLabels: node && node.enumLabels.length === ownValues.length ? Array.from(node.enumLabels)
                                                                                         : ownValues.map(String)
    readonly property int currentIndex: {
        if (current === undefined || isBool)
            return values.indexOf(current)
        const own = node ? node.enumIndexOf(current) : -1
        return own < 0 || !canBeUnset ? own : own + 1
    }
    readonly property bool useRadios: values.length <= 3 && !canBeUnset
    readonly property string accessibleName: ControlUtil.partName(option, path)

    function pick(index: int): void {
        // Picking the entry that is already set changes nothing, so a value read as "icons" is
        // not rewritten as "Icons" (schema contract §5.4).
        if (index === currentIndex && (current === undefined || Core.valueAt(option.value, path) !== undefined))
            return
        ControlUtil.store(option, path, values[index])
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

    ChoiceBox {
        id: combo
        objectName: "combo"
        visible: !control.useRadios
        implicitWidth: metrics.averageCharacterWidth * (control.isBool ? 14 : 32)
        model: control.useRadios ? [] : control.labels
        currentIndex: control.currentIndex
        Accessible.name: control.accessibleName
        onActivated: index => {
            control.pick(index)
            currentIndex = Qt.binding(() => control.currentIndex)
        }
    }
}
