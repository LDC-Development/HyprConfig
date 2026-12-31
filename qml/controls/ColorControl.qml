import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import HyprConfig.Core

// Color: a swatch that opens Qt's color dialog, and the code to type or paste. Colors go
// through Core.toColor and Core.fromColor, because QML puts the alpha channel first and
// HyprConfig puts it last (ui-bridge.md §4). A code the core refuses stays in the field, with
// the reason under it.
ColumnLayout {
    id: control

    required property Option option
    property var path: []
    readonly property ValueSchema node: path.length > 0 ? option.schemaAt(path) : option.schema
    readonly property var current: ControlUtil.partAt(option, path)
    readonly property bool alpha: node !== null && node.alpha
    readonly property string shown: ControlUtil.colorText(current, alpha)
    readonly property string accessibleName: ControlUtil.partName(option, path)
    readonly property alias error: field.error

    function submit(color: string): void {
        field.finish(ControlUtil.storeText(option, path, color))
    }

    spacing: 2
    enabled: option.editable && !option.target.busy && node !== null && !node.readOnly && !node.executes

    FontMetrics { id: metrics }

    Row {
        Layout.alignment: Qt.AlignRight
        spacing: metrics.averageCharacterWidth

        Button {
            id: swatch
            objectName: "swatch"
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
                    objectName: "swatchColor"
                    anchors.fill: parent
                    color: typeof control.current === "string" ? Core.toColor(control.current) : "transparent"
                    border.color: swatch.palette.mid
                }
            }
            PlainToolTip {
                visible: swatch.hovered
                text: qsTr("Choose a color")
            }
            onClicked: {
                if (typeof control.current === "string")
                    dialog.selectedColor = Core.toColor(control.current)
                dialog.open()
            }
        }

        DraftField {
            id: field
            objectName: "field"
            width: metrics.averageCharacterWidth * (control.alpha ? 11 : 9) + leftPadding + rightPadding
            font.family: "monospace"
            current: control.shown
            modified: control.option.isModified
            placeholderText: ControlUtil.placeholder(control.option, control.path)
            Accessible.name: control.accessibleName
            onSubmitted: draft => control.submit(ControlUtil.normalizeColor(draft))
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
        onAccepted: control.submit(Core.fromColor(selectedColor, control.alpha))
    }
}
