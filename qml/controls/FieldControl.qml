pragma ComponentBehavior: Bound

import QtQuick
import HyprConfig.Core

// Picks the control for one schema node: the option itself (empty path) or a part of its value.
// The only place that maps a schema to a control (ControlUtil.controlKind). Adding an option to
// a schema never needs a change here (CLAUDE.md, QML rules).
Loader {
    id: field

    required property Option option
    property var path: []
    // Inside a group (#19): numbers get a spin box only, so the group stays small.
    property bool compact: false
    readonly property ValueSchema node: path.length > 0 ? option.schemaAt(path) : option.schema
    readonly property string kind: ControlUtil.controlKind(node)

    sourceComponent: {
        switch (kind) {
        case "switch": return boolComp
        case "number": return numberComp
        case "choice": return choiceComp
        case "color": return colorComp
        case "path": return pathComp
        case "font": return fontComp
        case "command": return commandComp
        case "text": return textComp
        case "composite": return compositeComp
        default: return null // a path that does not fit the schema draws nothing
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
    Component { id: compositeComp; CompositeSummary { option: field.option; path: field.path } }
}
