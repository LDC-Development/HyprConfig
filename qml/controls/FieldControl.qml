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
    // Inside a group (#19): numbers get a spin box only, so the group stays small.
    property bool compact: false
    readonly property ValueSchema node: path.length > 0 ? option.schemaAt(path) : option.schema
    readonly property string kind: ControlUtil.controlKind(node)
    // Text, path, font, command and the summary hide a sensitive value themselves. The others
    // are covered whole until the user reveals them (ui-bridge.md §6.6).
    readonly property bool covered: option.sensitive && ["switch", "number", "choice", "color"].includes(kind)
    readonly property Component picked: {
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
    Component { id: compositeComp; CompositeSummary { option: loader.option; path: loader.path } }
}
