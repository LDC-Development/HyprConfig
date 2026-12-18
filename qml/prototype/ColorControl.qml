import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import "Util.js" as Util

// Color option: a swatch that opens Qt's color dialog, and the code to type or paste.
Row {
    id: control

    required property var option
    readonly property bool alpha: option.schema.alpha === true
    readonly property string shown: Util.colorText(option.effectiveValue, alpha)

    spacing: 6
    enabled: option.editable

    Button {
        id: swatch
        implicitWidth: 44
        implicitHeight: field.implicitHeight
        ToolTip.visible: hovered
        ToolTip.delay: 600
        ToolTip.text: qsTr("Choose a color")
        contentItem: Item {
            // Light and dark halves, so a transparent color still shows.
            Row {
                anchors.fill: parent
                Rectangle { width: parent.width / 2; height: parent.height; color: "#ffffff" }
                Rectangle { width: parent.width / 2; height: parent.height; color: "#404040" }
            }
            Rectangle {
                anchors.fill: parent
                color: Util.toQmlColor(control.option.effectiveValue)
                border.color: swatch.palette.mid
            }
        }
        onClicked: {
            dialog.selectedColor = Util.toQmlColor(control.option.effectiveValue)
            dialog.open()
        }
    }

    TextField {
        id: field
        width: control.alpha ? 118 : 96
        font.family: "monospace"
        text: control.shown
        validator: RegularExpressionValidator {
            regularExpression: control.alpha ? /#?[0-9A-Fa-f]{0,8}/ : /#?[0-9A-Fa-f]{0,6}/
        }
        onEditingFinished: {
            let t = text.toUpperCase()
            if (!t.startsWith("#"))
                t = "#" + t
            if (/^#[0-9A-F]{6}$/.test(t))
                control.option.set(t + "FF")
            else if (control.alpha && /^#[0-9A-F]{8}$/.test(t))
                control.option.set(t)
            text = Qt.binding(() => control.shown)
        }
    }

    ColorDialog {
        id: dialog
        title: control.option.title
        options: control.alpha ? ColorDialog.ShowAlphaChannel : 0
        onAccepted: control.option.set(Util.fromQmlColor(selectedColor, control.alpha))
    }
}
