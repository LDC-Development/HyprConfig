pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "Util.js" as Util

// Font family: the installed families, or any name typed in.
ColumnLayout {
    id: control

    required property var option
    property var path: []
    readonly property var node: (path.length > 0 ? Util.schemaAt(option.schema, path) : option.schema) || ({})
    readonly property var currentValue: Util.valueAt(option.effectiveValue, path)
    readonly property string current: currentValue !== undefined ? String(currentValue) : ""
    property string error: ""

    function submit(text) {
        const result = path.length > 0 ? option.setAt(path, text) : option.set(text)
        error = result.ok ? "" : result.issues[0].message
    }

    spacing: 2
    enabled: option.editable && node.readOnly !== true

    FontMetrics { id: metrics }

    ComboBox {
        id: combo
        Layout.alignment: Qt.AlignRight
        implicitWidth: metrics.averageCharacterWidth * 32
        editable: true
        model: Qt.fontFamilies()
        currentIndex: find(control.current)
        editText: control.current
        Accessible.name: control.path.length > 0 ? control.option.title + ", " + control.node.title : control.option.title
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
        onActivated: index => control.submit(textAt(index))
        onAccepted: control.submit(editText)
    }

    FieldError {
        Layout.alignment: Qt.AlignRight
        text: control.error
    }
}
