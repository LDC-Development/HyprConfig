import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "Util.js" as Util

// One option: name and explanation on the left, the control on the right. Small groups and lists
// of texts open right under it. An unsaved change shows a dot, a bold name, the old value and an
// undo button.
Item {
    id: row

    required property var option
    property var view: null
    // False in the welcome flow: there is no saved state yet, so no markers, "Before" or "Default".
    property bool showChanges: true

    readonly property bool wide: option.kind === "group" || option.kind === "stringList"
    readonly property bool showDefault: showChanges && option.scope === "" && option.editable
                                        && option.differsFromDefault && !option.containsExecutes
    readonly property bool showBackToGlobal: option.scope !== "" && option.inScope && option.isSet
                                             && option.editable && !option.containsExecutes
    readonly property string beforeText: {
        if (!showChanges || !option.isModified)
            return ""
        let before
        if (option.savedValue !== undefined)
            before = Util.formatValue(option, option.savedValue)
        else if (option.scope !== "" && option.scopes.indexOf("global") >= 0)
            before = qsTr("the global value")
        else
            before = qsTr("the default, %1").arg(Util.formatValue(option, option.defaultValue))
        return qsTr("Before: %1").arg(before)
    }
    // Controls taller than one line (radio buttons) line up with the title instead of the middle.
    readonly property bool tallControl: inlineControl.item !== null && inlineControl.item.implicitHeight > 48
    readonly property int rowAlignment: tallControl ? Qt.AlignTop : Qt.AlignVCenter
    // Short notes under the explanation: condition, scope and lock reasons.
    readonly property var notes: {
        const o = option
        const n = []
        if (o.disabled && o.whenHint.length > 0)
            n.push({ text: o.whenHint + (o.isSet ? " " + qsTr("Its value is kept.") : "") })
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
            else if (o.effectiveSource === "global")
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

    function controlFor(kind) {
        switch (kind) {
        case "bool": return boolComp
        case "int":
        case "number": return numberComp
        case "enum": return enumComp
        case "color": return colorComp
        case "path": return pathComp
        case "font": return fontComp
        case "command": return commandComp
        case "groupList": return groupListComp
        default: return textComp
        }
    }
    function flash() {
        flashAnimation.restart()
    }

    implicitHeight: body.implicitHeight + 20
    Component.onCompleted: if (view) view.registerRow(option.key, row)
    Component.onDestruction: if (view) view.unregisterRow(option.key, row)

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
            spacing: 10

            ColumnLayout {
                Layout.fillWidth: true
                Layout.leftMargin: 20
                Layout.alignment: row.rowAlignment
                spacing: 2
                opacity: row.option.disabled ? 0.55 : 1

                PlainLabel {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: row.option.title
                    font.bold: row.showChanges && row.option.isModified

                    // Unsaved-change marker, in the margin left of the title.
                    PlainLabel {
                        anchors.right: parent.left
                        anchors.rightMargin: 8
                        anchors.verticalCenter: parent.verticalCenter
                        visible: row.showChanges && row.option.isModified
                        text: "●"
                        color: row.palette.highlight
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

            ToolButton {
                Layout.alignment: row.rowAlignment
                visible: row.showChanges && row.option.isModified
                text: "↺"
                font.pixelSize: 18
                ToolTip.visible: hovered
                ToolTip.delay: 400
                ToolTip.text: qsTr("Undo this change")
                onClicked: row.option.revert()
            }
            Button {
                Layout.alignment: row.rowAlignment
                visible: row.showDefault
                text: qsTr("Default")
                ToolTip.visible: hovered
                ToolTip.delay: 400
                ToolTip.text: qsTr("Go back to the default value: %1")
                              .arg(Util.formatValue(row.option, row.option.defaultValue))
                onClicked: row.option.reset()
            }
            Button {
                Layout.alignment: row.rowAlignment
                visible: row.showBackToGlobal
                text: row.option.scopes.indexOf("global") >= 0 ? qsTr("Back to global") : qsTr("Default")
                onClicked: row.option.reset()
            }

            Loader {
                id: inlineControl
                active: !row.wide
                visible: active
                opacity: row.option.disabled ? 0.55 : 1
                Layout.alignment: Qt.AlignRight | row.rowAlignment
                sourceComponent: row.controlFor(row.option.kind)
            }
        }

        Loader {
            active: row.wide
            visible: active
            opacity: row.option.disabled ? 0.55 : 1
            Layout.fillWidth: true
            Layout.maximumWidth: 640
            Layout.leftMargin: 40
            sourceComponent: row.option.kind === "group" ? groupComp : stringListComp
        }
    }

    Component { id: boolComp; BoolControl { option: row.option } }
    Component { id: numberComp; NumberControl { option: row.option } }
    Component { id: enumComp; EnumControl { option: row.option } }
    Component { id: colorComp; ColorControl { option: row.option } }
    Component { id: pathComp; PathControl { option: row.option } }
    Component { id: fontComp; FontControl { option: row.option } }
    Component { id: commandComp; CommandControl { option: row.option } }
    Component { id: textComp; TextControl { option: row.option } }
    Component { id: groupListComp; GroupListButton { option: row.option; view: row.view } }
    Component { id: groupComp; GroupControl { option: row.option } }
    Component { id: stringListComp; StringListControl { option: row.option } }
}
