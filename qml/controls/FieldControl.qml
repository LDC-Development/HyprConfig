pragma ComponentBehavior: Bound

import QtQuick
import HyprConfig.Core

// Picks the control for one schema node: the option itself (empty path) or a part of its value.
// The only place that maps a schema to a control (ControlUtil.controlKind). Adding an option to
// a schema never needs a change here (CLAUDE.md, QML rules).
Loader {
    id: loader

    required property Option option
    property var path: []
    // Inside a group or a list: numbers get a spin box only, so they stay small.
    property bool compact: false
    readonly property ValueSchema node: path.length > 0 ? option.schemaAt(path) : option.schema
    // A part of the user's file can have another type than its place needs. It is shown as it is and
    // never edited, as a whole value of the wrong type is (ui-bridge.md §6.6).
    readonly property var part: path.length > 0 ? Core.valueAt(option.effectiveValue, path) : undefined
    readonly property bool wrongType: node !== null && part !== undefined && !ControlUtil.fitsType(part, node)
    readonly property string kind: wrongType ? "wrong" : ControlUtil.controlKind(node)
    // Text, path, font and command hide a sensitive value themselves. The others are covered whole
    // until the user reveals them (ui-bridge.md §6.6).
    readonly property bool covered: option.sensitive && !["text", "path", "font", "command"].includes(kind)

    // The user wants to edit the items of this list, which have a page of their own.
    signal listRequested()
    readonly property Component picked: {
        switch (kind) {
        case "switch": return ControlUtil.canBeUnset(node) ? choiceComp : boolComp
        case "number": return numberComp
        case "choice": return choiceComp
        case "color": return colorComp
        case "path": return pathComp
        case "font": return fontComp
        case "command": return commandComp
        case "text": return textComp
        case "numbers": return numbersComp
        case "list": return path.length === 0 && ControlUtil.isComposite(node.items) ? listButtonComp : listComp
        case "group": return groupComp
        case "map": return mapComp
        case "any": return anyComp
        case "wrong": return wrongComp
        default: return null // a path that does not fit the schema draws nothing
        }
    }

    sourceComponent: covered ? coverComp : picked

    Component { id: coverComp; SensitiveCover { title: loader.option.title; field: loader.picked } }

    Component { id: boolComp; BoolControl { option: loader.option; path: loader.path } }
    Component { id: numberComp; NumberControl { option: loader.option; path: loader.path; compact: loader.compact } }
    Component { id: choiceComp; EnumControl { option: loader.option; path: loader.path } }
    Component { id: colorComp; ColorControl { option: loader.option; path: loader.path } }
    Component { id: pathComp; PathControl { option: loader.option; path: loader.path } }
    Component { id: fontComp; FontControl { option: loader.option; path: loader.path } }
    Component { id: commandComp; CommandControl { option: loader.option; path: loader.path } }
    Component { id: textComp; TextControl { option: loader.option; path: loader.path } }
    Component { id: numbersComp; NumberRow { option: loader.option; path: loader.path } }
    Component { id: listComp; ListControl { option: loader.option; path: loader.path } }
    Component { id: groupComp; GroupControl { option: loader.option; path: loader.path } }
    Component { id: mapComp; MapControl { option: loader.option; path: loader.path } }
    Component { id: anyComp; AnyControl { option: loader.option; path: loader.path } }
    Component {
        id: listButtonComp

        PlainButton {
            objectName: "openList"
            text: loader.node.containsExecutes && !loader.option.isSet
                  ? qsTr("Show %n item(s) ›", "", count) : qsTr("Edit %n item(s) ›", "", count)
            Accessible.name: qsTr("Edit the items of %1").arg(loader.option.title)
            onClicked: loader.listRequested()

            readonly property int count: ControlUtil.isList(loader.option.effectiveValue)
                                         ? loader.option.effectiveValue.length : 0
        }
    }
    Component {
        id: wrongComp

        PlainLabel {
            objectName: "wrongTypeValue"
            text: loader.option.sensitive ? ControlUtil.hiddenText : JSON.stringify(loader.part)
            font.family: "monospace"
        }
    }
}
