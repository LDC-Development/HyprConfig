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
        case ValueSchema.List:
            return isNumberRow(node) ? "numbers" : "list"
        case ValueSchema.Group:
            return "group"
        case ValueSchema.Map:
            return "map"
        default:
            return "any"
        }
    }

    // A value with parts of its own: a list, a group or a map.
    function isComposite(node: ValueSchema): bool {
        return node.kind === ValueSchema.List || node.kind === ValueSchema.Group || node.kind === ValueSchema.Map
    }

    // A few numbers that belong together, such as the width and height of something. The list always
    // has all of them, so they fit in one line, without buttons for items.
    function isNumberRow(node: ValueSchema): bool {
        return node.kind === ValueSchema.List && node.minItems === node.maxItems && node.maxItems <= 4
               && (node.items.kind === ValueSchema.Integer || node.items.kind === ValueSchema.Number)
               && node.items.enumValues.length === 0
    }

    // The space on the four sides of something, as numbers.
    function hasSides(node: ValueSchema): bool {
        const fields = Array.from(node.fields)
        return fields.map(f => f.name).sort().join(" ") === "bottom left right top"
               && fields.every(f => controlKind(f) === "number")
    }

    // A control that takes the width under the option, not the place next to its name.
    function isWide(node: ValueSchema): bool {
        switch (controlKind(node)) {
        case "group":
        case "map":
            return true
        case "list": // the ones whose items have fields open on a page of their own
            return !isComposite(node.items)
        case "any":
            return node.anyTypes.includes("array-of-string")
        default:
            return false
        }
    }

    // The value of a part, or what counts for a field that is not there: its default.
    function partOf(value: var, path: var, node: ValueSchema): var {
        const part = Core.valueAt(value, path)
        return part === undefined && path.length > 0 && node ? node.defaultValue : part
    }

    // The same for a part of the option's value, also when the field that it is in is not there: then
    // it is that place in the default of the field.
    function partAt(option: Option, path: var): var {
        const part = Core.valueAt(option.effectiveValue, path)
        if (part !== undefined)
            return part
        for (let length = lengthToMissing(option, path); length <= path.length; ++length) {
            const node = length > 0 ? option.schemaAt(path.slice(0, length)) : null
            const inDefault = node ? Core.valueAt(node.defaultValue, path.slice(length)) : undefined
            if (inDefault !== undefined)
                return inDefault
        }
        return undefined
    }
    // How many steps of the path lead to the first part that is not there. All of them when only the
    // last one is missing, or none is.
    function lengthToMissing(option: Option, path: var): int {
        for (let length = 1; length < path.length; ++length) {
            if (Core.valueAt(option.effectiveValue, path.slice(0, length)) === undefined)
                return length
        }
        return path.length
    }

    // Stores a part of the option's value, or takes a field away with `undefined`. The core only
    // changes parts of what is there (ui-bridge.md §6.7), so a field that is not there yet comes
    // whole, with what the user saw in it.
    function store(option: Option, path: var, value: var): var {
        if (path.length === 0)
            return option.set(value)
        if (value === undefined)
            return option.removeAt(path)
        const above = path.slice(0, lengthToMissing(option, path))
        return option.setAt(above, withPart(partAt(option, above), path.slice(above.length), value))
    }
    // A copy of a value with this part in it.
    function withPart(value: var, path: var, part: var): var {
        if (path.length === 0)
            return part
        const copy = typeof path[0] === "number" ? Array.from(value ?? []) : Object.assign({}, value)
        copy[path[0]] = withPart(copy[path[0]], path.slice(1), part)
        return copy
    }
    // Stores what the user typed. No text at all, where the schema does not take that as a value, says
    // that there should be none.
    function storeText(option: Option, path: var, text: string): var {
        const result = store(option, path, text)
        const isNone = !result.ok && text.length === 0 && path.length > 0 && canBeUnset(option.schemaAt(path))
        return isNone ? store(option, path, undefined) : result
    }

    // A field that may stay without a value, and has no default either. Then only the program knows
    // what happens, so the control must not look as if it had a value.
    function canBeUnset(node: ValueSchema): bool {
        return node !== null && node.name.length > 0 && !node.required && node.defaultValue === undefined
    }
    // Such a field whose control has no entry for "not set", so it needs a button for that.
    function needsClear(node: ValueSchema): bool {
        return canBeUnset(node) && ["number", "numbers", "text", "path", "font", "color"].includes(controlKind(node))
    }

    // What a screen reader calls a part of a value: "Margins, Top", or "Border, Colors, item 2".
    function partName(option: Option, path: var): string {
        const names = [option.title]
        for (let i = 0; i < path.length; ++i) {
            const above = option.schemaAt(path.slice(0, i))
            if (typeof path[i] === "number")
                names.push(qsTr("item %1").arg(path[i] + 1))
            else if (above && above.kind === ValueSchema.Group)
                names.push(option.schemaAt(path.slice(0, i + 1)).title)
            else
                names.push(option.sensitive ? hiddenText : path[i]) // the key of a map
        }
        return names.join(", ")
    }

    // The names of a list's items: the value that names each one, as the user reads it, or "Item 2".
    // The bridge numbers the ones that repeat (ui-bridge.md §7, itemLabels()).
    function itemNames(option: Option, node: ValueSchema, items: var): var {
        const labels = option.sensitive || node.kind !== ValueSchema.List ? [] : node.itemLabels(items)
        const key = labels.length > 0 && node.itemKey.length > 0 ? node.items.field(node.itemKey) : null
        return Array.from(items, (item, i) => {
            if (!labels[i])
                return qsTr("Item %1").arg(i + 1)
            const raw = String(item[node.itemKey])
            const entry = key.enumIndexOf(item[node.itemKey])
            return entry >= 0 && labels[i].startsWith(raw) ? key.enumLabels[entry] + labels[i].slice(raw.length)
                                                           : labels[i]
        })
    }

    // What a new item, entry or field starts with: what the bridge has for it (newValue()), with lists
    // as long as they have to be. `undefined` when only the user can say.
    function startValue(node: ValueSchema): var {
        return completed(node.newValue(), node)
    }
    function completed(value: var, node: ValueSchema): var {
        switch (node.kind) {
        case ValueSchema.Boolean:
            return value === undefined ? false : value
        case ValueSchema.String:
            return value === undefined && node.format === ValueSchema.Color ? "#FFFFFFFF" : value
        case ValueSchema.List: {
            const items = value === undefined ? [] : Array.from(value)
            while (items.length < node.minItems) {
                const item = startValue(node.items)
                if (item === undefined)
                    break
                items.push(item)
            }
            return items
        }
        case ValueSchema.Group: {
            const group = Object.assign({}, value)
            for (const field of node.fields) {
                const part = field.required || group[field.name] !== undefined ? completed(group[field.name], field)
                                                                               : undefined
                if (part !== undefined)
                    group[field.name] = part
            }
            return group
        }
        default:
            return value
        }
    }
    // The nodes that need the user before a new part is complete: the part itself, or its fields.
    function openQuestions(node: ValueSchema, start: var): var {
        if (node.kind === ValueSchema.Group)
            return Array.from(node.fields).filter(f => f.required && start[f.name] === undefined)
        return start === undefined ? [node] : []
    }

    // What an empty text field says. An empty text can be a value of its own in a field that may also
    // have none, such as "no variant" for the layout of one keyboard.
    function placeholder(option: Option, path: var): string {
        if (path.length > 0 && Core.valueAt(option.effectiveValue, path) !== undefined && canBeUnset(option.schemaAt(path)))
            return qsTr("Empty")
        return option.effectiveSource === Option.FromTarget ? qsTr("Automatic") : qsTr("Not set")
    }

    // Why the core refused an edit, with the name of the field when it is about one.
    function issueText(option: Option, issues: var): string {
        if (issues.length === 0)
            return ""
        const path = issues[0].path
        const last = path.length > 0 ? path[path.length - 1] : 0
        const node = typeof last === "string" ? option.schemaAt(path) : null
        return node && node.name === last ? qsTr("%1: %2").arg(node.title).arg(issues[0].message) : issues[0].message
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

    // The number that a text says, or `undefined`: as the user's language writes it, such as 0,5, or
    // else as configuration files do, 0.5.
    function numberFrom(text: string): var {
        const typed = text.trim()
        let number
        try {
            number = Number.fromLocaleString(Qt.locale(), typed)
        } catch (e) {
            number = typed.length > 0 ? Number(typed) : NaN
        }
        return isFinite(number) ? number : undefined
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
    // false for the second kind, which a QVariant list can arrive as. A group or a map can have a
    // "length" of its own, which shows up among its keys.
    function isList(value: var): bool {
        return value !== null && typeof value === "object" && typeof value.length === "number"
               && !Object.prototype.propertyIsEnumerable.call(value, "length")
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

    function isObject(value: var): bool {
        return value !== null && typeof value === "object" && !isList(value)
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
        case ValueSchema.List:
            return isList(value)
        case ValueSchema.Group:
        case ValueSchema.Map:
            return isObject(value)
        default:
            return node.typeOf(value).length > 0
        }
    }

    // Several parts in one line, but not more than fit.
    function joined(parts: var, separator: string): string {
        const most = 12
        if (parts.length <= most)
            return parts.join(separator)
        return qsTr("%1, and %n more", "", parts.length - most + 1).arg(parts.slice(0, most - 1).join(separator))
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
        case "numbers":
            return Array.from(value, v => formatValue(option, v, n.items)).join(", ")
        case "list":
            if (value.length === 0)
                return qsTr("empty")
            return isComposite(n.items) ? joined(itemNames(option, n, value), ", ")
                                        : joined(Array.from(value, v => formatValue(option, v, n.items)), ", ")
        case "group": {
            const fields = Array.from(n.fieldsFor(value)).filter(f => value[f.name] !== undefined)
            const first = fields.length > 0 ? value[fields[0].name] : undefined
            if (hasSides(n) && fields.length === 4 && fields.every(f => value[f.name] === first))
                return qsTr("%1 on every side").arg(formatValue(option, first, fields[0]))
            return fields.map(f => f.title + ": " + formatValue(option, value[f.name], f)).join("; ")
        }
        case "map": {
            const keys = Object.keys(value)
            return keys.length === 0 ? qsTr("empty")
                                     : joined(keys.map(k => k + ": " + formatValue(option, value[k], n.entries)), "; ")
        }
        default:
            if (typeof value === "boolean") // one of the types of an x-anyType value
                return value ? qsTr("On") : qsTr("Off")
            if (isList(value))
                return value.length === 0 ? qsTr("empty") : joined(Array.from(value, v => rawText(v)), ", ")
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

    // What is different between two values, part by part: { name, before, after } for each field, item
    // or entry that changed. `name` is empty for the value as a whole, as for a list that got another
    // item or another order.
    function changedParts(option: Option, node: ValueSchema, before: var, after: var): var {
        return option.sensitive ? [wholeChange(option, node, before, after)]
                                : partsBelow(option, node, before, after, [])
    }
    function wholeChange(option: Option, node: ValueSchema, before: var, after: var): var {
        const old = formatValue(option, before, node)
        const now = formatValue(option, after, node)
        // Items without a name of their own look the same in any order.
        const moved = old === now && !option.sensitive && isList(after)
        return { name: "", before: old, after: moved ? qsTr("%n item(s), changed or moved", "", after.length) : now }
    }
    function partsBelow(option: Option, node: ValueSchema, before: var, after: var, names: var): var {
        const whole = () => [Object.assign(wholeChange(option, node, before, after), { name: names.join(", ") })]
        if (!isComposite(node) || isNumberRow(node) || !fitsType(before, node) || !fitsType(after, node))
            return whole()
        const has = (map, key) => Object.prototype.hasOwnProperty.call(map, key)
        const parts = []
        switch (node.kind) {
        case ValueSchema.Group:
            // The others are only kept for later: they change nothing now.
            for (const field of node.fieldsFor(after)) {
                const old = partOf(before, [field.name], field)
                const now = partOf(after, [field.name], field)
                if (!same(old, now))
                    parts.push(...partsBelow(option, field, old, now, names.concat([field.title])))
            }
            break
        case ValueSchema.Map:
            for (const key of Object.keys(Object.assign({}, before, after))) {
                const here = names.concat([key]).join(", ")
                if (!has(before, key))
                    parts.push({ name: here, before: qsTr("not there"), after: formatValue(option, after[key], node.entries) })
                else if (!has(after, key))
                    parts.push({ name: here, before: formatValue(option, before[key], node.entries), after: qsTr("removed") })
                else if (!same(before[key], after[key]))
                    parts.push(...partsBelow(option, node.entries, before[key], after[key], names.concat([key])))
            }
            break
        default: {
            const changed = Array.from(after, (v, i) => i).filter(i => !same(before[i], after[i]))
            if (before.length !== after.length || changed.length !== 1)
                return whole()
            const i = changed[0]
            parts.push(...partsBelow(option, node.items, before[i], after[i], names.concat([itemNames(option, node, after)[i]])))
        }
        }
        return parts.length > 0 ? parts : whole()
    }

    // Two values from the bridge are the same (both are plain JavaScript values).
    function same(a: var, b: var): bool {
        return JSON.stringify(a) === JSON.stringify(b)
    }
}
