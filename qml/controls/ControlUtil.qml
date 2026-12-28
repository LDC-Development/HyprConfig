pragma Singleton

import QtQuick
import HyprConfig.Core

// Helpers shared by the controls. They read only their arguments, like Core's pure helpers
// (ui-bridge.md §4), so they are safe in bindings. No option is named here.
QtObject {
    // What stands in for a sensitive value. Always the same length, so it says nothing about it.
    readonly property string hiddenText: "••••••"

    // The one place that picks a control for a schema node (FieldControl uses it).
    function controlKind(node: ValueSchema): string {
        if (!node)
            return "none"
        if (node.executes)
            return "command"
        const hasEnum = node.enumValues.length > 0
        switch (node.kind) {
        case ValueSchema.Boolean:
            return "switch"
        case ValueSchema.Integer:
        case ValueSchema.Number:
            return hasEnum ? "choice" : "number"
        case ValueSchema.String:
            if (hasEnum)
                return "choice"
            switch (node.format) {
            case ValueSchema.Color:
                return "color"
            case ValueSchema.Path:
                return "path"
            case ValueSchema.FontFamily:
                return "font"
            default:
                return "text"
            }
        default:
            // Lists, groups, maps and values of several types get their editors in #19.
            return "composite"
        }
    }

    function unitLabel(unit: int): string {
        switch (unit) {
        case ValueSchema.Px: return qsTr("px")
        case ValueSchema.Pt: return qsTr("pt")
        case ValueSchema.Ms: return qsTr("ms")
        case ValueSchema.S: return qsTr("s")
        case ValueSchema.Min: return qsTr("min")
        case ValueSchema.Percent: return qsTr("%")
        case ValueSchema.Degrees: return qsTr("°")
        case ValueSchema.Hz: return qsTr("Hz")
        default: return ""
        }
    }

    // Digits after the decimal point that a number needs to be shown as it is: 0.05 needs 2.
    function decimalsFor(number: var): int {
        if (typeof number !== "number" || Math.floor(number) === number)
            return 0
        const parts = String(number).split("e-") // 1.5e-7 needs 8
        const dot = parts[0].indexOf(".")
        return (dot < 0 ? 0 : parts[0].length - dot - 1) + (parts.length > 1 ? Number(parts[1]) : 0)
    }

    // A number with every digit it has, never fewer than `decimals`.
    function numberText(number: real, decimals: int): string {
        return number.toLocaleString(Qt.locale(), "f", Math.max(decimals, decimalsFor(number)))
    }

    // A color as the user types it: #RRGGBB, or #RRGGBBAA when it has an alpha channel.
    // The bridge always hands colors as #RRGGBBAA (ui-bridge.md §3).
    function colorText(value: var, alpha: bool): string {
        if (typeof value !== "string")
            return ""
        const up = value.toUpperCase()
        return alpha ? up : up.substring(0, 7)
    }

    // What the user typed, in HyprConfig's color form, or the text as it is when it is not a
    // color, so the core can say why.
    function normalizeColor(text: string): string {
        let t = text.trim().toUpperCase()
        if (t.length > 0 && !t.startsWith("#"))
            t = "#" + t
        if (/^#[0-9A-F]{6}$/.test(t))
            t += "FF" // #RRGGBB is an opaque color
        return t
    }

    // A list from the bridge: a JavaScript array, or a list-like sequence. Array.isArray() is
    // false for the second kind, which a QVariant list can arrive as.
    function isList(value: var): bool {
        return value !== null && typeof value === "object" && typeof value.length === "number"
    }

    function commandText(value: var): string {
        if (value === undefined || value === null)
            return ""
        if (typeof value === "string")
            return value
        if (isList(value))
            return Array.prototype.join.call(value, " ")
        return String(value)
    }

    // A local path from a file dialog's URL. The dialog only gives the path to the UI, which
    // hands it to the core like typed text (CLAUDE.md, QML rules).
    function localPath(url: url): string {
        const text = String(url)
        if (!text.startsWith("file://"))
            return text
        return decodeURIComponent(text.substring("file://".length))
    }

    // Whether a value has the JSON type its node asks for. A value from the user's file may not.
    function fitsType(value: var, node: ValueSchema): bool {
        switch (node.kind) {
        case ValueSchema.Boolean:
            return typeof value === "boolean"
        case ValueSchema.Integer:
        case ValueSchema.Number:
            return typeof value === "number"
        case ValueSchema.String:
            return typeof value === "string"
        default:
            return true
        }
    }

    // A value shown by its own type, whatever the schema says.
    function rawText(value: var): string {
        if (typeof value === "string")
            return "“" + value + "”"
        if (isList(value))
            return qsTr("%n item(s)", "", value.length)
        if (value !== null && typeof value === "object")
            return qsTr("%n field(s)", "", Object.keys(value).length)
        return typeof value === "number" ? numberText(value, 0) : JSON.stringify(value)
    }

    // A value as plain text, for "Before: …" and notes. Sensitive values are never shown.
    function formatValue(option: Option, value: var, node: ValueSchema): string {
        const n = node ? node : option.schema
        if (value === undefined)
            return qsTr("not set")
        if (option.sensitive)
            return hiddenText
        if (!fitsType(value, n))
            return rawText(value)
        switch (controlKind(n)) {
        case "switch":
            return value ? qsTr("On") : qsTr("Off")
        case "number": {
            const text = numberText(value, decimalsFor(n.step))
            const unit = unitLabel(n.unit)
            return unit.length > 0 ? text + " " + unit : text
        }
        case "choice": {
            const i = n.enumIndexOf(value)
            return i >= 0 ? n.enumLabels[i] : rawText(value)
        }
        case "color":
            return colorText(value, n.alpha)
        case "command":
            return commandText(value)
        default:
            if (typeof value === "boolean") // one of the types of an x-anyType value
                return value ? qsTr("On") : qsTr("Off")
            return rawText(value)
        }
    }

    // The value that an option has in a scope ("" is global) as plain text, or what counts there
    // while it has none.
    function valueText(option: Option, scope: string, value: var): string {
        if (value !== undefined)
            return formatValue(option, value, null)
        if (scope.length > 0 && option.scopes.includes("global"))
            return qsTr("the global value")
        if (option.defaultFromTarget)
            return qsTr("automatic")
        return qsTr("the default, %1").arg(formatValue(option, option.defaultValue, null))
    }

    // Two values from the bridge are the same (both are plain JavaScript values).
    function same(a: var, b: var): bool {
        return JSON.stringify(a) === JSON.stringify(b)
    }
}
