import QtQuick
import QtQuick.Controls

// A tooltip that shows its text as plain text. Qt's own ToolTip reads markup.
ToolTip {
    id: tip

    delay: 500
    contentItem: PlainLabel {
        text: tip.text
        wrapMode: Text.Wrap
        color: tip.palette.toolTipText
    }
}
