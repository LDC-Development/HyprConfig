pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// A choice in the welcome flow: radio buttons, each with a line or two of explanation under it.
ColumnLayout {
    id: choice

    property string title: ""        // for screen readers
    property var items: []           // [{ value, title, description, tag }]
    property var current
    signal chosen(var value)

    spacing: 14

    ButtonGroup { id: group }

    Repeater {
        model: choice.items

        ColumnLayout {
            id: item
            required property var modelData
            Layout.fillWidth: true
            spacing: 2

            RadioButton {
                id: radio
                checked: item.modelData.value === choice.current
                ButtonGroup.group: group
                text: item.modelData.title
                Accessible.name: choice.title + ": " + item.modelData.title
                                 + (item.modelData.tag ? ", " + item.modelData.tag : "")
                Accessible.description: item.modelData.description || ""
                contentItem: RowLayout {
                    spacing: 10
                    PlainLabel {
                        Layout.leftMargin: radio.indicator.width + radio.spacing
                        text: radio.text
                        font.bold: true
                    }
                    PlainLabel {
                        visible: text.length > 0
                        text: item.modelData.tag || ""
                        color: radio.palette.highlight
                    }
                }
                onClicked: choice.chosen(item.modelData.value)
            }
            PlainLabel {
                Layout.fillWidth: true
                Layout.leftMargin: radio.indicator.width + radio.spacing + radio.leftPadding
                wrapMode: Text.Wrap
                opacity: 0.72
                text: item.modelData.description || ""
            }
        }
    }
}
