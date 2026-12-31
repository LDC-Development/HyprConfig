import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprConfig.Core

// One line of NewPartForm: a name, and a text, a number or a choice to give.
RowLayout {
    id: question

    required property string key // what the answer is called in the form
    required property string title
    property ValueSchema node: null // null for a free text, such as the key of a map
    property string hint: ""        // an example
    property real nameWidth: 0      // of the whole form
    readonly property real wantedNameWidth: name.implicitWidth
    readonly property bool choice: node !== null && node.enumValues.length > 0
    readonly property bool number: !choice && node !== null
                                   && (node.kind === ValueSchema.Integer || node.kind === ValueSchema.Number)

    signal accepted()
    signal escaped()

    function clear() {
        field.clear()
        combo.currentIndex = 0
    }
    function focusInput() {
        if (choice)
            combo.forceActiveFocus(Qt.TabFocusReason)
        else
            field.forceActiveFocus(Qt.TabFocusReason)
    }
    // `undefined` for a text that is no number where one is needed.
    function answer(): var {
        if (choice)
            return node.enumValues[combo.currentIndex]
        return number ? ControlUtil.numberFrom(field.text) : field.text
    }

    spacing: metrics.averageCharacterWidth * 1.5

    FontMetrics { id: metrics }

    PlainLabel {
        id: name
        Layout.preferredWidth: Math.max(question.nameWidth, implicitWidth)
        opacity: 0.85
        text: question.title
    }
    TextField {
        id: field
        objectName: "answer"
        Layout.preferredWidth: metrics.averageCharacterWidth * (question.number ? 12 : 34)
        visible: !question.choice
        placeholderText: question.hint
        Accessible.name: question.title
        onAccepted: question.accepted()
        Keys.onEscapePressed: question.escaped()
    }
    PlainLabel {
        visible: text.length > 0
        opacity: 0.8
        text: question.number ? ControlUtil.unitLabel(question.node.unit) : ""
    }
    ChoiceBox {
        id: combo
        objectName: "answerChoice"
        visible: question.choice
        model: question.choice ? question.node.enumLabels : []
        Accessible.name: question.title
    }
}
