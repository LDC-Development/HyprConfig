import QtQuick
import HyprConfig.Core

// The control for a part of a value, inside the control of the whole value. FieldControl picks it,
// but it also uses the controls that need this one, and QML refuses types that need each other. So
// it is loaded by its file name, which is always this one.
Loader {
    id: partLoader

    required property Option option
    required property var path
    readonly property ValueSchema node: option.schemaAt(path)
    // Whether it takes the whole width.
    readonly property bool wide: node !== null && ControlUtil.isWide(node)

    Component.onCompleted: setSource("FieldControl.qml", { option: option, path: path, compact: true })
}
