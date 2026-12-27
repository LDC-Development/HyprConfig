pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprConfig.Core

// One option (docs/ui-design.md): name and explanation on the left, the control on the right.
// An unsaved change shows a dot, a bold name, the old value and an undo button. Notes under the
// explanation say why an option is greyed out, locked, inherited or invalid. Everything comes
// from the bridge; no rule is worked out here (ui-bridge.md §1, principle 1).
Item {
    id: row

    required property Option option
    // False in the welcome flow: there is no saved state yet, so no markers, "Before" or "Default".
    property bool showChanges: true

    readonly property string scopeMonitor: option.target.scopeMonitor
    readonly property bool automatic: option.defaultFromTarget && option.effectiveSource === Option.FromTarget
    // The whole value has the wrong type: show it as text, never edit it (ui-bridge.md §6.6).
    readonly property bool wrongTypeAtRoot: option.problems.some(p => p.code === Issue.WrongType && p.path.length === 0)
    readonly property bool differsFromDefault: option.isSet && !ControlUtil.same(option.value, option.defaultValue)
    readonly property bool showDefault: showChanges && scopeMonitor === "" && option.resettable
                                        && differsFromDefault && !option.defaultFromTarget
    readonly property bool showBackToGlobal: scopeMonitor !== "" && option.inScope && option.resettable
    readonly property string beforeText: showChanges && option.isModified
                                         ? qsTr("Before: %1").arg(ControlUtil.valueText(option, scopeMonitor, option.savedValue))
                                         : ""
    // Short notes under the explanation. `own` marks the note that says this monitor has its own
    // value, which stands out.
    readonly property var notes: {
        const o = option
        const n = []
        if (o.disabled) {
            // Array.from: the bridge may hand the list as a sequence, not a JavaScript array.
            const names = Array.from(o.disabledBy, d => "“" + d.title + "”")
            n.push({ text: qsTr("Depends on %1.").arg(names.join(", ")) + (o.isSet ? " " + qsTr("Its value is kept.") : "") })
        }
        if (automatic)
            n.push({ text: qsTr("Chosen by %1. Example: %2.").arg(o.target.title)
                               .arg(ControlUtil.formatValue(o, o.defaultValue, null)) })
        if (o.schema.containsExecutes)
            n.push({ text: qsTr("Commands can only be changed in %1's own file. HyprConfig never edits them.")
                               .arg(o.target.title) })
        else if (o.lockReason === Option.ReadOnly)
            n.push({ text: qsTr("Read only.") })
        if (o.deprecated)
            n.push({ text: o.deprecationMessage.length > 0 ? o.deprecationMessage : qsTr("No longer recommended.") })
        for (const p of o.problems)
            n.push({ text: qsTr("The value in the file is not valid: %1").arg(p.message), problem: true })
        if (scopeMonitor !== "") {
            if (!o.inScope)
                n.push({ text: qsTr("Only has a global value. Pick “All monitors” to change it.") })
            else if (o.isSet)
                n.push({ text: qsTr("Own value for %1.").arg(scopeMonitor), own: true })
            else if (o.effectiveSource === Option.FromGlobal)
                n.push({ text: qsTr("Uses the global value.") })
            else
                n.push({ text: qsTr("Uses the default value.") })
        } else if (!o.inScope) {
            n.push({ text: qsTr("Only set per monitor. Pick a monitor above to change it.") })
        } else if (o.overriddenOn.length > 0) {
            n.push({ text: qsTr("Has its own value on %1.").arg(o.overriddenOn.join(", ")) })
        }
        return n
    }
    // Controls taller than one line (radio buttons) line up with the title instead of the middle.
    readonly property bool tallControl: inlineControl.implicitHeight > metrics.height * 2.5
    readonly property int rowAlignment: tallControl ? Qt.AlignTop : Qt.AlignVCenter
    // Groups, maps and lists of short values go under the option (docs/ui-design.md §4.5).
    readonly property bool wide: ControlUtil.isWide(option.schema)

    // The user wants to edit the items of this list, which have a page of their own.
    signal listRequested()

    implicitHeight: body.implicitHeight + metrics.height
    Accessible.role: Accessible.Grouping
    Accessible.name: option.title

    FontMetrics { id: metrics }

    ColumnLayout {
        id: body
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        spacing: 8

        RowLayout {
            Layout.fillWidth: true
            spacing: metrics.averageCharacterWidth

            ColumnLayout {
                Layout.fillWidth: true
                Layout.leftMargin: metrics.averageCharacterWidth * 3
                Layout.alignment: row.rowAlignment
                spacing: 2
                opacity: row.option.disabled ? 0.55 : 1

                PlainLabel {
                    objectName: "title"
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: row.option.title
                    font.bold: row.showChanges && row.option.isModified

                    // Unsaved-change marker, in the margin left of the title. The undo button
                    // says the same thing to a screen reader.
                    PlainLabel {
                        objectName: "modifiedMarker"
                        anchors.right: parent.left
                        anchors.rightMargin: metrics.averageCharacterWidth
                        anchors.verticalCenter: parent.verticalCenter
                        visible: row.showChanges && row.option.isModified
                        text: "●"
                        color: row.palette.highlight
                        Accessible.ignored: true
                    }
                }
                PlainLabel {
                    objectName: "description"
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    visible: text.length > 0
                    opacity: 0.72
                    text: row.option.description
                }
                PlainLabel {
                    objectName: "before"
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    visible: text.length > 0
                    opacity: 0.72
                    text: row.beforeText
                }
                Repeater {
                    model: row.notes

                    PlainLabel {
                        required property var modelData
                        objectName: "note"
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        text: modelData.text
                        opacity: modelData.own || modelData.problem ? 1 : 0.72
                        font.bold: modelData.own === true
                        color: modelData.problem ? "#da4453"
                             : modelData.own ? row.palette.highlight : row.palette.windowText
                    }
                }
            }

            // Small, flat buttons: Save stays the only strong button on the screen.
            ToolButton {
                id: undoButton
                objectName: "undo"
                Layout.alignment: row.rowAlignment
                visible: row.showChanges && row.option.isModified
                text: "↺"
                font.pointSize: metrics.font.pointSize * 1.3
                Accessible.name: qsTr("Undo the change to %1").arg(row.option.title)
                onClicked: row.option.revert()
                PlainToolTip {
                    visible: undoButton.hovered
                    text: qsTr("Undo this change")
                }
            }
            ToolButton {
                id: defaultButton
                objectName: "default"
                Layout.alignment: row.rowAlignment
                visible: row.showDefault || (row.wrongTypeAtRoot && row.option.resettable)
                text: qsTr("Default")
                Accessible.name: qsTr("Reset %1 to the default value").arg(row.option.title)
                onClicked: row.option.reset()
                PlainToolTip {
                    visible: defaultButton.hovered
                    text: qsTr("Go back to the default value: %1")
                          .arg(ControlUtil.formatValue(row.option, row.option.defaultValue, null))
                }
            }
            ToolButton {
                objectName: "backToGlobal"
                Layout.alignment: row.rowAlignment
                visible: row.showBackToGlobal
                text: row.option.scopes.indexOf("global") >= 0 ? qsTr("Back to global") : qsTr("Default")
                Accessible.name: qsTr("Remove the value of %1 for %2").arg(row.option.title).arg(row.scopeMonitor)
                onClicked: row.option.reset()
            }

            CheckBox {
                objectName: "automatic"
                Layout.alignment: row.rowAlignment
                visible: row.option.defaultFromTarget
                enabled: row.option.editable && !row.option.target.busy
                text: qsTr("Automatic")
                checked: row.automatic
                Accessible.name: qsTr("Let %1 choose %2").arg(row.option.target.title).arg(row.option.title)
                onToggled: {
                    if (checked)
                        row.option.reset()
                    else
                        row.option.set(row.option.defaultValue)
                    checked = Qt.binding(() => row.automatic)
                }
            }

            // A value of the wrong type is shown as it was read, never edited.
            PlainLabel {
                objectName: "wrongTypeValue"
                Layout.alignment: Qt.AlignRight | row.rowAlignment
                visible: row.wrongTypeAtRoot
                text: !row.wrongTypeAtRoot ? "" : row.option.sensitive ? ControlUtil.hiddenText : JSON.stringify(row.option.value)
                font.family: "monospace"
            }

            FieldControl {
                id: inlineControl
                objectName: "control"
                active: !row.wrongTypeAtRoot && !row.wide
                visible: active
                enabled: !row.automatic
                opacity: row.option.disabled ? 0.55 : 1
                Layout.alignment: Qt.AlignRight | row.rowAlignment
                option: row.option
                onListRequested: row.listRequested()
            }
        }

        FieldControl {
            objectName: "wideControl"
            Layout.fillWidth: true
            Layout.leftMargin: metrics.averageCharacterWidth * 5
            // The value that a program picks by itself is not there to be edited.
            active: !row.wrongTypeAtRoot && row.wide && !row.automatic
            visible: active
            opacity: row.option.disabled ? 0.55 : 1
            option: row.option
        }
    }
}
