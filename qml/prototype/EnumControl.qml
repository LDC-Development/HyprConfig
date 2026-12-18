pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "Util.js" as Util

// Choice between fixed values: radio buttons for up to 3 values, a combo box for more.
Item {
    id: control

    required property var option
    property var path: []
    readonly property var node: (path.length > 0 ? Util.schemaAt(option.schema, path) : option.schema) || ({})
    readonly property var current: Util.valueAt(option.effectiveValue, path)
    readonly property var values: node.enumValues || []
    readonly property var labels: node.enumLabels || values.map(String)
    readonly property int currentIndex: Util.enumIndexOf(node, current)
    readonly property bool useRadios: values.length <= 3
    readonly property string accessibleName: path.length > 0 ? option.title + ", " + node.title : option.title

    function apply(v) {
        return path.length > 0 ? option.setAt(path, v) : option.set(v)
    }

    implicitWidth: useRadios ? radios.implicitWidth : combo.implicitWidth
    implicitHeight: useRadios ? radios.implicitHeight : combo.implicitHeight
    enabled: option.editable && node.readOnly !== true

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
                    control.apply(control.values[index])
                    checked = Qt.binding(() => radio.index === control.currentIndex)
                }
            }
        }
    }

    ComboBox {
        id: combo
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
            control.apply(control.values[index])
            currentIndex = Qt.binding(() => control.currentIndex)
        }
    }
}
