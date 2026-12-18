import QtQuick
import QtQuick.Controls
import "Util.js" as Util

// Command field: shown, never edited (schema contract §13, rule 4). The row explains why.
TextField {
    id: control

    required property var option
    property var path: []

    implicitWidth: metrics.averageCharacterWidth * 34
    readOnly: true
    font.family: "monospace"
    text: Util.commandText(Util.valueAt(option.effectiveValue, path))
    Accessible.name: path.length > 0 ? option.title + ", " + (Util.schemaAt(option.schema, path) || {}).title : option.title
    Accessible.description: qsTr("Read only: a command.")

    FontMetrics { id: metrics }
}
