import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import HyprConfig.Core

// Path: the text, plus "Choose…", which opens Qt's file or folder dialog. The dialog only hands
// the path back; the control passes it to the core like typed text, and the core checks it
// (CLAUDE.md, QML rules). The path is never opened, loaded or shown as a picture
// (ui-bridge.md §6.6). A sensitive path is masked until the user reveals it.
ColumnLayout {
    id: control

    required property Option option
    property var path: []
    readonly property ValueSchema node: path.length > 0 ? option.schemaAt(path) : option.schema
    readonly property var currentValue: Core.valueAt(option.effectiveValue, path)
    readonly property string current: currentValue !== undefined ? String(currentValue) : ""
    readonly property string accessibleName: path.length > 0 && node ? option.title + ", " + node.title : option.title
    readonly property alias error: field.error

    function submit(text: string): void {
        field.finish(path.length > 0 ? option.setAt(path, text) : option.set(text))
    }

    spacing: 2
    enabled: option.editable && !option.target.busy && node !== null && !node.readOnly && !node.executes

    FontMetrics { id: metrics }

    Row {
        Layout.alignment: Qt.AlignRight
        spacing: metrics.averageCharacterWidth

        DraftField {
            id: field
            objectName: "field"
            width: metrics.averageCharacterWidth * 34
            current: control.current
            modified: control.option.isModified
            masked: control.option.sensitive && !reveal.revealed
            placeholderText: control.option.effectiveSource === Option.FromTarget ? qsTr("Automatic") : qsTr("Not set")
            Accessible.name: control.accessibleName
            onSubmitted: draft => control.submit(draft)
        }

        RevealButton {
            id: reveal
            objectName: "reveal"
            visible: control.option.sensitive
            title: control.option.title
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
