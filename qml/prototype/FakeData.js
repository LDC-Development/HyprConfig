.pragma library

// Fake targets for the UI prototype. Nothing here is read from or written to disk.
// The Caelestia side reuses the texts of the example schema in tests/data/schemas/example_shell;
// the Hyprland side is made up.

const monitors = [
    { name: "DP-2", connected: true, x: 0, y: 360, w: 1920, h: 1080, mode: "1920 × 1080 · 144 Hz" },
    { name: "DP-1", connected: true, x: 1920, y: 0, w: 2560, h: 1440, mode: "2560 × 1440 · 165 Hz" },
    { name: "HDMI-A-1", connected: true, x: 4480, y: 360, w: 1920, h: 1080, mode: "1920 × 1080 · 60 Hz" },
    { name: "eDP-1", connected: false }
]

function build(optionComponent, targetComponent, parent) {
    function makeTarget(props) {
        return targetComponent.createObject(parent, props)
    }

    function makePage(target, page) {
        page.target = target
        for (const section of page.sections) {
            section.page = page
            section.options = section.options.map(def => makeOption(target, page, section, def))
        }
        return page
    }

    function makeOption(target, page, section, def) {
        const props = {
            target: target,
            page: page,
            section: section,
            key: def.key,
            title: def.title,
            description: def.description || "",
            reviewTitle: def.reviewTitle || "",
            kind: def.kind,
            schema: def.schema || {},
            defaultValue: def.def,
            scopes: def.scopes || ["global"],
            applyMode: def.apply || "live",
            advanced: def.advanced === true,
            readOnly: def.readOnly === true,
            executes: def.kind === "command",
            containsExecutes: def.kind === "command" || def.containsExecutes === true,
            sensitive: def.sensitive === true,
            searchable: def.searchable !== false,
            saved: def.saved || {},
            whenHint: def.whenHint || ""
        }
        if (def.when)
            props.whenFn = def.when
        return optionComponent.createObject(target, props)
    }

    function collect(pages) {
        const all = []
        for (const page of pages)
            for (const section of page.sections)
                for (const o of section.options)
                    all.push(o)
        return all
    }

    // ---- Hyprland -------------------------------------------------------------------

    const hypr = makeTarget({
        key: "hyprland",
        title: "Hyprland",
        reportedVersion: "0.56.2",
        notices: [{
            type: "warning",
            text: qsTr("Hyprland is not loading HyprConfig's settings yet. Add this line to your hyprland.lua, then save again:"),
            line: "require(\"hyprconfig\")"
        }],
        monitors: monitors
    })

    const blurOn = t => t.option("decoration.blur.enabled")?.effectiveValue === true

    const hyprPages = [
        makePage(hypr, {
            key: "general", title: "General", description: "Gaps, borders and the tiling layout.",
            sections: [
                { key: "gaps", title: "Gaps", options: [
                    { key: "general.gaps_in", title: "Gaps between windows", kind: "int", def: 5,
                      schema: { min: 0, max: 50, step: 1, unit: "px" }, saved: { "": 5 } },
                    { key: "general.gaps_out", title: "Gaps at the screen edges", kind: "int", def: 20,
                      schema: { min: 0, max: 100, step: 1, unit: "px" }, saved: { "": 10 } }
                ] },
                { key: "borders", title: "Borders", options: [
                    { key: "general.border_size", title: "Border width", kind: "int", def: 1,
                      schema: { min: 0, max: 20, step: 1, unit: "px" }, saved: { "": 2 } },
                    { key: "general.col.active_border", title: "Active border color",
                      description: "Border of the window that has keyboard focus.", kind: "color",
                      def: "#33CCFFEE", schema: { alpha: true } },
                    { key: "general.col.inactive_border", title: "Inactive border color", kind: "color",
                      def: "#595959AA", schema: { alpha: true } },
                    { key: "general.resize_on_border", title: "Resize by dragging the border", kind: "bool",
                      def: false }
                ] },
                { key: "layout", title: "Layout", options: [
                    { key: "general.layout", title: "Tiling layout", kind: "enum", def: "dwindle",
                      description: "How new windows share the screen.",
                      schema: { enumValues: ["dwindle", "master"], enumLabels: ["Dwindle", "Master"] },
                      saved: { "": "dwindle" } }
                ] }
            ]
        }),
        makePage(hypr, {
            key: "decoration", title: "Decoration", description: "Rounded corners, opacity and blur.",
            sections: [
                { key: "shape", title: "Shape and opacity", options: [
                    { key: "decoration.rounding", title: "Corner rounding", kind: "int", def: 0,
                      schema: { min: 0, max: 30, step: 1, unit: "px" }, saved: { "": 10 } },
                    { key: "decoration.active_opacity", title: "Opacity of the focused window", kind: "number",
                      def: 1.0, schema: { min: 0, max: 1, step: 0.05 } },
                    { key: "decoration.inactive_opacity", title: "Opacity of other windows", kind: "number",
                      def: 1.0, schema: { min: 0, max: 1, step: 0.05 }, saved: { "": 0.9 } }
                ] },
                { key: "blur", title: "Blur", options: [
                    { key: "decoration.blur.enabled", title: "Blur behind transparent windows", kind: "bool",
                      def: true },
                    { key: "decoration.blur.size", title: "Blur size", kind: "int", def: 8,
                      schema: { min: 1, max: 20, step: 1 }, when: blurOn,
                      whenHint: "Only used while “Blur behind transparent windows” is on." },
                    { key: "decoration.blur.passes", title: "Blur passes", kind: "int", def: 1, advanced: true,
                      description: "More passes look smoother and cost more GPU time.",
                      schema: { min: 1, max: 6, step: 1 }, when: blurOn,
                      whenHint: "Only used while “Blur behind transparent windows” is on." },
                    { key: "decoration.blur.xray", title: "See through floating windows", kind: "bool",
                      def: false, advanced: true, when: blurOn,
                      whenHint: "Only used while “Blur behind transparent windows” is on." }
                ] }
            ]
        }),
        makePage(hypr, {
            key: "input", title: "Input", description: "Keyboard, mouse and touchpad.",
            sections: [
                { key: "keyboard", title: "Keyboard", options: [
                    { key: "input.kb_layout", title: "Keyboard layout", kind: "string", def: "us",
                      description: "XKB layout name, for example br or us.", saved: { "": "br" } }
                ] },
                { key: "mouse", title: "Mouse", options: [
                    { key: "input.follow_mouse", title: "Focus follows the mouse", kind: "enum", def: 1,
                      schema: { enumValues: [0, 1, 2, 3],
                                enumLabels: ["Never", "Always", "Only when clicking", "Separate from the keyboard"] } },
                    { key: "input.sensitivity", title: "Mouse speed", kind: "number", def: 0,
                      description: "Added to the speed the mouse already has.",
                      schema: { min: -1, max: 1, step: 0.05 } },
                    { key: "input.natural_scroll", title: "Natural scrolling", kind: "bool", def: false }
                ] }
            ]
        }),
        { key: "displays", title: "Displays", special: "displays", target: hypr, sections: [] }
    ]

    // The Displays page is a sketch: one set of fake options per connected monitor.
    const displays = hyprPages[3]
    displays.perMonitor = {}
    for (const m of monitors) {
        if (!m.connected)
            continue
        const section = { key: m.name, title: m.name, page: displays }
        const [w, h] = m.mode.split(" · ")[0].split(" × ")
        const hz = m.mode.split(" · ")[1].split(" ")[0]
        const defs = [
            { key: "monitor." + m.name + ".enabled", title: "Use this monitor", kind: "bool", def: true,
              reviewTitle: m.name + ": use this monitor", searchable: false },
            { key: "monitor." + m.name + ".resolution", title: "Resolution", kind: "enum",
              def: w + "x" + h, reviewTitle: m.name + ": resolution", searchable: false,
              schema: { enumValues: [w + "x" + h, "1920x1080", "1600x900", "1280x720"]
                                      .filter((v, i, a) => a.indexOf(v) === i),
                        enumLabels: [w + " × " + h, "1920 × 1080", "1600 × 900", "1280 × 720"]
                                      .filter((v, i, a) => a.indexOf(v) === i) } },
            { key: "monitor." + m.name + ".refresh", title: "Refresh rate", kind: "enum", def: hz,
              reviewTitle: m.name + ": refresh rate", searchable: false,
              schema: { enumValues: [hz, "120", "60"].filter((v, i, a) => a.indexOf(v) === i),
                        enumLabels: [hz + " Hz", "120 Hz", "60 Hz"].filter((v, i, a) => a.indexOf(v) === i) } },
            { key: "monitor." + m.name + ".scale", title: "Scale", kind: "number", def: 1,
              reviewTitle: m.name + ": scale", searchable: false,
              schema: { min: 0.5, max: 3, step: 0.25 } },
            { key: "monitor." + m.name + ".transform", title: "Rotation", kind: "enum", def: 0,
              reviewTitle: m.name + ": rotation", searchable: false,
              schema: { enumValues: [0, 1, 2, 3], enumLabels: ["Normal", "90°", "180°", "270°"] } },
            { key: "monitor." + m.name + ".position", title: "Position", kind: "group",
              description: "Top-left corner, in pixels. Dragging the monitor in the picture will set this too.",
              reviewTitle: m.name + ": position", searchable: false, def: { x: m.x, y: m.y },
              schema: { fields: [ { name: "x", title: "X", kind: "int", min: -20000, max: 20000, unit: "px" },
                                  { name: "y", title: "Y", kind: "int", min: -20000, max: 20000, unit: "px" } ] } }
        ]
        section.options = defs.map(def => makeOption(hypr, displays, section, def))
        displays.perMonitor[m.name] = section
    }

    hypr.pages = hyprPages
    const hyprOptions = collect(hyprPages.slice(0, 3))
    for (const name in displays.perMonitor)
        for (const o of displays.perMonitor[name].options)
            hyprOptions.push(o)
    hypr.options = hyprOptions

    // ---- Caelestia (texts from the example schema) -------------------------------

    const cael = makeTarget({
        key: "caelestia",
        title: "Caelestia",
        reportedVersion: "2.7.0",
        testedVersions: "2.6.x",
        untested: true,
        monitors: monitors
    })

    const panelOn = t => t.option("panel.enabled")?.effectiveValue === true
    const both = ["global", "monitor"]

    const caelPages = [
        makePage(cael, {
            key: "panel", title: "Panel", description: "The bar at the edge of the screen.",
            sections: [
                { key: "layout", title: "Layout", options: [
                    { key: "panel.enabled", title: "Show the panel", kind: "bool", def: true, scopes: both,
                      saved: { "": true } },
                    { key: "panel.position", title: "Position", description: "Screen edge the panel is attached to.",
                      kind: "enum", def: "top", scopes: both, apply: "restart",
                      schema: { enumValues: ["top", "bottom", "left", "right"],
                                enumLabels: ["Top", "Bottom", "Left", "Right"] },
                      saved: { "": "top", "DP-1": "bottom" }, when: panelOn,
                      whenHint: "Only used while “Show the panel” is on." },
                    { key: "panel.height", title: "Height", description: "Height of a panel at the top or bottom of the screen.",
                      kind: "int", def: 32, scopes: both, schema: { min: 16, max: 96, step: 2, unit: "px" },
                      saved: { "": 32, "eDP-1": 28 },
                      when: t => panelOn(t) && ["top", "bottom"].indexOf(t.option("panel.position")?.effectiveValue) >= 0,
                      whenHint: "Only used for a panel at the top or bottom." },
                    { key: "panel.margins", title: "Margins", description: "Space between the panel and the edges of the screen.",
                      kind: "group", scopes: both, def: { top: 4, right: 8, bottom: 0, left: 8 },
                      schema: { fields: [
                          { name: "top", title: "Top", kind: "int", min: 0, max: 64, unit: "px" },
                          { name: "right", title: "Right", kind: "int", min: 0, max: 64, unit: "px" },
                          { name: "bottom", title: "Bottom", kind: "int", min: 0, max: 64, unit: "px" },
                          { name: "left", title: "Left", kind: "int", min: 0, max: 64, unit: "px" } ] } },
                    { key: "panel.visibility", title: "Visibility", kind: "enum", def: "always",
                      schema: { enumValues: ["always", "autohide", "hide_on_fullscreen"],
                                enumLabels: ["Always visible", "Hide automatically", "Hide on full-screen windows"] },
                      when: panelOn, whenHint: "Only used while “Show the panel” is on." }
                ] },
                { key: "content", title: "Content", description: "What the panel shows, from start to end.", options: [
                    { key: "panel.entries", title: "Entries",
                      description: "Items shown in the panel, in order. A spacer can appear more than once.",
                      kind: "groupList",
                      def: [ { id: "workspaces", enabled: true }, { id: "spacer", enabled: true },
                             { id: "clock", enabled: true }, { id: "spacer", enabled: true },
                             { id: "tray", enabled: true } ],
                      schema: { itemKey: "id", ordered: true, itemFields: [
                          { name: "id", title: "Item", kind: "string" },
                          { name: "enabled", title: "Shown", kind: "bool" } ] } },
                    { key: "panel.hidden_items", title: "Hidden tray items", description: "Tray items the panel never shows.",
                      kind: "stringList", def: [], saved: { "": ["nm-applet", "blueman"] },
                      schema: { ordered: false } }
                ] },
                { key: "look", title: "Look", options: [
                    { key: "panel.accent", title: "Accent color", kind: "color", def: "#3366FFFF",
                      schema: { alpha: false } },
                    { key: "panel.inactive_border", title: "Border on other monitors",
                      description: "Color used on monitors that do not have keyboard focus.",
                      kind: "color", def: "#595959AA", schema: { alpha: true }, advanced: true }
                ] }
            ]
        }),
        makePage(cael, {
            key: "appearance", title: "Appearance",
            sections: [
                { key: "text", title: "Text", options: [
                    { key: "appearance.font_family", title: "Font", kind: "font", def: "Sans" },
                    { key: "appearance.font_size", title: "Font size", kind: "number", def: 10.5,
                      schema: { min: 6, max: 72, step: 0.5, unit: "pt" } },
                    { key: "appearance.scale", title: "Scale", description: "Size of the whole shell compared to its normal size.",
                      kind: "number", def: 1.0, apply: "reload", schema: { min: 0.25, max: 4, step: 0.25 } }
                ] },
                { key: "effects", title: "Effects", options: [
                    { key: "appearance.transparency", title: "Transparency",
                      description: "How much of what is behind the shell shows through. Fully transparent is not allowed.",
                      kind: "int", def: 0, schema: { min: 0, max: 95, step: 5, unit: "percent" },
                      saved: { "": 15 } },
                    { key: "appearance.blur", title: "Blur what is behind", kind: "bool", def: true,
                      when: t => t.option("appearance.transparency")?.effectiveValue !== 0,
                      whenHint: "Only used while Transparency is above 0 %." },
                    { key: "appearance.animation_duration", title: "Animation length", kind: "int", def: 250,
                      schema: { min: 0, max: 2000, step: 50, unit: "ms" } }
                ] },
                { key: "wallpaper", title: "Wallpaper", options: [
                    { key: "wallpaper.directory", title: "Wallpaper folder",
                      description: "Folder the shell picks wallpapers from. When unset, the shell uses the user's pictures folder.",
                      kind: "path", def: "~/Pictures/Wallpapers" },
                    { key: "wallpaper.fill_mode", title: "Fill mode", kind: "enum", def: "Fill", scopes: both,
                      schema: { enumValues: ["Fill", "Fit", "Stretch", "Center"],
                                enumLabels: ["Fill the screen", "Fit inside", "Stretch", "Center"] },
                      saved: { "": "Fill" } }
                ] }
            ]
        }),
        makePage(cael, {
            key: "behavior", title: "Behavior",
            sections: [
                { key: "pointer", title: "Pointer", options: [
                    { key: "pointer.focus_mode", title: "Popup focus", kind: "enum", def: 1,
                      schema: { enumValues: [0, 1, 2], enumLabels: ["Disabled", "Follow pointer", "Click to focus"] } },
                    { key: "pointer.follow_delay", title: "Follow delay",
                      description: "Time to wait before a popup under the pointer takes focus.",
                      kind: "int", def: 0, schema: { min: 0, max: 1000, step: 10, unit: "ms" },
                      when: t => t.option("pointer.focus_mode")?.effectiveValue === 1,
                      whenHint: "Only used while Popup focus is “Follow pointer”." }
                ] },
                { key: "workspaces", title: "Workspaces", description: "These options are set per monitor.", options: [
                    { key: "workspaces.first", title: "First workspace",
                      description: "Workspace the panel shows first on this monitor.",
                      kind: "string", def: "1", scopes: ["monitor"],
                      saved: { "DP-1": "1", "DP-2": "4", "HDMI-A-1": "7" } }
                ] },
                { key: "osd", title: "On-screen display", options: [
                    { key: "osd.enabled", title: "Show on-screen display",
                      description: "Popups for volume and brightness changes.", kind: "bool", def: true },
                    { key: "osd.monitor", title: "Monitor",
                      description: "Monitor that shows the popups. When unset, the shell uses the focused monitor.",
                      kind: "enum", def: "DP-1",
                      schema: { enumValues: ["DP-1", "DP-2", "HDMI-A-1", "eDP-1"],
                                enumLabels: ["DP-1", "DP-2", "HDMI-A-1", "eDP-1 (not connected)"] },
                      when: t => t.option("osd.enabled")?.effectiveValue === true,
                      whenHint: "Only used while the on-screen display is on." },
                    { key: "osd.timeout", title: "Hide after", kind: "int", def: 2,
                      schema: { min: 1, max: 30, step: 1, unit: "s" },
                      when: t => t.option("osd.enabled")?.effectiveValue === true,
                      whenHint: "Only used while the on-screen display is on." }
                ] },
                { key: "notifications", title: "Notifications", options: [
                    { key: "notifications.do_not_disturb", title: "Do not disturb", kind: "bool", def: false },
                    { key: "notifications.sound", title: "Play a sound", kind: "bool", def: true },
                    { key: "notifications.sound_volume", title: "Sound volume", kind: "int", def: 60,
                      schema: { min: 0, max: 100, step: 5, unit: "percent" },
                      when: t => t.option("notifications.sound")?.effectiveValue === true,
                      whenHint: "Only used while “Play a sound” is on." },
                    { key: "notifications.battery_warning", title: "Low battery message", kind: "string",
                      def: "Battery low. Plug in the charger <b>now</b>." }
                ] }
            ]
        }),
        makePage(cael, {
            key: "system", title: "System",
            sections: [
                { key: "idle", title: "Idle", options: [
                    { key: "idle.timeout", title: "Idle after",
                      description: "Time without input before the session counts as idle.",
                      kind: "int", def: 300000, schema: { min: 1000, max: 86400000, step: 1000, unit: "ms" } },
                    { key: "idle.steps", title: "Idle steps",
                      description: "Steps that run one after another while the session stays idle.",
                      kind: "groupList", containsExecutes: true,
                      def: [ { name: "dim", seconds: 120, enabled: true, action: "example-dim" },
                             { name: "lock", seconds: 300, enabled: true, action: ["example-lock", "--now"] } ],
                      schema: { itemKey: "name", ordered: true, itemFields: [
                          { name: "name", title: "Name", kind: "string" },
                          { name: "seconds", title: "After", kind: "int", min: 1, max: 86400, unit: "s" },
                          { name: "enabled", title: "Enabled", kind: "bool" },
                          { name: "action", title: "Command", kind: "command" } ] } },
                    { key: "idle.lock_command", title: "Lock command", description: "Program the shell runs to lock the screen.",
                      kind: "command", def: ["example-lock"], saved: { "": ["hyprlock"] } },
                    { key: "idle.before_sleep_command", title: "Before sleep command",
                      description: "Command line the shell runs right before the computer goes to sleep.",
                      kind: "command", def: "example-before-sleep", saved: { "": "loginctl lock-session" } }
                ] },
                { key: "weather", title: "Weather", options: [
                    { key: "weather.location", title: "Location", description: "City used for the forecast.",
                      kind: "string", def: "", sensitive: true, saved: { "": "Lisbon" } },
                    { key: "weather.refresh_interval", title: "Refresh every", kind: "int", def: 30,
                      schema: { min: 5, max: 1440, step: 1, unit: "min" } },
                    { key: "weather.token", title: "Weather service token", kind: "string", def: "",
                      sensitive: true, advanced: true }
                ] },
                { key: "about", title: "", options: [
                    { key: "general.config_version", title: "Config file version",
                      description: "Written by the shell itself. Shown for information only.",
                      kind: "int", def: 1, readOnly: true, schema: { min: 1, max: 1000, step: 1 }, saved: { "": 3 } }
                ] }
            ]
        })
    ]

    cael.pages = caelPages
    cael.options = collect(caelPages)

    return [hypr, cael]
}
