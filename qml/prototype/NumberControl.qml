import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "Util.js" as Util

// Integer or number. With both bounds and at most 500 steps: a slider and a spin box. Otherwise
// only the spin box. The unit follows in a column of fixed width, so spin boxes line up.
RowLayout {
    id: control

    required property var option
    property var path: []
    property bool compact: false
    readonly property var node: (path.length > 0 ? Util.schemaAt(option.schema, path) : option.schema) || ({})
    readonly property var current: Util.valueAt(option.effectiveValue, path)
    readonly property bool isInt: node.kind === "Integer"
    readonly property real step: node.step !== undefined ? node.step : (isInt ? 1 : 0.1)
    readonly property int decimals: isInt ? 0 : Math.max(Util.decimalsFor(step), 1)
    readonly property real factor: Math.pow(10, decimals)
    readonly property bool hasBounds: node.minimum !== undefined && node.maximum !== undefined
    readonly property bool useSlider: !compact && hasBounds && (node.maximum - node.minimum) / step <= 500
    readonly property real shown: Number(current !== undefined ? current : (node.minimum !== undefined ? node.minimum : 0))
    readonly property string accessibleName: path.length > 0 ? option.title + ", " + node.title : option.title

    function commit(v) {
        const rounded = isInt ? Math.round(v) : Math.round(v * factor) / factor
        if (path.length > 0)
            option.setAt(path, rounded)
        else
            option.set(rounded)
        slider.value = Qt.binding(() => control.shown)
        spin.value = Qt.binding(() => Math.round(control.shown * control.factor))
    }

    spacing: metrics.averageCharacterWidth
    enabled: option.editable && node.readOnly !== true

    FontMetrics { id: metrics }

    Slider {
        id: slider
        visible: control.useSlider
        Layout.preferredWidth: metrics.averageCharacterWidth * 22
        from: control.node.minimum !== undefined ? control.node.minimum : 0
        to: control.node.maximum !== undefined ? control.node.maximum : 1
        stepSize: control.step
        snapMode: Slider.SnapAlways
        value: control.shown
        Accessible.name: control.accessibleName
        onMoved: control.commit(value)
    }

    SpinBox {
        id: spin
        Layout.preferredWidth: metrics.averageCharacterWidth * 16
        editable: true
        from: control.node.minimum !== undefined ? Math.round(control.node.minimum * control.factor) : -2147483647
        to: control.node.maximum !== undefined ? Math.round(control.node.maximum * control.factor) : 2147483647
        stepSize: Math.max(1, Math.round(control.step * control.factor))
        value: Math.round(control.shown * control.factor)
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
        text: Util.unitLabel(control.node.unit)
        opacity: 0.8
    }
}
