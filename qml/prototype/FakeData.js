.pragma library

// Fake targets for the UI prototype. Nothing here is read from or written to disk.
// The Caelestia side reuses the texts of the example schema in tests/data/schemas/example_shell;
// the Hyprland side is made up. Schema nodes are shaped like the bridge's ValueSchema.

const monitors = [
    { name: "DP-2", connected: true, x: 0, y: 360, w: 1920, h: 1080, mode: "1920 × 1080 · 144 Hz" },
    { name: "DP-1", connected: true, x: 1920, y: 0, w: 2560, h: 1440, mode: "2560 × 1440 · 165 Hz" },
    { name: "HDMI-A-1", connected: true, x: 4480, y: 360, w: 1920, h: 1080, mode: "1920 × 1080 · 60 Hz" },
    { name: "eDP-1", connected: false }
]

// Short ways to write schema nodes.
const S = {
    bool: extra => Object.assign({ kind: "Boolean" }, extra),
    int: (minimum, maximum, step, unit, extra) =>
        Object.assign({ kind: "Integer", minimum: minimum, maximum: maximum, step: step, unit: unit }, extra),
    num: (minimum, maximum, step, unit, extra) =>
        Object.assign({ kind: "Number", minimum: minimum, maximum: maximum, step: step, unit: unit }, extra),
    choice: (values, labels, extra) =>
        Object.assign({ kind: typeof values[0] === "number" ? "Integer" : "String",
                        enumValues: values, enumLabels: labels }, extra),
    color: alpha => ({ kind: "String", format: "Color", alpha: alpha }),
    text: extra => Object.assign({ kind: "String", maxLength: 4096 }, extra),
    path: () => ({ kind: "String", format: "Path", maxLength: 4096 }),
    font: () => ({ kind: "String", format: "FontFamily", maxLength: 256 }),
    commandText: () => ({ kind: "String", executes: true, containsExecutes: true }),
    commandList: () => ({ kind: "List", executes: true, containsExecutes: true,
                          items: { kind: "String", executes: true, containsExecutes: true } }),
    group: fields => ({ kind: "Group", fields: fields }),
    list: (items, extra) => Object.assign({ kind: "List", items: items }, extra),
    field: (name, title, node, extra) => Object.assign({ name: name, title: title }, node, extra)
}

