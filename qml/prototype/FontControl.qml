import QtQuick
import QtQuick.Controls

// Font family option: the installed families, or any name typed in.
ComboBox {
    id: control

    required property var option

    implicitWidth: 240
    editable: true
    enabled: option.editable
    model: Qt.fontFamilies()
    currentIndex: find(String(option.effectiveValue))
    editText: String(option.effectiveValue)
    onActivated: index => option.set(textAt(index))
    onAccepted: option.set(editText)
}
