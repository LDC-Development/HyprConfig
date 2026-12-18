pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "FakeData.js" as FakeData

// HyprConfig UI prototype: the agreed visual design, with fake data. Not built, not shipped.
// Run from the repository root:  QT_QUICK_CONTROLS_STYLE=Fusion qml6 qml/prototype/Prototype.qml
ApplicationWindow {
    id: window

    property var targets: []
    readonly property var shownTargets: targets.filter(t => t.installed)
    property bool darkPreview: Qt.application.arguments.indexOf("--dark") >= 0
    property bool quitting: false

    function rebuild() {
        const old = targets
        targets = FakeData.build(optionComponent, targetComponent, window)
        tabs.currentIndex = 0
        Qt.callLater(() => old.forEach(t => t.destroy()))
    }
    function target(key) {
        return targets.find(t => t.key === key) || null
    }
    function applyPalette() {
        const dark = { window: "#202326", windowText: "#fcfcfc", base: "#141618", alternateBase: "#1d1f22",
                       text: "#fcfcfc", button: "#292c30", buttonText: "#fcfcfc", highlight: "#3daee9",
                       highlightedText: "#fcfcfc", placeholderText: "#a1a9b1", mid: "#3c4045",
                       midlight: "#33373b", light: "#404448", dark: "#151719", shadow: "#0b0c0d",
                       toolTipBase: "#292c30", toolTipText: "#fcfcfc" }
        for (const role in dark)
            palette[role] = darkPreview ? dark[role] : systemPalette[role] !== undefined ? systemPalette[role] : palette[role]
        if (darkPreview) {
            palette.disabled.text = "#6e7175"
            palette.disabled.windowText = "#6e7175"
            palette.disabled.buttonText = "#6e7175"
        }
    }

    width: 1120
    height: 760
    minimumWidth: 820
    minimumHeight: 560
    visible: true
    title: qsTr("HyprConfig (prototype)")
    Component.onCompleted: {
        rebuild()
        if (darkPreview)
            applyPalette()
    }

    Component { id: optionComponent; FakeOption {} }
    Component { id: targetComponent; FakeTarget {} }
    SystemPalette { id: systemPalette; colorGroup: SystemPalette.Active }

    header: TabBar {
        id: tabs
        Repeater {
            model: window.shownTargets

            TabButton {
                id: tab
                required property var modelData
                text: modelData.title
                width: Math.max(150, implicitWidth + 24)
                Accessible.name: modelData.title + (modelData.hasUnsavedChanges ? qsTr(", unsaved changes") : "")
                // The title is shown as plain text; the dot is only drawn, the name above says it.
                contentItem: Item {
                    implicitWidth: tabRow.implicitWidth
                    implicitHeight: tabRow.implicitHeight
                    Row {
                        id: tabRow
                        anchors.centerIn: parent
                        spacing: 8
                        PlainLabel {
                            text: tab.modelData.title
                            color: tab.palette.windowText
                        }
                        PlainLabel {
                            visible: tab.modelData.hasUnsavedChanges
                            text: "●"
                            color: tab.palette.highlight
                            Accessible.ignored: true
                        }
                    }
                }
            }
        }
    }

    StackLayout {
        anchors.fill: parent
        currentIndex: tabs.currentIndex

        Repeater {
            model: window.shownTargets

            TargetView {
                required property var modelData
                target: modelData
                others: window.shownTargets.filter(t => t !== modelData)
            }
        }
    }

    onClosing: close => {
        if (!quitting && targets.some(t => t.hasUnsavedChanges)) {
            close.accepted = false
            quitDialog.open()
        }
    }

    Dialog {
        id: quitDialog
        width: 420
        parent: Overlay.overlay
        anchors.centerIn: parent
        modal: true
        title: qsTr("Quit without saving?")
        standardButtons: Dialog.Discard | Dialog.Cancel
        onDiscarded: {
            window.quitting = true
            Qt.quit()
        }
        PlainLabel {
            width: quitDialog.availableWidth
            wrapMode: Text.Wrap
            text: qsTr("Unsaved changes: %1.").arg(window.targets.filter(t => t.hasUnsavedChanges)
                                                       .map(t => t.title + " (" + t.changeCount + ")").join(", "))
        }
    }

    // Demo switches. Not part of the design.
    Window {
        title: "HyprConfig prototype: demo switches"
        width: 380
        height: 260
        visible: !window.quitting

        Page {
            anchors.fill: parent
            padding: 12

            ColumnLayout {
                anchors.fill: parent
                spacing: 8

                PlainLabel {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: "Not part of the design: these switches change the fake data."
                }
                CheckBox {
                    text: "Dark palette (preview a dark system theme)"
                    checked: window.darkPreview
                    onToggled: {
                        window.darkPreview = checked
                        window.applyPalette()
                    }
                }
                CheckBox {
                    text: "Caelestia installed"
                    checked: true
                    onToggled: {
                        const t = window.target("caelestia")
                        if (t) t.installed = checked
                        tabs.currentIndex = 0
                    }
                }
                RowLayout {
                    PlainLabel { text: "Caelestia state:" }
                    ComboBox {
                        model: ["Ready", "Version too old", "File can't be read"]
                        onActivated: index => {
                            const t = window.target("caelestia")
                            if (t) t.demoState(["ready", "tooOld", "broken"][index])
                        }
                    }
                }
                Button {
                    text: "Reset fake data"
                    onClicked: window.rebuild()
                }
                Item { Layout.fillHeight: true }
            }
        }
    }
}
