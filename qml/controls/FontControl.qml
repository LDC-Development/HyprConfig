pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprConfig.Core

// Font family: the installed families, or any name typed in. The list comes from Qt; nothing is
// loaded from a value (ui-bridge.md §6.6). A typed name behaves as in DraftField: it is submitted
// on Enter and on leaving the field, a refused one stays with the reason, and Escape, a new value
// or an undo brings the current one back. A sensitive value is hidden until the user reveals it.
ColumnLayout {
    id: control

    required property Option option
    property var path: []
    readonly property ValueSchema node: path.length > 0 ? option.schemaAt(path) : option.schema
    readonly property var currentValue: Core.valueAt(option.effectiveValue, path)
    readonly property string current: currentValue !== undefined ? String(currentValue) : ""
    readonly property bool masked: option.sensitive && !reveal.revealed
    readonly property bool modified: option.isModified
    property string error: ""
    // The user typed something that is not stored yet. A ComboBox also changes its text on its
    // own: to that of its entry, or to nothing for a font that is not installed, some time after
    // the entry changes. Only what the user typed counts; anything else goes back to `current`.
    property bool drafting: false

    function showCurrent(): void {
        drafting = false
        combo.currentIndex = combo.find(current)
        combo.editText = current
        error = ""
    }
    function submit(text: string): void {
        const result = path.length > 0 ? option.setAt(path, text) : option.set(text)
        if (result.ok)
            showCurrent()
        else
            error = result.issues[0].message
    }

    onCurrentChanged: showCurrent()
    onModifiedChanged: if (!modified) showCurrent()

    spacing: 2
    enabled: option.editable && !option.target.busy && node !== null && !node.readOnly && !node.executes

    FontMetrics { id: metrics }

    Row {
        Layout.alignment: Qt.AlignRight
        spacing: metrics.averageCharacterWidth

        // The list would give the value away by its highlight, so a hidden value hides it whole.
        PlainLabel {
            objectName: "cover"
            anchors.verticalCenter: parent.verticalCenter
            visible: control.masked
            text: ControlUtil.hiddenText
            Accessible.name: qsTr("%1, hidden").arg(control.option.title)
        }

        ComboBox {
            id: combo
            objectName: "combo"
            visible: !control.masked
            implicitWidth: metrics.averageCharacterWidth * 32
            editable: true
            model: Qt.fontFamilies()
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
            Component.onCompleted: control.showCurrent()
            onEditTextChanged: if (!control.drafting && editText !== control.current) editText = control.current
            onActivated: index => {
                control.drafting = false
                control.submit(textAt(index))
            }
            onAccepted: if (control.drafting) control.submit(editText)
            onActiveFocusChanged: if (!activeFocus && control.drafting) control.submit(editText)
            Keys.onEscapePressed: event => {
                // With the list open, Escape only closes it.
                if (popup.visible)
                    event.accepted = false
                else
                    control.showCurrent()
            }
        }

        Connections {
            target: combo.contentItem
            function onTextEdited() { control.drafting = true }
        }

        RevealButton {
            id: reveal
            objectName: "reveal"
            visible: control.option.sensitive
            title: control.option.title
        }
    }

    FieldError {
        Layout.alignment: Qt.AlignRight
        text: control.error
    }
}
