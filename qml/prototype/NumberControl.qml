import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "Util.js" as Util

// Integer or number option. With both bounds and a reasonable number of steps: a slider and a
// spin box. Otherwise only the spin box. The unit is a label next to it.
RowLayout {
    id: control

    required property var option
    readonly property var schema: option.schema
    readonly property bool isInt: option.kind === "int"
    readonly property real step: schema.step !== undefined ? schema.step : (isInt ? 1 : 0.1)
    readonly property int decimals: isInt ? 0 : Math.max(Util.decimalsFor(step), 1)
    readonly property real factor: Math.pow(10, decimals)
    readonly property bool hasBounds: schema.min !== undefined && schema.max !== undefined
    readonly property bool useSlider: hasBounds && (schema.max - schema.min) / step <= 500
    readonly property real current: Number(option.effectiveValue !== undefined ? option.effectiveValue : 0)

    spacing: 8
    enabled: option.editable

    function commit(v) {
        const rounded = isInt ? Math.round(v) : Math.round(v * factor) / factor
        option.set(rounded)
        slider.value = Qt.binding(() => control.current)
        spin.value = Qt.binding(() => Math.round(control.current * control.factor))
    }

    Slider {
        id: slider
        visible: control.useSlider
        Layout.preferredWidth: 170
        from: control.schema.min !== undefined ? control.schema.min : 0
        to: control.schema.max !== undefined ? control.schema.max : 1
        stepSize: control.step
        snapMode: Slider.SnapAlways
        value: control.current
        onMoved: control.commit(value)
    }

    SpinBox {
        id: spin
        Layout.preferredWidth: 128
        editable: true
        from: control.schema.min !== undefined ? Math.round(control.schema.min * control.factor) : -2147483647
        to: control.schema.max !== undefined ? Math.round(control.schema.max * control.factor) : 2147483647
        stepSize: Math.max(1, Math.round(control.step * control.factor))
        value: Math.round(control.current * control.factor)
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
        Layout.preferredWidth: 28
        text: Util.unitLabel(control.schema.unit)
        opacity: 0.8
    }
}
