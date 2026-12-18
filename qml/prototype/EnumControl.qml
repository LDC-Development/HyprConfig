import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Choice between fixed values: radio buttons for up to 3 values, a combo box for more.
Item {
    id: control

    required property var option
    readonly property var values: option.schema.enumValues || []
    readonly property var labels: option.schema.enumLabels || values.map(String)
    readonly property int currentIndex: values.indexOf(option.effectiveValue)
    readonly property bool useRadios: values.length <= 3

    implicitWidth: useRadios ? radios.implicitWidth : combo.implicitWidth
    implicitHeight: useRadios ? radios.implicitHeight : combo.implicitHeight
    enabled: option.editable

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

                text: modelData
                checked: index === control.currentIndex
                ButtonGroup.group: group
                contentItem: PlainLabel {
                    leftPadding: radio.indicator.width + radio.spacing
                    text: radio.text
                    verticalAlignment: Text.AlignVCenter
                }
                onClicked: {
                    control.option.set(control.values[index])
                    checked = Qt.binding(() => radio.index === control.currentIndex)
                }
            }
        }
    }

    ComboBox {
        id: combo
        visible: !control.useRadios
        implicitWidth: 240
        model: control.useRadios ? [] : control.labels
        currentIndex: control.currentIndex
        onActivated: index => {
            control.option.set(control.values[index])
            currentIndex = Qt.binding(() => control.currentIndex)
        }
    }
}
