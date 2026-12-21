pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprConfig.Core

// Font family: the installed families, or any name typed in. The list comes from Qt; nothing is
// loaded from a value (ui-bridge.md §6.6).
ColumnLayout {
    id: control

    required property Option option
    property var path: []
    readonly property ValueSchema node: path.length > 0 ? option.schemaAt(path) : option.schema
    readonly property var currentValue: Core.valueAt(option.effectiveValue, path)
    readonly property string current: currentValue !== undefined ? String(currentValue) : ""
    property string error: ""

    function submit(text: string): void {
        const result = path.length > 0 ? option.setAt(path, text) : option.set(text)
        error = result.ok ? "" : result.issues[0].message
        if (result.ok)
            combo.editText = Qt.binding(() => control.current)
    }

    spacing: 2
    enabled: option.editable && !option.target.busy && node !== null && !node.readOnly && !node.executes

    FontMetrics { id: metrics }

    ComboBox {
        id: combo
        objectName: "combo"
        Layout.alignment: Qt.AlignRight
        implicitWidth: metrics.averageCharacterWidth * 32
        editable: true
        model: Qt.fontFamilies()
        currentIndex: find(control.current)
        editText: control.current
        Accessible.name: control.path.length > 0 && control.node ? control.option.title + ", " + control.node.title
                                                                 : control.option.title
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
