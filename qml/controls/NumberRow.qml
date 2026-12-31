pragma ComponentBehavior: Bound

import QtQuick
import HyprConfig.Core

// A few numbers that belong together, such as a width and a height, next to each other. The
// description of the option says which one is which.
Row {
    id: control

    required property Option option
    property var path: []
    readonly property ValueSchema node: path.length > 0 ? option.schemaAt(path) : option.schema

    spacing: metrics.averageCharacterWidth

    FontMetrics { id: metrics }

    Repeater {
        model: control.node.maxItems

        NumberControl {
            required property int index

            objectName: "number"
            option: control.option
            path: control.path.concat([index])
            compact: true
        }
    }
}
