import QtQuick
import QtQuick.Controls
import HyprConfig.Core

// Boolean: a switch, with "On" or "Off" next to it.
Switch {
    id: control

    required property Option option
    // Where inside the option's value this control edits (ui-bridge.md §6.7). Empty: the whole
    // value.
    property var path: []
    readonly property ValueSchema node: path.length > 0 ? option.schemaAt(path) : option.schema
    readonly property var current: Core.valueAt(option.effectiveValue, path)

    function apply(v: bool): void {
        if (path.length > 0)
            option.setAt(path, v)
        else
            option.set(v)
    }

    checked: current === true
    text: checked ? qsTr("On") : qsTr("Off")
    enabled: option.editable && !option.target.busy && node !== null && !node.readOnly && !node.executes
    Accessible.name: path.length > 0 && node ? option.title + ", " + node.title : option.title
    // Same width for "On" and "Off", so the switch does not move when toggled.
    implicitWidth: leftPadding + implicitIndicatorWidth + spacing
                   + Math.max(onMetrics.advanceWidth, offMetrics.advanceWidth) + rightPadding

    TextMetrics { id: onMetrics; font: control.font; text: qsTr("On") }
    TextMetrics { id: offMetrics; font: control.font; text: qsTr("Off") }

    onToggled: {
        apply(checked)
        // The core decides: whatever it kept is what the switch shows.
        checked = Qt.binding(() => control.current === true)
    }
}
