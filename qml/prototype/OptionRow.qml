pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "Util.js" as Util

// One option: name and explanation on the left, the control on the right. Small groups and lists
// of texts open right under it. An unsaved change shows a dot, a bold name, the old value and an
// undo button. Options the program fills in by itself get an "Automatic" box.
Item {
    id: row

    required property var option
    property var view: null
    // False in the welcome flow: there is no saved state yet, so no markers, "Before" or "Default".
    property bool showChanges: true

    readonly property bool wide: Util.isWide(option.schema)
    readonly property bool automatic: option.defaultFromTarget && option.effectiveSource === "FromTarget"
    readonly property bool showDefault: showChanges && option.scope === "" && option.resettable
                                        && option.differsFromDefault && !option.defaultFromTarget
    readonly property bool showBackToGlobal: option.scope !== "" && option.inScope && option.resettable
    readonly property string beforeText: {
        if (!showChanges || !option.isModified)
            return ""
        let before
        if (option.savedValue !== undefined)
            before = Util.formatValue(option, option.savedValue)
        else if (option.scope !== "" && option.scopes.indexOf("global") >= 0)
            before = qsTr("the global value")
        else if (option.defaultFromTarget)
            before = qsTr("automatic")
        else
            before = qsTr("the default, %1").arg(Util.formatValue(option, option.defaultValue))
        return qsTr("Before: %1").arg(before)
    }
    // Short notes under the explanation: condition, automatic value, scope and lock reasons.
    readonly property var notes: {
        const o = option
        const n = []
        if (o.disabled) {
            // The hint text is requested for schemas (x-when); without one, the names the
            // bridge gives in disabledBy.
            const hint = o.whenHint.length > 0 ? o.whenHint
                       : qsTr("Depends on %1.").arg(o.disabledBy.map(d => "“" + d.title + "”").join(", "))
            n.push({ text: hint + (o.isSet ? " " + qsTr("Its value is kept.") : "") })
        }
        if (automatic)
            n.push({ text: qsTr("Chosen by %1. Example: %2.").arg(o.target.title)
                               .arg(Util.formatValue(o, o.defaultValue)) })
        if (o.containsExecutes)
            n.push({ text: qsTr("Commands can only be changed in %1's own file. HyprConfig never edits them.")
                               .arg(o.target.title) })
        if (o.readOnly)
            n.push({ text: qsTr("Read only.") })
        if (o.scope !== "") {
            if (!o.inScope)
                n.push({ text: qsTr("Only has a global value. Pick “All monitors” to change it.") })
            else if (o.isSet)
                n.push({ text: qsTr("Own value for %1.").arg(o.scope), own: true })
            else if (o.effectiveSource === "FromGlobal")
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

    function flash() {
        flashAnimation.restart()
    }

    implicitHeight: body.implicitHeight + metrics.height
    Component.onCompleted: if (view) view.registerRow(option.key, row)
    Component.onDestruction: if (view) view.unregisterRow(option.key, row)

    FontMetrics { id: metrics }

    Rectangle {
        id: flashBackground
        anchors.fill: parent
        anchors.leftMargin: -8
        anchors.rightMargin: -8
        radius: 4
        color: row.palette.highlight
        opacity: 0
    }
    SequentialAnimation {
        id: flashAnimation
        NumberAnimation { target: flashBackground; property: "opacity"; to: 0.3; duration: 150 }
        PauseAnimation { duration: 700 }
        NumberAnimation { target: flashBackground; property: "opacity"; to: 0; duration: 700 }
    }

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
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: row.option.title
                    font.bold: row.showChanges && row.option.isModified

                    // Unsaved-change marker, in the margin left of the title. The undo button
                    // says the same thing to a screen reader.
                    PlainLabel {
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
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    visible: text.length > 0
                    opacity: 0.72
                    text: row.option.description
                }
                PlainLabel {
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
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        text: modelData.text
                        opacity: modelData.own ? 1 : 0.72
                        font.bold: modelData.own === true
                        color: modelData.own ? row.palette.highlight : row.palette.windowText
                    }
                }
            }

            // Small, flat buttons: Save stays the only strong button on the screen.
            ToolButton {
                id: undoButton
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
                Layout.alignment: row.rowAlignment
                visible: row.showDefault
                text: qsTr("Default")
                Accessible.name: qsTr("Reset %1 to the default value").arg(row.option.title)
                onClicked: row.option.reset()
                PlainToolTip {
                    visible: defaultButton.hovered
                    text: qsTr("Go back to the default value: %1")
                          .arg(Util.formatValue(row.option, row.option.defaultValue))
                }
            }
            ToolButton {
                Layout.alignment: row.rowAlignment
                visible: row.showBackToGlobal
                text: row.option.scopes.indexOf("global") >= 0 ? qsTr("Back to global") : qsTr("Default")
                Accessible.name: qsTr("Remove the value of %1 for %2").arg(row.option.title).arg(row.option.scope)
                onClicked: row.option.reset()
            }

            CheckBox {
                Layout.alignment: row.rowAlignment
                visible: row.option.defaultFromTarget && !row.wide
                enabled: row.option.editable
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

            FieldControl {
                id: inlineControl
                active: !row.wide
                visible: active
                enabled: !row.automatic
                opacity: row.option.disabled ? 0.55 : 1
                Layout.alignment: Qt.AlignRight | row.rowAlignment
                option: row.option
                view: row.view
            }
        }

        FieldControl {
            active: row.wide
            visible: active
            opacity: row.option.disabled ? 0.55 : 1
            Layout.fillWidth: true
            Layout.maximumWidth: metrics.averageCharacterWidth * 80
            Layout.leftMargin: metrics.averageCharacterWidth * 5
            option: row.option
            view: row.view
        }
    }
}
