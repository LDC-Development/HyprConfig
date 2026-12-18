import QtQuick
import QtQuick.Controls
import "Util.js" as Util

// Command field: shown, never edited (schema contract §13, rule 4). The row explains why.
TextField {
    required property var option

    width: 260
    implicitWidth: 260
    readOnly: true
    font.family: "monospace"
    text: Util.commandText(option.effectiveValue)
}
