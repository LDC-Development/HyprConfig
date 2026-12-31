pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls

// A combo box whose entries are shown as plain text.
ComboBox {
    id: combo

    implicitWidth: metrics.averageCharacterWidth * 32

    FontMetrics { id: metrics }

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
}
