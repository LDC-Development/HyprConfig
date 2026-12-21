import QtQuick
import QtQuick.Controls
import HyprConfig.Core

// Command field: shown, never edited (schema contract §13, rule 4). OptionRow explains why on
// screen; the field also says so to a screen reader.
TextField {
    id: control

    required property Option option
    property var path: []
    readonly property ValueSchema node: path.length > 0 ? option.schemaAt(path) : option.schema

    implicitWidth: metrics.averageCharacterWidth * 34
    readOnly: true
    font.family: "monospace"
    text: ControlUtil.commandText(Core.valueAt(option.effectiveValue, path))
    Accessible.name: path.length > 0 && node ? option.title + ", " + node.title : option.title
    Accessible.description: qsTr("Read only: a command.")

    FontMetrics { id: metrics }
}
