import QtQuick
import QtQuick.Controls

// Boolean option: a switch, with "On"/"Off" next to it.
Switch {
    id: control

    required property var option

    checked: option.effectiveValue === true
    text: checked ? qsTr("On") : qsTr("Off")
    enabled: option.editable
    // Same width for "On" and "Off", so the switch does not move when toggled.
    implicitWidth: leftPadding + implicitIndicatorWidth + spacing
                   + Math.max(onMetrics.advanceWidth, offMetrics.advanceWidth) + rightPadding

    TextMetrics { id: onMetrics; font: control.font; text: qsTr("On") }
    TextMetrics { id: offMetrics; font: control.font; text: qsTr("Off") }

    onToggled: {
        option.set(checked)
        checked = Qt.binding(() => control.option.effectiveValue === true)
    }
}
