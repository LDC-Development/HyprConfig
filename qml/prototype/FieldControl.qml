pragma ComponentBehavior: Bound

import QtQuick
import "Util.js" as Util

// Picks the control for one schema node: the option itself (empty path) or a part of its value
// (a field of a group, a field of a list item). The only place that maps a schema to a control.
Loader {
    id: field

    required property var option
    property var path: []
    property var view: null
    // Inside a group: numbers get a spin box only, so the group stays small.
    property bool compact: false
    readonly property var node: path.length > 0 ? Util.schemaAt(option.schema, path) : option.schema

    sourceComponent: {
        // A path that does not fit the schema draws nothing (e.g. for a moment while a list
        // sub-page switches to another list).
        if (!node)
            return null
        switch (Util.controlKind(node)) {
        case "switch": return boolComp
        case "number": return numberComp
        case "choice": return choiceComp
        case "color": return colorComp
        case "path": return pathComp
        case "font": return fontComp
        case "command": return commandComp
        case "group": return groupComp
        case "stringList": return stringListComp
        case "groupList": return groupListComp
        default: return textComp
        }
    }

    Component { id: boolComp; BoolControl { option: field.option; path: field.path } }
    Component { id: numberComp; NumberControl { option: field.option; path: field.path; compact: field.compact } }
    Component { id: choiceComp; EnumControl { option: field.option; path: field.path } }
    Component { id: colorComp; ColorControl { option: field.option; path: field.path } }
    Component { id: pathComp; PathControl { option: field.option; path: field.path } }
    Component { id: fontComp; FontControl { option: field.option; path: field.path } }
    Component { id: commandComp; CommandControl { option: field.option; path: field.path } }
    Component { id: textComp; TextControl { option: field.option; path: field.path } }
    Component { id: groupComp; GroupControl { option: field.option; path: field.path } }
    Component { id: stringListComp; StringListControl { option: field.option; path: field.path } }
    Component { id: groupListComp; GroupListButton { option: field.option; view: field.view } }
}
