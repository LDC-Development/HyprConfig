import QtQuick
import HyprConfig.Core

// Lists, groups, maps and values of several types: a short summary until their editors come
// (#19). Nothing here can change the value.
PlainLabel {
    id: control

    required property Option option
    property var path: []
    readonly property ValueSchema node: path.length > 0 ? option.schemaAt(path) : option.schema
    readonly property var current: Core.valueAt(option.effectiveValue, path)

    text: current === undefined ? qsTr("Not set") : ControlUtil.formatValue(option, current, node)
    opacity: 0.8
    Accessible.name: option.title
}
