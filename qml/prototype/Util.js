.pragma library

// Helpers for the UI prototype. Not part of the app.
//
// Schema nodes here are plain objects shaped like the bridge's ValueSchema (ui-bridge.md §7):
// kind, format, enumValues, enumLabels, minimum, maximum, step, unit, alpha, minLength,
// maxLength, items, fields, itemKey, ordered, readOnly, executes, containsExecutes.
// The bridge has some of these helpers as methods (enumIndexOf, newValue) or on Core (valueAt).

function same(a, b) {
    return JSON.stringify(a) === JSON.stringify(b)
}

function copy(v) {
    return v === undefined ? undefined : JSON.parse(JSON.stringify(v))
}

// ---- Schema ----------------------------------------------------------------------

// The one place that picks a control for a schema node.
function controlKind(schema) {
    if (!schema)
        return "text"
    if (schema.executes)
        return "command"
    const hasEnum = schema.enumValues !== undefined && schema.enumValues.length > 0
    switch (schema.kind) {
    case "Boolean":
        return "switch"
    case "Integer":
    case "Number":
        return hasEnum ? "choice" : "number"
    case "String":
        if (hasEnum)
            return "choice"
        if (schema.format === "Color")
            return "color"
        if (schema.format === "Path")
            return "path"
        if (schema.format === "FontFamily")
            return "font"
        return "text"
    case "Group":
        return "group"
    case "List":
        return schema.items && schema.items.kind === "Group" ? "groupList" : "stringList"
    default:
        return "text"
    }
}

// Groups and lists of texts open under the option; everything else sits on the right.
function isWide(schema) {
    const k = controlKind(schema)
    return k === "group" || k === "stringList"
}

function schemaAt(schema, path) {
    let node = schema
    for (const step of path) {
        if (!node)
            return null
        if (typeof step === "number")
            node = node.items || null
        else if (node.kind === "Group")
            node = (node.fields || []).find(f => f.name === step) || null
        else if (node.kind === "Map")
            node = node.entries || null
        else
            return null
    }
    return node
}

function valueAt(value, path) {
    let v = value
    for (const step of path) {
        if (v === undefined || v === null)
            return undefined
        v = v[step]
    }
    return v
}

function enumIndexOf(schema, value) {
    return schema.enumValues ? schema.enumValues.indexOf(value) : -1
}

// A starting value for a new item: defaults from the schema; command fields are never filled.
function newValue(schema) {
    if (schema.defaultValue !== undefined)
        return copy(schema.defaultValue)
    switch (schema.kind) {
    case "Boolean":
        return false
    case "Integer":
    case "Number":
        return schema.enumValues ? schema.enumValues[0] : (schema.minimum !== undefined ? schema.minimum : 0)
    case "String":
        return schema.enumValues ? schema.enumValues[0] : ""
    case "List":
        return []
    case "Group": {
        const v = {}
        for (const f of schema.fields || [])
            if (!f.executes)
                v[f.name] = newValue(f)
        return v
    }
    default:
        return undefined
    }
}

// ---- Units, colors, text ---------------------------------------------------------

const unitLabels = { Px: "px", Pt: "pt", Ms: "ms", S: "s", Min: "min", Percent: "%", Degrees: "°", Hz: "Hz" }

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

