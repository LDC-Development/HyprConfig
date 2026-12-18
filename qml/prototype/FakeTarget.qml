import QtQuick
import "Util.js" as Util

// Stands in for the bridge's Target (docs/contracts/ui-bridge.md §5) in the prototype.
QtObject {
    id: target

    property string key
    property string title
    property string reportedVersion
    property string testedVersions: ""
    property bool installed: true
    // ready, tooOld, broken
    property string status: "ready"
    readonly property bool ready: status === "ready"
    property bool untested: false
    property bool untestedConfirmed: false
    property var notices: []      // [{ type, text, line }]

    property var pages: []
    property var options: []
    property var monitors: []     // [{ name, connected, x, y, w, h, mode }]
    readonly property bool hasMonitorScope: options.some(o => o.scopes.indexOf("monitor") >= 0)
    property string scopeMonitor: ""
    property int revision: 0

    readonly property var modifiedOptions: {
        revision
        return options.filter(o => o.modifiedScopes.length > 0)
    }
    readonly property int changeCount: {
        revision
        let n = 0
        for (const o of options)
            n += o.modifiedScopes.length
        return n
    }
    readonly property bool hasUnsavedChanges: changeCount > 0
    readonly property bool saveBlocked: untested && !untestedConfirmed
    property var backups: []
    readonly property bool canUndo: backups.length > 0 && !hasUnsavedChanges
    property var restartOptions: []
    property string lastMessage: ""

    function option(key) {
        return options.find(o => o.key === key) || null
    }
    function monitorHasOverrides(name) {
        revision
        return options.some(o => o.isSetIn(name))
    }
    function setScopeMonitor(name) {
        scopeMonitor = name
    }
    function snapshot() {
        const data = {}
        for (const o of options)
            data[o.key] = Util.copy(o.saved)
        return data
    }
    function save() {
        if (!hasUnsavedChanges || saveBlocked)
            return
        const changed = options.filter(o => o.modifiedScopes.length > 0)
        backups = [{ time: new Date(), data: snapshot() }].concat(backups)
        const restart = restartOptions.slice()
        for (const o of changed) {
            o.commit()
            if (o.applyMode === "restart" && restart.indexOf(o) < 0)
                restart.push(o)
        }
        restartOptions = restart
        const time = Qt.formatTime(new Date(), Qt.locale().timeFormat(Locale.ShortFormat))
        lastMessage = qsTr("Saved at %1.").arg(time)
        revision++
    }
    function discardChanges() {
        for (const o of options) {
            if (o.modifiedScopes.length > 0) {
                o.edits = ({})
                o.touch()
            }
        }
        lastMessage = qsTr("Changes discarded.")
        revision++
    }
    function undoLastSave() {
        if (!canUndo)
            return
        const backup = backups[0]
        backups = backups.slice(1)
        for (const o of options) {
            o.saved = backup.data[o.key]
            o.touch()
        }
        restartOptions = []
        lastMessage = qsTr("Last save undone.")
        revision++
    }
    // Contract §5.3: title matches first, then the rest; hidden options never.
    function findOptions(text) {
        const needle = Util.fold(text.trim())
        if (needle.length === 0)
            return []
        const byTitle = [], byText = []
        for (const o of options) {
            if (o.hidden || !o.searchable)
                continue
            if (Util.fold(o.title).indexOf(needle) >= 0)
                byTitle.push(o)
            else if (Util.fold(o.description).indexOf(needle) >= 0)
                byText.push(o)
        }
        return byTitle.concat(byText)
    }
}
