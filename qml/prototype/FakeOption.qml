import QtQuick
import "Util.js" as Util

// Stands in for the bridge's Option (docs/contracts/ui-bridge.md §6) in the prototype.
// Property names follow the contract. Differences, also listed in README.md:
// - `key` instead of `id`, which QML reserves;
// - `schema` is a plain object shaped like ValueSchema, with Util.js helpers instead of methods;
// - `whenHint` is the hint text requested for x-when (not in schema format v1);
// - `revertIn()` is requested from the bridge; `commit()` is what a save does, prototype only.
QtObject {
    id: option

    property var target: null
    property string key
    property string title
    property string description
    property string reviewTitle: ""
    property var schema: ({ kind: "String" })
    property var defaultValue
    property bool defaultFromTarget: false
    property var scopes: ["global"]
    property string applyMode: "Live"     // Live, Reload, Restart
    property bool advanced: false
    property bool sensitive: false
    property bool hidden: false
    property bool searchable: true
    property var page: null
    property var section: null
    readonly property bool readOnly: schema.readOnly === true
    readonly property bool executes: schema.executes === true
    readonly property bool containsExecutes: schema.containsExecutes === true || executes

    // x-when, prototype form: the keys it refers to, a test, and the requested hint text.
    property var whenKeys: []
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
        return defaultFromTarget ? undefined : defaultValue
    }
    // FromScope, FromGlobal, FromDefault or FromTarget
    readonly property string effectiveSource: {
        revision
        if (inScope && isSetIn(scope))
            return "FromScope"
        if (scope !== "" && isSetIn(""))
            return "FromGlobal"
        return defaultFromTarget ? "FromTarget" : "FromDefault"
    }
    readonly property bool isModified: { revision; return edits.hasOwnProperty(scope) }
    readonly property var modifiedScopes: { revision; return Object.keys(edits) }
    readonly property bool isModifiedInAnyScope: modifiedScopes.length > 0
    readonly property var overriddenOn: {
        revision
        return allScopes().filter(s => s !== "" && isSetIn(s)).sort()
    }
    // NotLocked, ReadOnly, Command, NotInScope, TargetNotReady
    readonly property string lockReason: target === null || !target.ready ? "TargetNotReady"
                                       : executes ? "Command"
                                       : readOnly ? "ReadOnly"
                                       : !inScope ? "NotInScope" : "NotLocked"
    readonly property bool editable: lockReason === "NotLocked"
    readonly property bool resettable: editable && isSet && !containsExecutes
    readonly property var disabledBy: target ? whenKeys.map(k => target.option(k)).filter(o => o !== null) : []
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
    function result(issues) {
        return { ok: issues.length === 0, issues: issues }
    }
    function lockIssue() {
        const messages = {
            Command: qsTr("Commands can only be changed in %1's own file.").arg(target ? target.title : ""),
            ReadOnly: qsTr("This option is read only."),
            NotInScope: qsTr("This option can't be set here."),
            TargetNotReady: qsTr("%1 can't be changed right now.").arg(target ? target.title : "")
        }
        return Util.issue(lockReason, messages[lockReason] || "", [])
    }

    // Edit methods (contract §6.7). Each returns an editResult: { ok, issues }.
    function set(v) {
        if (!editable)
            return result([lockIssue()])
        const issues = Util.validate(schema, v, [])
        if (issues.length === 0)
            storeEdit(scope, true, v)
        return result(issues)
    }
    function setAt(path, v) {
        if (!editable)
            return result([lockIssue()])
        const node = Util.schemaAt(schema, path)
        if (node && node.executes)
            return result([Util.issue("Command", qsTr("Commands can only be changed in %1's own file.").arg(target.title), path)])
        const issues = Util.validate(node, v, path)
        if (issues.length > 0)
            return result(issues)
        const whole = Util.copy(effectiveValue)
        let parent = whole
        for (let i = 0; i < path.length - 1; i++)
            parent = parent[path[i]]
        parent[path[path.length - 1]] = v
        storeEdit(scope, true, whole)
        return result([])
    }
    function reset() {
        if (!editable)
            return result([lockIssue()])
        storeEdit(scope, false, undefined)
        return result([])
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
