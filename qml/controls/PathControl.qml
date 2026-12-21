import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import HyprConfig.Core

// Path: the text, plus "Choose…", which opens Qt's file or folder dialog. The dialog only hands
// the path back; the control passes it to the core like typed text, and the core checks it
// (CLAUDE.md, QML rules). The path is never opened, loaded or shown as a picture
// (ui-bridge.md §6.6).
ColumnLayout {
    id: control

    required property Option option
    property var path: []
    readonly property ValueSchema node: path.length > 0 ? option.schemaAt(path) : option.schema
    readonly property var currentValue: Core.valueAt(option.effectiveValue, path)
    readonly property string current: currentValue !== undefined ? String(currentValue) : ""
    readonly property string accessibleName: path.length > 0 && node ? option.title + ", " + node.title : option.title
    property string error: ""

    function submit(text: string): void {
        const result = path.length > 0 ? option.setAt(path, text) : option.set(text)
        error = result.ok ? "" : result.issues[0].message
        if (result.ok)
            field.text = Qt.binding(() => control.current)
    }

    spacing: 2
    enabled: option.editable && !option.target.busy && node !== null && !node.readOnly && !node.executes

    FontMetrics { id: metrics }

    Row {
        Layout.alignment: Qt.AlignRight
        spacing: metrics.averageCharacterWidth

        TextField {
            id: field
            objectName: "field"
            width: metrics.averageCharacterWidth * 34
            text: control.current
            placeholderText: control.option.effectiveSource === Option.FromTarget ? qsTr("Automatic") : qsTr("Not set")
            Accessible.name: control.accessibleName
            Keys.onEscapePressed: {
                text = Qt.binding(() => control.current)
                control.error = ""
            }
            onEditingFinished: if (text !== control.current || control.error.length > 0) control.submit(text)
        }

        Button {
            id: choose
            text: qsTr("Choose…")
            Accessible.name: qsTr("Choose a file or folder for %1").arg(control.accessibleName)
            onClicked: chooseMenu.popup(choose, 0, choose.height)

            Menu {
                id: chooseMenu
                MenuItem {
                    text: qsTr("A file…")
                    onTriggered: fileDialog.open()
                }
                MenuItem {
                    text: qsTr("A folder…")
                    onTriggered: folderDialog.open()
                }
            }
        }
    }

    FieldError {
        Layout.alignment: Qt.AlignRight
        Layout.maximumWidth: metrics.averageCharacterWidth * 34
        text: control.error
    }

    FileDialog {
        id: fileDialog
        title: qsTr("Choose a file")
        onAccepted: control.submit(ControlUtil.localPath(selectedFile))
    }

    FolderDialog {
        id: folderDialog
        title: qsTr("Choose a folder")
        onAccepted: control.submit(ControlUtil.localPath(selectedFolder))
    }
}