// A color as the user would type it: #RRGGBB, or #RRGGBBAA when it has alpha.
function colorText(value, alpha) {
    if (typeof value !== "string")
        return ""
    const up = value.toUpperCase()
    return alpha ? up : up.substr(0, 7)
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

function fold(text) {
    let s = String(text).toLowerCase()
    try {
        s = s.normalize("NFD").replace(/[̀-ͯ]/g, "")
    } catch (e) {
        // normalize() is missing: search without accent folding.
    }
    return s
}

function formatNumber(schema, v) {
    const text = Number(v).toLocaleString(Qt.locale(), "f", decimalsFor(schema.step))
    const unit = unitLabel(schema.unit)
    return unit ? text + " " + unit : text
}

// A value as plain text, for "Before: …", notes and the review page.
function formatValue(option, v, schema) {
    const node = schema || option.schema
    if (v === undefined)
        return qsTr("not set")
    switch (controlKind(node)) {
    case "switch":
        return v ? qsTr("On") : qsTr("Off")
    case "number":
        return formatNumber(node, v)
    case "choice": {
        const i = enumIndexOf(node, v)
        return i >= 0 ? node.enumLabels[i] : String(v)
    }
    case "color":
        return colorText(v, node.alpha)
    case "group":
        return (node.fields || []).map(f => f.title + " " + formatValue(option, v[f.name], f)).join(", ")
    case "stringList":
    case "groupList":
        return qsTr("%n item(s)", "", v.length)
    case "command":
        return commandText(v)
    default:
        return option.sensitive ? "••••••" : "“" + v + "”"
    }
}

// ---- Validation (the core's job; the prototype fakes a small part of it) ----------

function issue(code, message, path) {
    return { code: code, message: message, path: path || [], optionId: "" }
}

function validate(schema, v, path) {
    const p = path || []
    if (!schema || schema.executes)
        return []
    if (schema.enumValues && schema.enumValues.length > 0)
        return schema.enumValues.indexOf(v) >= 0 ? [] : [issue("NotAllowed", qsTr("Pick one of the listed values."), p)]
    switch (schema.kind) {
    case "Boolean":
        return typeof v === "boolean" ? [] : [issue("WrongType", qsTr("Must be on or off."), p)]
    case "Integer":
    case "Number": {
        if (typeof v !== "number" || !isFinite(v))
            return [issue("WrongType", qsTr("Must be a number."), p)]
        if (schema.kind === "Integer" && Math.floor(v) !== v)
            return [issue("WrongType", qsTr("Must be a whole number."), p)]
        if (schema.minimum !== undefined && v < schema.minimum)
            return [issue("BelowMinimum", qsTr("Must be at least %1.").arg(formatNumber(schema, schema.minimum)), p)]
        if (schema.maximum !== undefined && v > schema.maximum)
            return [issue("AboveMaximum", qsTr("Must be at most %1.").arg(formatNumber(schema, schema.maximum)), p)]
        return []
    }
    case "String": {
        if (typeof v !== "string")
            return [issue("WrongType", qsTr("Must be text."), p)]
        if (/[\u0000-\u001f\u007f]/.test(v))
            return [issue("BadCharacter", qsTr("Control characters are not allowed."), p)]
        if (schema.minLength !== undefined && v.length < schema.minLength)
            return [issue("TooShort", qsTr("Must not be empty."), p)]
        if (schema.maxLength !== undefined && v.length > schema.maxLength)
            return [issue("TooLong", qsTr("At most %n character(s).", "", schema.maxLength), p)]
        if (schema.format === "Color" && !/^#[0-9A-F]{8}$/.test(v))
            return [issue("BadFormat", qsTr("Write the color as #RRGGBB or #RRGGBBAA."), p)]
        if (schema.format === "Identifier" && !/^[A-Za-z0-9_.-]+$/.test(v))
            return [issue("BadFormat", qsTr("Use only letters, digits, “.”, “-” and “_”."), p)]
        return []
    }
    case "List": {
        if (!Array.isArray(v))
            return [issue("WrongType", qsTr("Must be a list."), p)]
        if (schema.maxItems !== undefined && v.length > schema.maxItems)
            return [issue("TooManyItems", qsTr("At most %n item(s).", "", schema.maxItems), p)]
        if (schema.uniqueItems && new Set(v.map(x => JSON.stringify(x))).size !== v.length)
            return [issue("DuplicateItem", qsTr("This item is already in the list."), p)]
        let found = []
        for (let i = 0; i < v.length; i++)
            found = found.concat(validate(schema.items, v[i], p.concat([i])))
        return found
    }
    case "Group": {
        if (typeof v !== "object" || v === null || Array.isArray(v))
            return [issue("WrongType", qsTr("Must be a group of values."), p)]
        let found = []
        for (const f of schema.fields || []) {
            if (v[f.name] === undefined) {
                if (f.required)
                    found.push(issue("MissingField", qsTr("%1 is required.").arg(f.title), p.concat([f.name])))
                continue
            }
            found = found.concat(validate(f, v[f.name], p.concat([f.name])))
        }
        return found
    }
    default:
        return []
    }
}

// ---- Messages ----------------------------------------------------------------------

// The bridge's issues carry no severity: the UI derives it from the code. A code it does not
// know is shown as a warning, the safer choice (ui-bridge.md §13).
function severityFor(code) {
    switch (code) {
    case "ReloadFailed":
    case "WriteFailed":
    case "BackupFailed":
    case "ReadFailed":
    case "ParseFailed":
    case "FileTooLarge":
    case "SchemaInvalid":
        return "error"
    default:
        return "warning"
    }
}
