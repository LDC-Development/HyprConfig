import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import "Util.js" as Util

// Color: a swatch that opens Qt's color dialog, and the code to type or paste. A code the core
// refuses stays in the field, with the reason under it.
ColumnLayout {
    id: control

    required property var option
    property var path: []
    readonly property var node: (path.length > 0 ? Util.schemaAt(option.schema, path) : option.schema) || ({})
    readonly property var current: Util.valueAt(option.effectiveValue, path)
    readonly property bool alpha: node.alpha === true
    readonly property string shown: Util.colorText(current, alpha)
    readonly property string accessibleName: path.length > 0 ? option.title + ", " + node.title : option.title
    property string error: ""

    function apply(v) {
        return path.length > 0 ? option.setAt(path, v) : option.set(v)
    }
    function submit(text) {
        let t = text.trim().toUpperCase()
        if (t.length > 0 && !t.startsWith("#"))
            t = "#" + t
        // HyprConfig's form is #RRGGBBAA; #RRGGBB means fully opaque.
        if (/^#[0-9A-F]{6}$/.test(t))
            t += "FF"
        const result = apply(t)
        error = result.ok ? "" : result.issues[0].message
        if (result.ok)
            field.text = Qt.binding(() => control.shown)
    }

    spacing: 2
    enabled: option.editable && node.readOnly !== true

    FontMetrics { id: metrics }

    Row {
        Layout.alignment: Qt.AlignRight
        spacing: metrics.averageCharacterWidth

        Button {
            id: swatch
            implicitWidth: metrics.averageCharacterWidth * 6
            implicitHeight: field.implicitHeight
            Accessible.name: qsTr("Choose a color for %1").arg(control.accessibleName)
            contentItem: Item {
                // Light and dark halves, so a transparent color still shows.
                Row {
                    anchors.fill: parent
                    Rectangle { width: parent.width / 2; height: parent.height; color: "#ffffff" }
                    Rectangle { width: parent.width / 2; height: parent.height; color: "#404040" }
                }
                Rectangle {
                    anchors.fill: parent
                    color: Util.toQmlColor(control.current)
                    border.color: swatch.palette.mid
                }
            }
            PlainToolTip {
                visible: swatch.hovered
                text: qsTr("Choose a color")
            }
            onClicked: {
                dialog.selectedColor = Util.toQmlColor(control.current)
                dialog.open()
            }
        }

        TextField {
            id: field
            width: metrics.averageCharacterWidth * (control.alpha ? 11 : 9) + leftPadding + rightPadding
            font.family: "monospace"
            text: control.shown
            Accessible.name: control.accessibleName
            Keys.onEscapePressed: {
                text = Qt.binding(() => control.shown)
                control.error = ""
            }
            onEditingFinished: if (text !== control.shown || control.error.length > 0) control.submit(text)
        }
    }

    FieldError {
        Layout.alignment: Qt.AlignRight
        Layout.maximumWidth: metrics.averageCharacterWidth * 36
        text: control.error
    }

    ColorDialog {
        id: dialog
        title: qsTr("Choose a color")
        options: control.alpha ? ColorDialog.ShowAlphaChannel : 0
        onAccepted: {
            control.apply(Util.fromQmlColor(selectedColor, control.alpha))
            control.error = ""
            field.text = Qt.binding(() => control.shown)
        }
    }
}
