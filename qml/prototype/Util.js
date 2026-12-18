.pragma library

// Small helpers for the UI prototype. Not part of the app.

function same(a, b) {
    return JSON.stringify(a) === JSON.stringify(b)
}

function copy(v) {
    return v === undefined ? undefined : JSON.parse(JSON.stringify(v))
}

const unitLabels = {
    px: "px", pt: "pt", ms: "ms", s: "s", min: "min",
    percent: "%", degrees: "°", hz: "Hz"
}

function unitLabel(unit) {
    return unitLabels[unit] || ""
}

function decimalsFor(step) {
    if (step === undefined || Math.floor(step) === step)
        return 0
    const text = String(step)
    const dot = text.indexOf(".")
    return dot < 0 ? 0 : text.length - dot - 1
}

// HyprConfig colors are #RRGGBBAA. QML color strings put the alpha first (#AARRGGBB).
function toQmlColor(value) {
    if (typeof value !== "string" || value.length < 7)
        return "#00000000"
    const rgb = value.substr(1, 6)
    const alpha = value.length >= 9 ? value.substr(7, 2) : "FF"
    return "#" + alpha + rgb
}

function hex2(fraction) {
    const n = Math.max(0, Math.min(255, Math.round(fraction * 255)))
    return (n < 16 ? "0" : "") + n.toString(16).toUpperCase()
}

function fromQmlColor(c, alpha) {
    return "#" + hex2(c.r) + hex2(c.g) + hex2(c.b) + (alpha ? hex2(c.a) : "FF")
}

// Shows a color as the user would type it: #RRGGBB, or #RRGGBBAA when it has alpha.
function colorText(value, alpha) {
    if (typeof value !== "string")
        return ""
    const up = value.toUpperCase()
    return alpha ? up : up.substr(0, 7)
}

function fold(text) {
    let s = String(text).toLowerCase()
    try {
        s = s.normalize("NFD").replace(/[̀-ͯ]/g, "")
    } catch (e) {
        // normalize() is missing: search without accent folding.
    }
    return s
}

function formatNumber(option, v) {
    const decimals = decimalsFor(option.schema.step)
    const text = Number(v).toLocaleString(Qt.locale(), "f", decimals)
    const unit = unitLabel(option.schema.unit)
    return unit ? text + " " + unit : text
}

function commandText(v) {
    if (v === undefined || v === null)
        return ""
    if (typeof v === "string")
        return v
    if (v.length !== undefined)
        return Array.prototype.join.call(v, " ")
    return String(v)
}

// A value as plain text, for "Before: …" and the review page.
function formatValue(option, v) {
    if (v === undefined)
        return qsTr("not set")
    switch (option.kind) {
    case "bool":
        return v ? qsTr("On") : qsTr("Off")
    case "int":
    case "number":
        return formatNumber(option, v)
    case "enum": {
        const i = option.schema.enumValues.indexOf(v)
        return i >= 0 ? option.schema.enumLabels[i] : String(v)
    }
    case "color":
        return colorText(v, option.schema.alpha)
    case "group":
        return option.schema.fields.map(f => f.title + " " + v[f.name]).join(", ")
    case "stringList":
    case "groupList":
        return v.length === 1 ? qsTr("1 item") : qsTr("%1 items").arg(v.length)
    case "command":
        return commandText(v)
    default:
        return option.sensitive ? "••••••" : "“" + v + "”"
    }
}