// containsExecutes on every node above a command field (ui-bridge.md §7).
function markCommands(node) {
    if (!node)
        return false
    let inside = node.executes === true
    if (node.items)
        inside = markCommands(node.items) || inside
    for (const f of node.fields || [])
        inside = markCommands(f) || inside
    node.containsExecutes = inside
    return inside
}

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
        markCommands(def.schema)
        const props = {
            target: target,
            page: page,
            section: section,
            key: def.key,
            title: def.title,
            description: def.description || "",
            reviewTitle: def.reviewTitle || "",
            schema: def.schema,
            defaultValue: def.def,
            defaultFromTarget: def.fromTarget === true,
            scopes: def.scopes || ["global"],
            applyMode: def.apply || "Live",
            advanced: def.advanced === true,
            sensitive: def.sensitive === true,
            searchable: def.searchable !== false,
            saved: def.saved || {},
            whenKeys: def.whenKeys || [],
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
        detectedVersion: "0.56.2",
        schemaMin: "0.56.0",
        notices: [{ code: "OwnFileNotLoaded", path: [], optionId: "",
                    message: qsTr("Hyprland is not loading HyprConfig's settings yet. Add this line to your hyprland.lua, then save again.") }],
        monitors: monitors
    })

    const blurOn = t => t.option("decoration.blur.enabled")?.effectiveValue === true
    const blurKeys = ["decoration.blur.enabled"]

    const hyprPages = [
        makePage(hypr, {
            key: "general", title: "General", description: "Gaps, borders and the tiling layout.",
            sections: [
                { key: "gaps", title: "Gaps", options: [
                    { key: "general.gaps_in", title: "Gaps between windows", def: 5,
                      schema: S.int(0, 50, 1, "Px"), saved: { "": 5 } },
                    { key: "general.gaps_out", title: "Gaps at the screen edges", def: 20,
                      schema: S.int(0, 100, 1, "Px"), saved: { "": 10 } }
                ] },
                { key: "borders", title: "Borders", options: [
                    { key: "general.border_size", title: "Border width", def: 1,
                      schema: S.int(0, 20, 1, "Px"), saved: { "": 2 } },
                    { key: "general.col.active_border", title: "Active border color",
                      description: "Border of the window that has keyboard focus.",
                      def: "#33CCFFEE", schema: S.color(true) },
                    { key: "general.col.inactive_border", title: "Inactive border color",
                      def: "#595959AA", schema: S.color(true) },
                    { key: "general.resize_on_border", title: "Resize by dragging the border",
                      def: false, schema: S.bool() }
                ] },
                { key: "layout", title: "Layout", options: [
                    { key: "general.layout", title: "Tiling layout", def: "dwindle",
                      description: "How new windows share the screen.",
                      schema: S.choice(["dwindle", "master"], ["Dwindle", "Master"]), saved: { "": "dwindle" } }
                ] }
            ]
        }),
        makePage(hypr, {
            key: "decoration", title: "Decoration", description: "Rounded corners, opacity and blur.",
            sections: [
                { key: "shape", title: "Shape and opacity", options: [
                    { key: "decoration.rounding", title: "Corner rounding", def: 0,
                      schema: S.int(0, 30, 1, "Px"), saved: { "": 10 } },
                    { key: "decoration.active_opacity", title: "Opacity of the focused window", def: 1.0,
                      schema: S.num(0, 1, 0.05) },
                    { key: "decoration.inactive_opacity", title: "Opacity of other windows", def: 1.0,
                      schema: S.num(0, 1, 0.05), saved: { "": 0.9 } }
                ] },
                { key: "blur", title: "Blur", options: [
                    { key: "decoration.blur.enabled", title: "Blur behind transparent windows", def: true,
                      schema: S.bool() },
                    { key: "decoration.blur.size", title: "Blur size", def: 8, schema: S.int(1, 20, 1),
                      when: blurOn, whenKeys: blurKeys },
                    { key: "decoration.blur.passes", title: "Blur passes", def: 1, advanced: true,
                      description: "More passes look smoother and cost more GPU time.",
                      schema: S.int(1, 6, 1), when: blurOn, whenKeys: blurKeys },
                    { key: "decoration.blur.xray", title: "See through floating windows", def: false,
                      advanced: true, schema: S.bool(), when: blurOn, whenKeys: blurKeys }
                ] }
            ]
        }),
        makePage(hypr, {
            key: "input", title: "Input", description: "Keyboard, mouse and touchpad.",
            sections: [
                { key: "keyboard", title: "Keyboard", options: [
                    { key: "input.kb_layout", title: "Keyboard layout", def: "us",
                      description: "XKB layout name, for example br or us.",
                      schema: S.text({ format: "Identifier", maxLength: 64 }), saved: { "": "br" } }
                ] },
                { key: "mouse", title: "Mouse", options: [
                    { key: "input.follow_mouse", title: "Focus follows the mouse", def: 1,
                      schema: S.choice([0, 1, 2, 3],
                                       ["Never", "Always", "Only when clicking", "Separate from the keyboard"]) },
                    { key: "input.sensitivity", title: "Mouse speed", def: 0,
                      description: "Added to the speed the mouse already has.", schema: S.num(-1, 1, 0.05) },
                    { key: "input.natural_scroll", title: "Natural scrolling", def: false, schema: S.bool() }
                ] }
            ]
        }),
        { key: "displays", title: "Displays", special: "displays", target: hypr, sections: [] }
    ]

    // The Displays page is a sketch, after Phase 1: one set of fake options per connected monitor.
    const displays = hyprPages[3]
    displays.perMonitor = {}
    for (const m of monitors) {
        if (!m.connected)
            continue
        const section = { key: m.name, title: m.name, page: displays }
        const [w, h] = m.mode.split(" · ")[0].split(" × ")
        const hz = m.mode.split(" · ")[1].split(" ")[0]
        const unique = (v, i, a) => a.indexOf(v) === i
        const defs = [
            { key: "monitor." + m.name + ".enabled", title: "Use this monitor", def: true, schema: S.bool(),
              reviewTitle: m.name + ": use this monitor", searchable: false },
            { key: "monitor." + m.name + ".resolution", title: "Resolution", def: w + "x" + h,
              reviewTitle: m.name + ": resolution", searchable: false,
              schema: S.choice([w + "x" + h, "1920x1080", "1600x900", "1280x720"].filter(unique),
                               [w + " × " + h, "1920 × 1080", "1600 × 900", "1280 × 720"].filter(unique)) },
            { key: "monitor." + m.name + ".refresh", title: "Refresh rate", def: hz,
              reviewTitle: m.name + ": refresh rate", searchable: false,
              schema: S.choice([hz, "120", "60"].filter(unique), [hz + " Hz", "120 Hz", "60 Hz"].filter(unique)) },
            { key: "monitor." + m.name + ".scale", title: "Scale", def: 1, schema: S.num(0.5, 3, 0.25),
              reviewTitle: m.name + ": scale", searchable: false },
            { key: "monitor." + m.name + ".transform", title: "Rotation", def: 0,
              reviewTitle: m.name + ": rotation", searchable: false,
              schema: S.choice([0, 1, 2, 3], ["Normal", "90°", "180°", "270°"]) },
            { key: "monitor." + m.name + ".position", title: "Position",
              description: "Top-left corner, in pixels. Dragging the monitor in the picture will set this too.",
              reviewTitle: m.name + ": position", searchable: false, def: { x: m.x, y: m.y },
              schema: S.group([S.field("x", "X", S.int(-20000, 20000, 1, "Px")),
                               S.field("y", "Y", S.int(-20000, 20000, 1, "Px"))]) }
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
        detectedVersion: "2.7.0",
        versionState: "VersionUntested",
        schemaMin: "2.6.0",
        schemaMax: "2.6.4",
        monitors: monitors
    })

    const panelOn = t => t.option("panel.enabled")?.effectiveValue === true
    const both = ["global", "monitor"]

    const caelPages = [
        makePage(cael, {
            key: "panel", title: "Panel", description: "The bar at the edge of the screen.",
            sections: [
                { key: "layout", title: "Layout", options: [
                    { key: "panel.enabled", title: "Show the panel", def: true, scopes: both, schema: S.bool(),
                      saved: { "": true } },
                    { key: "panel.position", title: "Position", description: "Screen edge the panel is attached to.",
                      def: "top", scopes: both, apply: "Restart",
                      schema: S.choice(["top", "bottom", "left", "right"], ["Top", "Bottom", "Left", "Right"]),
                      saved: { "": "top", "DP-1": "bottom" }, when: panelOn, whenKeys: ["panel.enabled"] },
                    { key: "panel.height", title: "Height", description: "Height of a panel at the top or bottom of the screen.",
                      def: 32, scopes: both, schema: S.int(16, 96, 2, "Px"), saved: { "": 32, "eDP-1": 28 },
                      when: t => panelOn(t) && ["top", "bottom"].indexOf(t.option("panel.position")?.effectiveValue) >= 0,
                      whenKeys: ["panel.enabled", "panel.position"],
                      whenHint: "Only used for a panel at the top or bottom." },
                    { key: "panel.margins", title: "Margins", description: "Space between the panel and the edges of the screen.",
                      scopes: both, def: { top: 4, right: 8, bottom: 0, left: 8 },
                      schema: S.group([S.field("top", "Top", S.int(0, 64, 1, "Px")),
                                       S.field("right", "Right", S.int(0, 64, 1, "Px")),
                                       S.field("bottom", "Bottom", S.int(0, 64, 1, "Px")),
                                       S.field("left", "Left", S.int(0, 64, 1, "Px"))]) },
                    { key: "panel.visibility", title: "Visibility", def: "always",
                      schema: S.choice(["always", "autohide", "hide_on_fullscreen"],
                                       ["Always visible", "Hide automatically", "Hide on full-screen windows"]),
                      when: panelOn, whenKeys: ["panel.enabled"] }
                ] },
                { key: "content", title: "Content", description: "What the panel shows, from start to end.", options: [
                    { key: "panel.entries", title: "Entries",
                      description: "Items shown in the panel, in order. A spacer can appear more than once.",
                      def: [ { id: "workspaces", enabled: true }, { id: "spacer", enabled: true },
                             { id: "clock", enabled: true }, { id: "spacer", enabled: true },
                             { id: "tray", enabled: true } ],
                      schema: S.list(S.group([
                          S.field("id", "Item", S.choice(["workspaces", "window_title", "clock", "tray", "battery", "spacer"],
                                                         ["Workspaces", "Window title", "Clock", "System tray", "Battery", "Spacer"]),
                                  { required: true, defaultValue: "spacer" }),
                          S.field("enabled", "Enabled", S.bool(), { defaultValue: true })]),
                          { itemKey: "id", ordered: true }) },
                    { key: "panel.hidden_items", title: "Hidden tray items", description: "Tray items the panel never shows.",
                      def: [], saved: { "": ["nm-applet", "blueman"] },
                      schema: S.list(S.text({ format: "Identifier", maxLength: 64, title: "Item name" }),
                                     { uniqueItems: true }) }
                ] },
                { key: "look", title: "Look", options: [
                    { key: "panel.accent", title: "Accent color", def: "#3366FFFF", schema: S.color(false) },
                    { key: "panel.inactive_border", title: "Border on other monitors",
                      description: "Color used on monitors that do not have keyboard focus.",
                      def: "#595959AA", schema: S.color(true), advanced: true }
                ] }
            ]
        }),
        makePage(cael, {
            key: "appearance", title: "Appearance",
            sections: [
                { key: "text", title: "Text", options: [
                    { key: "appearance.font_family", title: "Font", def: "Sans", schema: S.font() },
                    { key: "appearance.font_size", title: "Font size", def: 10.5, schema: S.num(6, 72, 0.5, "Pt") },
                    { key: "appearance.scale", title: "Scale", description: "Size of the whole shell compared to its normal size.",
                      def: 1.0, apply: "Reload", schema: S.num(0.25, 4, 0.25) }
                ] },
                { key: "effects", title: "Effects", options: [
                    { key: "appearance.transparency", title: "Transparency",
                      description: "How much of what is behind the shell shows through. Fully transparent is not allowed.",
                      def: 0, schema: S.int(0, 95, 5, "Percent"), saved: { "": 15 } },
                    { key: "appearance.blur", title: "Blur what is behind", def: true, schema: S.bool(),
                      when: t => t.option("appearance.transparency")?.effectiveValue !== 0,
                      whenKeys: ["appearance.transparency"], whenHint: "Only used while Transparency is above 0 %." },
                    { key: "appearance.animation_duration", title: "Animation length", def: 250,
                      schema: S.int(0, 2000, 50, "Ms") }
                ] },
                { key: "wallpaper", title: "Wallpaper", options: [
                    { key: "wallpaper.directory", title: "Wallpaper folder",
                      description: "Folder the shell picks wallpapers from. When unset, the shell uses the user's pictures folder.",
                      def: "~/Pictures/Wallpapers", fromTarget: true, schema: S.path() },
                    { key: "wallpaper.fill_mode", title: "Fill mode", def: "Fill", scopes: both,
                      schema: S.choice(["Fill", "Fit", "Stretch", "Center"],
                                       ["Fill the screen", "Fit inside", "Stretch", "Center"]),
                      saved: { "": "Fill" } }
                ] }
            ]
        }),
        makePage(cael, {
            key: "behavior", title: "Behavior",
            sections: [
                { key: "pointer", title: "Pointer", options: [
                    { key: "pointer.focus_mode", title: "Popup focus", def: 1,
                      schema: S.choice([0, 1, 2], ["Disabled", "Follow pointer", "Click to focus"]) },
                    { key: "pointer.follow_delay", title: "Follow delay",
                      description: "Time to wait before a popup under the pointer takes focus.",
                      def: 0, schema: S.int(0, 1000, 10, "Ms"),
                      when: t => t.option("pointer.focus_mode")?.effectiveValue === 1,
                      whenKeys: ["pointer.focus_mode"], whenHint: "Only used while Popup focus is “Follow pointer”." }
                ] },
                { key: "workspaces", title: "Workspaces", description: "These options are set per monitor.", options: [
                    { key: "workspaces.first", title: "First workspace",
                      description: "Workspace the panel shows first on this monitor.",
                      def: "1", scopes: ["monitor"], schema: S.text({ format: "Workspace", maxLength: 64 }),
                      saved: { "DP-1": "1", "DP-2": "4", "HDMI-A-1": "7" } }
                ] },
                { key: "osd", title: "On-screen display", options: [
                    { key: "osd.enabled", title: "Show on-screen display",
                      description: "Popups for volume and brightness changes.", def: true, schema: S.bool() },
                    { key: "osd.monitor", title: "Monitor",
                      description: "Monitor that shows the popups. When unset, the shell uses the focused monitor.",
                      def: "DP-1", fromTarget: true,
                      schema: S.choice(["DP-1", "DP-2", "HDMI-A-1", "eDP-1"],
                                       ["DP-1", "DP-2", "HDMI-A-1", "eDP-1 (not connected)"], { format: "MonitorName" }),
                      when: t => t.option("osd.enabled")?.effectiveValue === true, whenKeys: ["osd.enabled"] },
                    { key: "osd.timeout", title: "Hide after", def: 2, schema: S.int(1, 30, 1, "S"),
                      when: t => t.option("osd.enabled")?.effectiveValue === true, whenKeys: ["osd.enabled"] }
                ] },
                { key: "notifications", title: "Notifications", options: [
                    { key: "notifications.do_not_disturb", title: "Do not disturb", def: false, schema: S.bool() },
                    { key: "notifications.sound", title: "Play a sound", def: true, schema: S.bool() },
                    { key: "notifications.sound_volume", title: "Sound volume", def: 60,
                      schema: S.int(0, 100, 5, "Percent"),
                      when: t => t.option("notifications.sound")?.effectiveValue === true,
                      whenKeys: ["notifications.sound"] },
                    { key: "notifications.battery_warning", title: "Low battery message",
                      def: "Battery low. Plug in the charger <b>now</b>.", schema: S.text() }
                ] }
            ]
        }),
        makePage(cael, {
            key: "system", title: "System",
            sections: [
                { key: "idle", title: "Idle", options: [
                    { key: "idle.timeout", title: "Idle after",
                      description: "Time without input before the session counts as idle.",
                      def: 300000, schema: S.int(1000, 86400000, 1000, "Ms") },
                    { key: "idle.steps", title: "Idle steps",
                      description: "Steps that run one after another while the session stays idle.",
                      def: [ { name: "dim", seconds: 120, enabled: true, action: "example-dim" },
                             { name: "lock", seconds: 300, enabled: true, action: ["example-lock", "--now"] } ],
                      schema: S.list(S.group([
                          S.field("name", "Name", S.text({ format: "Identifier", maxLength: 32 }), { required: true }),
                          S.field("seconds", "After", S.int(1, 86400, 1, "S"), { required: true }),
                          S.field("enabled", "Enabled", S.bool(), { defaultValue: true }),
                          S.field("action", "Command", { kind: "AnyType", anyTypes: ["string", "array-of-string"],
                                                         executes: true })]),
                          { itemKey: "name", ordered: true }) },
                    { key: "idle.lock_command", title: "Lock command", description: "Program the shell runs to lock the screen.",
                      def: ["example-lock"], schema: S.commandList(), saved: { "": ["hyprlock"] } },
                    { key: "idle.before_sleep_command", title: "Before sleep command",
                      description: "Command line the shell runs right before the computer goes to sleep.",
                      def: "example-before-sleep", schema: S.commandText(), saved: { "": "loginctl lock-session" } }
                ] },
                { key: "weather", title: "Weather", options: [
                    { key: "weather.location", title: "Location", description: "City used for the forecast.",
                      def: "", sensitive: true, schema: S.text({ maxLength: 128 }), saved: { "": "Lisbon" } },
                    { key: "weather.refresh_interval", title: "Refresh every", def: 30, schema: S.int(5, 1440, 1, "Min") },
                    { key: "weather.token", title: "Weather service token", def: "", sensitive: true, advanced: true,
                      schema: S.text({ maxLength: 256 }) }
                ] },
                { key: "about", title: "", options: [
                    { key: "general.config_version", title: "Config file version",
                      description: "Written by the shell itself. Shown for information only.",
                      def: 1, schema: S.int(1, 1000, 1, undefined, { readOnly: true }), saved: { "": 3 } }
                ] }
            ]
        })
    ]

    cael.pages = caelPages
    cael.options = collect(caelPages)

    return [hypr, cael]
}
