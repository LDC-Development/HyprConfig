pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import HyprConfig.Core

// The messages at the top of a program's tab (docs/ui-design.md §9), one strip each. They come from
// the state of the program and from its last operation, and each one stays until it is solved.
ScrollPage {
    id: messages

    required property Target target
    // Why the last operation did nothing, or was refused.
    property list<issue> resultIssues: []
    // The review page is open, so nothing has to lead there.
    property bool reviewing: false

    signal reviewRequested()
    signal resultClosed()

    readonly property var strips: {
        const list = []
        const problems = Array.from(target.problems, p => p.message) // on the status page already
        const conflicts = WindowUtil.count(target.conflicts)
        for (const i of resultIssues) {
            if (problems.includes(i.message) || (i.code === Issue.ChangedOnDisk && conflicts > 0))
                continue
            const option = i.optionId.length > 0 ? target.option(i.optionId) : null
            list.push({
                severity: severityOf(i.code),
                text: option ? qsTr("%1: %2").arg(option.title).arg(i.message) : i.message,
                close: () => messages.resultClosed(),
            })
        }
        if (conflicts > 0)
            list.push({
                severity: MessageStrip.Warning,
                text: qsTr("Another program changed %n option(s) that you changed too. Choose which values to keep, then save.", "", conflicts),
                action: reviewing ? "" : qsTr("Choose"),
                pick: () => messages.reviewRequested(),
            })
        else if (target.changedOnDisk)
            list.push({
                severity: MessageStrip.Information,
                text: qsTr("Another program changed the settings of %1. Your unsaved changes stay, and saving puts them on top.").arg(target.title),
            })
        if (target.status === Target.Ready && target.versionState === Target.VersionUntested && !target.untestedConfirmed)
            list.push({
                severity: MessageStrip.Warning,
                text: qsTr("%1 %2 has not been tested with HyprConfig yet (tested: from %3, before %4). Some options may not match this version.")
                      .arg(target.title).arg(target.detectedVersion).arg(target.schemaMin).arg(target.schemaMax),
                action: qsTr("Use anyway"),
                pick: () => messages.target.confirmUntestedVersion(),
            })
        for (const n of target.notices)
            list.push({
                severity: severityOf(n.code),
                text: n.message,
                // The bridge fixes this line for the code (ui-bridge.md §5.1).
                line: n.code === Issue.OwnFileNotLoaded ? "require(\"hyprconfig\")" : "",
            })
        if (target.restartNeeded)
            list.push({ severity: MessageStrip.Information, text: restartText() })
        return list
    }

    // The bridge's issues have no severity (docs/ui-design.md §9). A code that the UI does not know
    // is a warning.
    function severityOf(code: int): int {
        switch (code) {
        case Issue.ReloadFailed:
        case Issue.WriteFailed:
        case Issue.BackupFailed:
        case Issue.ReadFailed:
        case Issue.ParseFailed:
        case Issue.FileTooLarge:
        case Issue.SchemaInvalid:
            return MessageStrip.Error
        default:
            return MessageStrip.Warning
        }
    }

    function restartText(): string {
        const options = Array.from(target.restartOptions, o => o.title)
        if (options.length > 5)
            return qsTr("Saved. %n option(s) take effect after %1 restarts.", "", options.length).arg(target.title)
        return qsTr("Saved. Takes effect after %1 restarts: %2.")
               .arg(target.title).arg(options.join(", "))
    }

    visible: strips.length > 0
    implicitHeight: contentHeight
    contentHeight: column.implicitHeight + 2 * column.y

    FontMetrics { id: metrics }

    ColumnLayout {
        id: column
        x: metrics.averageCharacterWidth * 1.5
        y: metrics.height * 0.6
        width: messages.width - 2 * x
        spacing: metrics.height * 0.4

        Repeater {
            model: messages.strips

            MessageStrip {
                required property var modelData

                objectName: "message"
                Layout.fillWidth: true
                severity: modelData.severity
                text: modelData.text
                line: modelData.line ?? ""
                actionText: modelData.action ?? ""
                closable: modelData.close !== undefined
                onActionPicked: modelData.pick()
                onClosed: modelData.close()
            }
        }
    }
}
