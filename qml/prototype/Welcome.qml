pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "FakeData.js" as FakeData
import "Util.js" as Util

// Prototype of the Phase 2 welcome flow, with fake data. Not built, not shipped.
// Full screen in the setup session; a window here.
// Run from the repository root:  QT_QUICK_CONTROLS_STYLE=Fusion qml6 qml/prototype/Welcome.qml
//
// Colors: Hyprland's default palette, from its example config (example/hyprland.lua):
// active border #33ccff -> #00ff99 at 45 degrees, inactive border #595959, shadow #1a1a1a.
ApplicationWindow {
    id: welcome

    readonly property color hyprCyan: "#33ccff"
    readonly property color hyprGreen: "#00ff99"
    readonly property color hyprGray: "#595959"
    readonly property color hyprShadow: "#1a1a1a"

    readonly property var steps: [qsTr("Language"), qsTr("Keyboard"), qsTr("Monitors"), qsTr("Shell"),
                                  qsTr("Login screen"), qsTr("Theme"), qsTr("Keybinds"), qsTr("Summary")]
    property int step: 0
    property string language: "pt_BR"
    property string shell: "caelestia"
    property string keybinds: "hyprland"
    property string monitor: "DP-1"
    property var setup: null
    property var sections: ({})

    function option(key) {
        return setup ? setup.option(key) : null
    }
    function makeSetup() {
        const t = targetComponent.createObject(welcome, { key: "setup", title: "Setup" })
        const all = []
        function o(def) {
            const created = optionComponent.createObject(t, {
                target: t, key: def.key, title: def.title, description: def.description || "",
                schema: def.schema, defaultValue: def.def
            })
            all.push(created)
            return created
        }
        function choice(values, labels) {
            return { kind: typeof values[0] === "number" ? "Integer" : "String", enumValues: values, enumLabels: labels }
        }
        const s = {}
        s.keyboard = { key: "keyboard", title: "", options: [
            o({ key: "keyboard.layout", title: "Layout", def: "br",
                schema: choice(["br", "us", "us-intl", "es", "de", "fr"],
                               ["Portuguese (Brazil)", "English (US)", "English (US, international)",
                                "Spanish", "German", "French"]) }),
            o({ key: "keyboard.variant", title: "Variant", def: "abnt2",
                schema: choice(["abnt2", "nativo", "dvorak", "thinkpad"], ["ABNT2", "Nativo", "Dvorak", "ThinkPad"]) })
        ] }
        for (const m of FakeData.monitors) {
            if (!m.connected)
                continue
            const size = m.mode.split(" · ")[0]
            const hz = m.mode.split(" · ")[1].split(" ")[0]
            s[m.name] = { key: m.name, title: m.name, options: [
                o({ key: m.name + ".resolution", title: "Resolution", def: size,
                    description: "Recommended: " + size + ", this monitor's own resolution.",
                    schema: choice([size, "1600 × 900", "1280 × 720"], [size, "1600 × 900", "1280 × 720"]) }),
                o({ key: m.name + ".refresh", title: "Refresh rate", def: hz,
                    schema: choice([hz, "60"].filter((v, i, a) => a.indexOf(v) === i),
                                   [hz + " Hz", "60 Hz"].filter((v, i, a) => a.indexOf(v) === i)) }),
                o({ key: m.name + ".scale", title: "Scale", def: 1,
                    description: "Makes everything on this monitor bigger or smaller.",
                    schema: { kind: "Number", minimum: 0.5, maximum: 3, step: 0.25 } })
            ] }
        }
        s.theme = { key: "theme", title: "", options: [
            o({ key: "theme.scheme", title: "Colors", def: "dark", schema: choice(["dark", "light"], ["Dark", "Light"]) }),
            o({ key: "theme.accent", title: "Accent color",
                description: "Borders of the focused window and highlights in the shell.",
                def: "#33CCFFFF", schema: { kind: "String", format: "Color", alpha: false } })
        ] }
        t.options = all
        setup = t
        sections = s
    }
    function valueLabel(key) {
        const o = option(key)
        if (!o)
            return ""
        const i = Util.enumIndexOf(o.schema, o.effectiveValue)
        return i >= 0 ? o.schema.enumLabels[i] : String(o.effectiveValue)
    }

    width: 1280
    height: 800
    minimumWidth: 1024
    minimumHeight: 640
    visible: true
    title: qsTr("HyprConfig setup (prototype)")
    Component.onCompleted: makeSetup()

    palette.window: hyprShadow
    palette.windowText: "#e6e6e6"
    // Fields and indicators a step lighter than the background, so radio buttons stay visible.
    palette.base: "#262626"
    palette.alternateBase: "#2e2e2e"
    palette.text: "#e6e6e6"
    palette.button: "#303030"
    palette.buttonText: "#e6e6e6"
    palette.highlight: hyprCyan
    palette.highlightedText: "#0b0b0b"
    palette.placeholderText: "#8a8a8a"
    palette.mid: hyprGray
    palette.midlight: "#3a3a3a"
    palette.light: "#4a4a4a"
    palette.dark: "#0e0e0e"
    palette.shadow: "#000000"
    palette.toolTipBase: "#2a2a2a"
    palette.toolTipText: "#e6e6e6"
    palette.disabled.text: "#6a6a6a"
    palette.disabled.windowText: "#6a6a6a"
    palette.disabled.buttonText: "#6a6a6a"

    Component { id: optionComponent; FakeOption {} }
    Component { id: targetComponent; FakeTarget {} }
    FontMetrics { id: metrics }

    // Everything sits in one item, so the screenshot harness can grab the whole window.
    Rectangle {
        anchors.fill: parent
        color: welcome.palette.window

        ColumnLayout {
            anchors.fill: parent
            spacing: 0

            WelcomeProgress {
                Layout.fillWidth: true
                steps: welcome.steps
                current: welcome.step
                gradientStart: welcome.hyprCyan
                gradientEnd: welcome.hyprGreen
                doneColor: welcome.hyprGreen
                onPicked: index => welcome.step = index
            }

            Flickable {
                id: flick
                Layout.fillWidth: true
                Layout.fillHeight: true
                contentWidth: width
                contentHeight: pageColumn.implicitHeight + 64
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar {}

                ColumnLayout {
                    id: pageColumn
                    width: Math.min(flick.width - 96, metrics.averageCharacterWidth * 115)
                    x: (flick.width - width) / 2
                    y: 36
                    spacing: 20

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 6

                        PlainLabel {
                            text: [qsTr("Choose your language"), qsTr("Keyboard"), qsTr("Monitors"),
                                   qsTr("Desktop shell"), qsTr("Login screen"), qsTr("Theme"),
                                   qsTr("Keybinds"), qsTr("Summary")][welcome.step]
                            font.bold: true
                            font.pointSize: metrics.font.pointSize * 1.7
                        }
                        PlainLabel {
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                            opacity: 0.72
                            text: [
                                qsTr("Used by HyprConfig and in the Hyprland session. You can change it later."),
                                qsTr("The keyboard layout for the Hyprland session."),
                                qsTr("Resolution, refresh rate and scale of each monitor. Click a monitor to change it."),
                                qsTr("The shell draws the bar, the launcher, notifications and the lock screen."),
                                qsTr("The screen where you pick a session and log in."),
                                qsTr("How the Hyprland session looks. Everything here can be changed later in HyprConfig."),
                                qsTr("Key combinations for windows, workspaces and programs."),
                                qsTr("Check what will happen. Nothing is installed or written until you press Install.")
                            ][welcome.step]
                        }
                    }

                    Loader {
                        Layout.fillWidth: true
                        active: welcome.setup !== null
                        sourceComponent: [languageStep, keyboardStep, monitorsStep, shellStep, loginStep,
                                          themeStep, keybindsStep, summaryStep][welcome.step]
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true
                implicitHeight: 1
                color: welcome.palette.mid
            }
            RowLayout {
                Layout.fillWidth: true
                Layout.margins: 14
                Layout.leftMargin: 28
                Layout.rightMargin: 28
                spacing: 10

                Button {
                    text: qsTr("Help")
                    onClicked: helpTip.show(qsTr("Prototype: help and the emergency keys come from the setup session."), 4000)
                    PlainToolTip { id: helpTip }
                }
                PlainLabel {
                    Layout.fillWidth: true
                    opacity: 0.72
                    text: qsTr("Step %1 of %2").arg(welcome.step + 1).arg(welcome.steps.length)
                }
                Button {
                    text: qsTr("Back")
                    enabled: welcome.step > 0
                    onClicked: welcome.step--
                }
                Button {
                    highlighted: true
                    text: welcome.step === welcome.steps.length - 1 ? qsTr("Install") : qsTr("Next")
                    onClicked: {
                        if (welcome.step < welcome.steps.length - 1)
                            welcome.step++
                        else
                            installTip.show(qsTr("Prototype: the install screen is not drawn yet."), 3000)
                    }
                    PlainToolTip { id: installTip }
                }
            }
        }
    }

    // ---- Steps ------------------------------------------------------------------------

    Component {
        id: languageStep

        ColumnLayout {
            spacing: 10

            Rectangle {
                Layout.preferredWidth: metrics.averageCharacterWidth * 56
                Layout.preferredHeight: metrics.height * 18
                color: welcome.palette.base
                border.color: welcome.palette.mid
                radius: 4

                ListView {
                    anchors.fill: parent
                    anchors.margins: 4
                    clip: true
                    model: [
                        { code: "pt_BR", name: "Português (Brasil)" },
                        { code: "en_US", name: "English (United States)" },
                        { code: "es_ES", name: "Español" },
                        { code: "de_DE", name: "Deutsch" },
                        { code: "fr_FR", name: "Français" },
                        { code: "it_IT", name: "Italiano" },
                        { code: "pl_PL", name: "Polski" },
                        { code: "ru_RU", name: "Русский" }
                    ]
                    delegate: ItemDelegate {
                        id: language
                        required property var modelData
                        width: ListView.view.width
                        highlighted: modelData.code === welcome.language
                        Accessible.name: modelData.name
                        contentItem: PlainLabel {
                            text: language.modelData.name
                            color: language.highlighted ? welcome.palette.highlightedText : welcome.palette.windowText
                        }
                        onClicked: welcome.language = modelData.code
                    }
                }
            }
            PlainLabel {
                opacity: 0.72
                text: qsTr("Detected on this computer: Português (Brasil).")
            }
        }
    }

    Component {
        id: keyboardStep

        ColumnLayout {
            spacing: 16

            SectionView {
                Layout.fillWidth: true
                section: welcome.sections.keyboard
                showChanges: false
            }
            RowLayout {
                spacing: 12
                PlainLabel { text: qsTr("Try it here:") }
                TextField {
                    Layout.preferredWidth: metrics.averageCharacterWidth * 46
                    Accessible.name: qsTr("Test the keyboard layout")
                    placeholderText: qsTr("Type ç, ã, é… to test the layout")
                }
            }
        }
    }

    Component {
        id: monitorsStep

        ColumnLayout {
            spacing: 14

            Rectangle {
                Layout.fillWidth: true
                implicitHeight: metrics.height * 12
                radius: 4
                color: welcome.palette.base
                border.color: welcome.palette.mid

                MonitorMap {
                    anchors.fill: parent
                    anchors.margins: 14
                    monitors: FakeData.monitors
                    selected: welcome.monitor
                    showAllButton: false
                    onPicked: name => {
                        if (welcome.sections[name])
                            welcome.monitor = name
                    }
                }
            }
            SectionView {
                Layout.fillWidth: true
                section: welcome.sections[welcome.monitor]
                showChanges: false
            }
        }
    }

    Component {
        id: shellStep

        ColumnLayout {
            spacing: 16

            WelcomeChoice {
                Layout.fillWidth: true
                title: qsTr("Desktop shell")
                current: welcome.shell
                onChosen: value => welcome.shell = value
                items: [
                    { value: "caelestia", title: "Caelestia", tag: qsTr("recommended"),
                      description: qsTr("A complete shell: bar, launcher, notifications, lock screen and wallpapers. HyprConfig can configure it.") },
                    { value: "none", title: qsTr("No shell for now"),
                      description: qsTr("Only Hyprland. You can add a bar and other tools yourself later.") }
                ]
            }
            PlainLabel {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                opacity: 0.72
                text: qsTr("More shells will be offered as HyprConfig supports them.")
            }
        }
    }

    Component {
        id: loginStep

        ColumnLayout {
            spacing: 14

            MessageStrip {
                Layout.fillWidth: true
                type: "positive"
                text: qsTr("This computer already uses SDDM. It stays as it is: Hyprland is added as one more session in its list, next to Plasma.")
            }
            GridLayout {
                columns: 2
                columnSpacing: 24
                rowSpacing: 8

                PlainLabel { text: qsTr("Login screen"); opacity: 0.72 }
                PlainLabel { text: qsTr("SDDM (kept)") }
                PlainLabel { text: qsTr("Sessions in its list"); opacity: 0.72 }
                PlainLabel { text: qsTr("Plasma (Wayland), Hyprland (new)") }
            }
            PlainLabel {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                opacity: 0.72
                text: qsTr("Nothing here needs a decision. When a computer has no login screen, this step offers a choice.")
            }
        }
    }

    Component {
        id: themeStep

        SectionView {
            section: welcome.sections.theme
            showChanges: false
        }
    }

    Component {
        id: keybindsStep

        ColumnLayout {
            id: keybindsColumn
            spacing: 20

            readonly property var presets: ({
                hyprland: [["Super + Q", "Open a terminal"], ["Super + C", "Close the window"],
                           ["Super + R", "Open the app launcher"], ["Super + E", "Open the file manager"],
                           ["Super + V", "Float or tile the window"], ["Super + 1 … 9", "Go to workspace 1 … 9"]],
                familiar: [["Super", "Open the app launcher"], ["Alt + F4", "Close the window"],
                           ["Ctrl + Alt + T", "Open a terminal"], ["Super + E", "Open the file manager"],
                           ["Super + Up", "Maximize the window"], ["Ctrl + Alt + ← / →", "Previous or next workspace"]]
            })

            WelcomeChoice {
                Layout.fillWidth: true
                title: qsTr("Keybinds")
                current: welcome.keybinds
                onChosen: value => welcome.keybinds = value
                items: [
                    { value: "hyprland", title: qsTr("Hyprland's own"),
                      description: qsTr("The keys of Hyprland's example config. Best if you follow Hyprland guides.") },
                    { value: "familiar", title: qsTr("Familiar from KDE and GNOME"),
                      description: qsTr("Close to what other desktops use, for an easier start.") }
                ]
            }

            Rectangle {
                Layout.fillWidth: true
                implicitHeight: keysGrid.implicitHeight + 24
                radius: 4
                color: welcome.palette.base
                border.color: welcome.palette.mid

                GridLayout {
                    id: keysGrid
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.margins: 12
                    columns: 2
                    columnSpacing: 32
                    rowSpacing: 8

                    Repeater {
                        model: keybindsColumn.presets[welcome.keybinds]

                        PlainLabel {
                            required property var modelData
                            required property int index
                            Layout.row: index
                            Layout.column: 0
                            Layout.preferredWidth: metrics.averageCharacterWidth * 26
                            text: modelData[0]
                            font.family: "monospace"
                        }
                    }
                    Repeater {
                        model: keybindsColumn.presets[welcome.keybinds]

                        PlainLabel {
                            required property var modelData
                            required property int index
                            Layout.row: index
                            Layout.column: 1
                            Layout.fillWidth: true
                            text: modelData[1]
                        }
                    }
                }
            }
            PlainLabel {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                opacity: 0.72
                text: qsTr("Prototype: these keys are examples. The real presets are still to be decided.")
            }
        }
    }

    Component {
        id: summaryStep

        ColumnLayout {
            spacing: 22

            Repeater {
                model: [
                    { title: qsTr("Already on this computer, kept as they are"), rows: [
                        ["Audio", "PipeWire"], ["Network", "NetworkManager"], ["Login screen", "SDDM"],
                        ["Graphics driver", "AMD (Mesa)"] ] },
                    { title: qsTr("Will be installed"), rows: [
                        ["Hyprland", "hyprland"], ["Screen sharing and file dialogs", "xdg-desktop-portal-hyprland"],
                        ["Password prompts", "hyprpolkitagent"],
                        ["Shell", welcome.shell === "caelestia" ? "Caelestia (from the AUR)" : qsTr("none")] ] },
                    { title: qsTr("Settings for the Hyprland session"), rows: [
                        ["Language", welcome.language === "pt_BR" ? "Português (Brasil)" : welcome.language],
                        ["Keyboard", welcome.valueLabel("keyboard.layout") + ", " + welcome.valueLabel("keyboard.variant")],
                        ["Monitors", qsTr("3 connected; %1 at %2").arg("DP-1").arg(welcome.valueLabel("DP-1.resolution"))],
                        ["Theme", welcome.valueLabel("theme.scheme")],
                        ["Keybinds", welcome.keybinds === "hyprland" ? qsTr("Hyprland's own") : qsTr("Familiar from KDE and GNOME")] ] }
                ]

                ColumnLayout {
                    id: group
                    required property var modelData
                    Layout.fillWidth: true
                    spacing: 6

                    PlainLabel {
                        text: group.modelData.title
                        font.bold: true
                        font.pointSize: metrics.font.pointSize * 1.15
                    }
                    Rectangle {
                        Layout.fillWidth: true
                        implicitHeight: 1
                        color: welcome.palette.mid
                    }
                    GridLayout {
                        columns: 2
                        columnSpacing: 32
                        rowSpacing: 6

                        Repeater {
                            model: group.modelData.rows

                            PlainLabel {
                                required property var modelData
                                required property int index
                                Layout.row: index
                                Layout.column: 0
                                Layout.preferredWidth: metrics.averageCharacterWidth * 34
                                opacity: 0.72
                                text: modelData[0]
                            }
                        }
                        Repeater {
                            model: group.modelData.rows

                            PlainLabel {
                                required property var modelData
                                required property int index
                                Layout.row: index
                                Layout.column: 1
                                text: modelData[1]
                            }
                        }
                    }
                }
            }

            MessageStrip {
                Layout.fillWidth: true
                type: "info"
                text: qsTr("Your other desktops and their settings are not changed. Packages that are already installed are not installed again.")
            }
        }
    }
}
