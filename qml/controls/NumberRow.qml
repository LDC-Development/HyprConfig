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

    // The list always has all of its numbers. When there are none yet, the first one that the user
    // gives counts for the others too, until they change those.
    function storeAt(index: int, number: real): var {
        const first = path.length > 0 && ControlUtil.partAt(option, path) === undefined
        return first ? ControlUtil.store(option, path, Array(node.maxItems).fill(number))
                     : ControlUtil.store(option, path.concat([index]), number)
    }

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
            canBeUnset: ControlUtil.canBeUnset(control.node)
            store: v => control.storeAt(index, v)
        }
    }
}
