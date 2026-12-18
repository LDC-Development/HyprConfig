import QtQuick
import "Util.js" as Util

// Stands in for the bridge's Target (docs/contracts/ui-bridge.md §5) in the prototype.
QtObject {
    id: target

    property string key
    property string title
    property bool installed: true
    // Ready, Unsupported, Failed (Detecting and Loading are not drawn yet)
    property string status: "Ready"
    readonly property bool ready: status === "Ready"
    property var problems: []     // issues
    property var notices: []      // issues

    // VersionExact, VersionUntested, VersionUnsupported
    property string versionState: "VersionExact"
    property string unsupportedReason: "None"
    property string detectedVersion
    property string reportedVersion
    property string schemaMin
    property string schemaMax
    property bool untestedConfirmed: false

    property var pages: []
    property var options: []
    // Position and size are not in bridge v1: the core will add them to Monitor.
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
    readonly property bool saveBlocked: versionState === "VersionUntested" && !untestedConfirmed
    property var backups: []
    readonly property bool canUndo: backups.length > 0 && !hasUnsavedChanges
    property var restartOptions: []
    // Prototype only: the text the bottom bar shows after an operation.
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
        return { ok: true, issues: [] }
    }
    function confirmUntestedVersion() {
        untestedConfirmed = true
        return { ok: true, issues: [] }
    }
    function snapshot() {
        const data = {}
        for (const o of options)
            data[o.key] = Util.copy(o.saved)
        return data
    }
    function save() {
        if (!hasUnsavedChanges)
            return { ok: false, issues: [Util.issue("NothingToSave", qsTr("There is nothing to save."))] }
        if (saveBlocked)
            return { ok: false, issues: [Util.issue("UntestedVersion", qsTr("Confirm the %1 version first.").arg(title))] }
        const changed = options.filter(o => o.modifiedScopes.length > 0)
        backups = [{ time: new Date(), data: snapshot() }].concat(backups)
        const restart = restartOptions.slice()
        for (const o of changed) {
            o.commit()
            if (o.applyMode === "Restart" && restart.indexOf(o) < 0)
                restart.push(o)
        }
        restartOptions = restart
        const time = Qt.formatTime(new Date(), Qt.locale().timeFormat(Locale.ShortFormat))
        lastMessage = qsTr("Saved at %1.").arg(time)
        revision++
        return { ok: true, issues: [] }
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
        return { ok: true, issues: [] }
    }
    function undoLastSave() {
        if (!canUndo)
            return { ok: false, issues: [] }
        const backup = backups[0]
        backups = backups.slice(1)
        for (const o of options) {
            o.saved = backup.data[o.key]
            o.touch()
        }
        restartOptions = []
        lastMessage = qsTr("Last save undone.")
        revision++
        return { ok: true, issues: [] }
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
    // Prototype only: the states the demo switches show. The messages stand for the core's.
    function demoState(name) {
        if (name === "tooOld") {
            status = "Unsupported"
            versionState = "VersionUnsupported"
            unsupportedReason = "TooOld"
            detectedVersion = "2.4.1"
            problems = [Util.issue("TooOld", qsTr("%1 %2 is older than every schema HyprConfig has.").arg(title).arg("2.4.1"))]
        } else if (name === "broken") {
            status = "Failed"
            problems = [Util.issue("ParseFailed", qsTr("~/.config/caelestia/shell.json is not valid JSON (line 12, column 5)."))]
        } else {
            status = "Ready"
            versionState = "VersionUntested"
            unsupportedReason = "None"
            detectedVersion = reportedVersion
            problems = []
        }
    }
}
