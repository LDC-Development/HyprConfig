import QtQuick
import QtQuick.Controls
import "Util.js" as Util

// Boolean: a switch, with "On"/"Off" next to it.
Switch {
    id: control

    required property var option
    property var path: []
    readonly property var node: (path.length > 0 ? Util.schemaAt(option.schema, path) : option.schema) || ({})
    readonly property var current: Util.valueAt(option.effectiveValue, path)

    function apply(v) {
        return path.length > 0 ? option.setAt(path, v) : option.set(v)
    }

    checked: current === true
    text: checked ? qsTr("On") : qsTr("Off")
    enabled: option.editable && node.readOnly !== true
    Accessible.name: path.length > 0 ? option.title + ", " + node.title : option.title
    // Same width for "On" and "Off", so the switch does not move when toggled.
    implicitWidth: leftPadding + implicitIndicatorWidth + spacing
                   + Math.max(onMetrics.advanceWidth, offMetrics.advanceWidth) + rightPadding

    TextMetrics { id: onMetrics; font: control.font; text: qsTr("On") }
    TextMetrics { id: offMetrics; font: control.font; text: qsTr("Off") }

    onToggled: {
        apply(checked)
        checked = Qt.binding(() => control.current === true)
    }
}
