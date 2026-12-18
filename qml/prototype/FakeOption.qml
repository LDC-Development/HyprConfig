import QtQuick
import "Util.js" as Util

// Stands in for the bridge's Option (docs/contracts/ui-bridge.md §6) in the prototype.
// Property names follow the contract where they exist, so the controls can move to the
// real bridge with few changes. `key` replaces `id`, which QML reserves.
QtObject {
    id: option

    property var target: null
    property string key
    property string title
    property string description
    property string reviewTitle: ""
    // bool, int, number, enum, color, string, path, font, group, stringList, groupList, command
    property string kind: "string"
    // Plain data here; a ValueSchema tree in the bridge: min, max, step, unit, enumValues,
    // enumLabels, alpha, fields, itemKey, itemFields.
    property var schema: ({})
    property var defaultValue
    property var scopes: ["global"]
    property string applyMode: "live"     // live, reload, restart
    property bool advanced: false
    property bool readOnly: false
    property bool executes: false
    property bool containsExecutes: executes
    property bool sensitive: false
    property bool hidden: false
    property bool searchable: true
    property var page: null
    property var section: null
    // x-when, prototype form: a function of the target, true while the option applies.
    property var whenFn: null
    property string whenHint: ""

    property var saved: ({})   // scope -> value; "" is the global scope
    property var edits: ({})   // scope -> { set: bool, v: value }
    property int revision: 0

    readonly property string scope: target ? target.scopeMonitor : ""
    readonly property bool inScope: scope === "" ? scopes.indexOf("global") >= 0
                                                 : scopes.indexOf("monitor") >= 0
    readonly property bool isSet: { revision; return isSetIn(scope) }
    readonly property var value: { revision; return isSet ? valueIn(scope) : undefined }
    readonly property var savedValue: { revision; return saved[scope] }
    readonly property var effectiveValue: {
        revision
        if (inScope && isSetIn(scope))
            return valueIn(scope)
        if (scope !== "" && isSetIn(""))
            return valueIn("")
        return defaultValue
    }
    // scope, global or default
    readonly property string effectiveSource: {
        revision
        if (inScope && isSetIn(scope))
            return "scope"
        if (scope !== "" && isSetIn(""))
            return "global"
        return "default"
    }
    readonly property bool isModified: { revision; return edits.hasOwnProperty(scope) }
    readonly property var modifiedScopes: { revision; return Object.keys(edits) }
    readonly property bool isModifiedInAnyScope: modifiedScopes.length > 0
    readonly property var overriddenOn: {
        revision
        return allScopes().filter(s => s !== "" && isSetIn(s)).sort()
    }
    readonly property bool editable: inScope && !readOnly && !executes && target !== null && target.ready
    readonly property bool disabled: whenFn ? !whenFn(target) : false
    readonly property bool ineffective: disabled && isSet
    readonly property bool differsFromDefault: isSet && !Util.same(value, defaultValue)

    function allScopes() {
        const all = {}
        for (const k in saved) all[k] = true
        for (const k in edits) all[k] = true
        return Object.keys(all)
    }
    function isSetIn(m) {
        if (edits.hasOwnProperty(m))
            return edits[m].set
        return saved.hasOwnProperty(m)
    }
    function valueIn(m) {
        if (edits.hasOwnProperty(m))
            return edits[m].set ? edits[m].v : undefined
        return saved[m]
    }
    function savedValueIn(m) {
        return saved[m]
    }
    function touch() {
        revision++
        if (target)
            target.revision++
    }
    function storeEdit(m, isSetNow, v) {
        const savedSet = saved.hasOwnProperty(m)
        const next = Object.assign({}, edits)
        if (isSetNow === savedSet && (!isSetNow || Util.same(v, saved[m])))
            delete next[m]
        else
            next[m] = { set: isSetNow, v: Util.copy(v) }
        edits = next
        touch()
    }

    // Edit methods (contract §6.7). The real core validates; the prototype trusts the controls.
    function set(v) {
        if (!editable)
            return false
        storeEdit(scope, true, v)
        return true
    }
    function setAt(path, v) {
        const whole = Util.copy(effectiveValue)
        let node = whole
        for (let i = 0; i < path.length - 1; i++)
            node = node[path[i]]
        node[path[path.length - 1]] = v
        return set(whole)
    }
    function reset() {
        if (!editable)
            return false
        storeEdit(scope, false, undefined)
        return true
    }
    function revert() {
        revertIn(scope)
    }
    function revertIn(m) {
        const next = Object.assign({}, edits)
        delete next[m]
        edits = next
        touch()
    }
    // Prototype only: what a save does to this option.
    function commit() {
        const next = Object.assign({}, saved)
        for (const m in edits) {
            if (edits[m].set)
                next[m] = edits[m].v
            else
                delete next[m]
        }
        saved = next
        edits = ({})
        touch()
    }
}
