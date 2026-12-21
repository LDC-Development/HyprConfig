import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprConfig.Core

// Integer or number. With both bounds and at most 500 steps between them: a slider and a spin
// box. Otherwise only the spin box. The unit follows in a column of fixed width, so spin boxes
// line up. The core checks every value (ui-bridge.md §6.7); a refused one goes back and the
// reason shows under the control.
ColumnLayout {
    id: control

    required property Option option
    property var path: []
    // Inside a group (#19): only the spin box, so the group stays small.
    property bool compact: false
    readonly property ValueSchema node: path.length > 0 ? option.schemaAt(path) : option.schema
    readonly property var current: Core.valueAt(option.effectiveValue, path)
    readonly property bool isInt: node !== null && node.kind === ValueSchema.Integer
    readonly property real step: node && node.step !== undefined ? node.step : (isInt ? 1 : 0.1)
    readonly property int decimals: isInt ? 0 : Math.max(ControlUtil.decimalsFor(step), 1)
    readonly property real factor: Math.pow(10, decimals)
    // A SpinBox holds 32-bit integers, and its values are the real values times `factor`.
    readonly property int spinLimit: 2147483647
    // Bounds rounded inward to allowed values: an exclusive bound itself is not allowed.
    readonly property var low: {
        if (!node || node.minimum === undefined)
            return undefined
        const scaled = node.minimum * factor
        return node.minimumExclusive ? Math.floor(scaled) + 1 : Math.ceil(scaled)
    }
    readonly property var high: {
        if (!node || node.maximum === undefined)
            return undefined
        const scaled = node.maximum * factor
        return node.maximumExclusive ? Math.ceil(scaled) - 1 : Math.floor(scaled)
    }
    readonly property bool useSlider: !compact && low !== undefined && high !== undefined
                                      && (high - low) / (step * factor) <= 500
    // What the control shows: the current value, or the lowest allowed one when there is none.
    readonly property real shown: Number(current !== undefined ? current : (low !== undefined ? low / factor : 0))
    readonly property string accessibleName: path.length > 0 && node ? option.title + ", " + node.title : option.title
    property string error: ""

    function clampSpin(v: real): int {
        return Math.max(-spinLimit, Math.min(spinLimit, Math.round(v)))
    }
    function commit(v: real): void {
        const rounded = isInt ? Math.round(v) : Math.round(v * factor) / factor
        const result = path.length > 0 ? option.setAt(path, rounded) : option.set(rounded)
        error = result.ok ? "" : result.issues[0].message
        slider.value = Qt.binding(() => control.shown)
        spin.value = Qt.binding(() => control.clampSpin(control.shown * control.factor))
    }

    spacing: 2
    enabled: option.editable && !option.target.busy && node !== null && !node.readOnly && !node.executes

    FontMetrics { id: metrics }

    RowLayout {
        Layout.alignment: Qt.AlignRight
        spacing: metrics.averageCharacterWidth

        Slider {
            id: slider
            visible: control.useSlider
            Layout.preferredWidth: metrics.averageCharacterWidth * 22
            from: control.low !== undefined ? control.low / control.factor : 0
            to: control.high !== undefined ? control.high / control.factor : 1
            stepSize: control.step
            snapMode: Slider.SnapAlways
            value: control.shown
            Accessible.name: control.accessibleName
            onMoved: control.commit(value)
        }

        SpinBox {
            id: spin
            objectName: "spin"
            Layout.preferredWidth: metrics.averageCharacterWidth * 16
            editable: true
            from: control.low !== undefined ? control.clampSpin(control.low) : -control.spinLimit
            to: control.high !== undefined ? control.clampSpin(control.high) : control.spinLimit
            stepSize: Math.max(1, Math.round(control.step * control.factor))
            value: control.clampSpin(control.shown * control.factor)
            Accessible.name: control.accessibleName
            validator: RegularExpressionValidator { regularExpression: /-?[0-9.,\s]*/ }
            textFromValue: function(v, locale) {
                return Number(v / control.factor).toLocaleString(locale, "f", control.decimals)
            }
            valueFromText: function(text, locale) {
                try {
                    return Math.round(Number.fromLocaleString(locale, text) * control.factor)
                } catch (e) {
                    return value
                }
            }
            onValueModified: control.commit(value / control.factor)
        }

        // Always takes its width, so spin boxes line up whether they have a unit or not.
        PlainLabel {
            Layout.preferredWidth: metrics.averageCharacterWidth * 4
            text: control.node ? ControlUtil.unitLabel(control.node.unit) : ""
            opacity: 0.8
        }
    }

    FieldError {
        Layout.alignment: Qt.AlignRight
        Layout.maximumWidth: metrics.averageCharacterWidth * 44
        text: control.error
    }
}
