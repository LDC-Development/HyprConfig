import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprConfig.Core

// Integer or number. With both bounds and at most 500 steps between them: a slider and a spin
// box. Otherwise only the spin box. The unit follows in a column of fixed width, so spin boxes
// line up. The core checks every value (ui-bridge.md §6.7); a refused one goes back and the
// reason shows under the control.
//
// The spin box always shows the value as it is. A value from the user's file can be outside the
// bounds or have more digits than the step, and showing another number would hide that (§6.6).
ColumnLayout {
    id: control

    required property Option option
    property var path: []
    // Inside a group or a list: only the spin box, so they stay small.
    property bool compact: false
    // Stores a new number. A group with four equal sides stores it in all of them.
    property var store: v => path.length > 0 ? option.setAt(path, v) : option.set(v)
    readonly property ValueSchema node: path.length > 0 ? option.schemaAt(path) : option.schema
    readonly property var current: ControlUtil.partOf(option.effectiveValue, path, node)
    readonly property bool isInt: node !== null && node.kind === ValueSchema.Integer
    readonly property real step: node && node.step !== undefined ? node.step : (isInt ? 1 : 0.1)
    // A SpinBox holds 32-bit integers, and its values are the real values times `factor`.
    readonly property int spinLimit: 2147483647
    // Digits after the decimal point: enough for the step, the bounds and the current value, at
    // most 6, and never so many that one of them no longer fits in the SpinBox.
    readonly property int decimals: {
        if (isInt || !node)
            return 0
        const numbers = [node.minimum, node.maximum, current].filter(n => typeof n === "number")
        let digits = Math.max(1, ControlUtil.decimalsFor(step), ...numbers.map(n => ControlUtil.decimalsFor(n)))
        digits = Math.min(digits, 6)
        const largest = Math.max(1, ...numbers.map(n => Math.abs(n)))
        while (digits > 0 && largest * Math.pow(10, digits) > spinLimit)
            --digits
        return digits
    }
    readonly property real factor: Math.pow(10, decimals)
    // Bounds rounded inward to allowed values: an exclusive bound itself is not allowed.
    readonly property var low: {
        if (!node || node.minimum === undefined)
            return undefined
        const scaled = toScaled(node.minimum)
        return node.minimumExclusive ? Math.floor(scaled) + 1 : Math.ceil(scaled)
    }
    readonly property var high: {
        if (!node || node.maximum === undefined)
            return undefined
        const scaled = toScaled(node.maximum)
        return node.maximumExclusive ? Math.ceil(scaled) - 1 : Math.floor(scaled)
    }
    readonly property bool useSlider: !compact && low !== undefined && high !== undefined
                                      && (high - low) / (step * factor) <= 500
    // What the control shows: the current value, or the lowest allowed one when there is none.
    readonly property real shown: Number(current !== undefined ? current : (low !== undefined ? low / factor : 0))
    readonly property int shownScaled: clampSpin(shown * factor)
    property string accessibleName: ControlUtil.partName(option, path)
    readonly property bool modified: option.isModified
    property string error: ""

    // A bound times `factor`, without the noise of binary fractions: 0.07 * 100 is
    // 7.000000000000001, which must not round up to 8.
    function toScaled(bound: real): real {
        const scaled = bound * factor
        const whole = Math.round(scaled)
        return Math.abs(scaled - whole) <= 1e-9 * Math.max(1, Math.abs(scaled)) ? whole : scaled
    }
    function clampSpin(v: real): int {
        return Math.max(-spinLimit, Math.min(spinLimit, Math.round(v)))
    }
    // The nearest allowed value, both times `factor`.
    function intoBounds(scaled: real): real {
        if (low !== undefined && scaled < low)
            return low
        return high !== undefined && scaled > high ? high : scaled
    }
    // The nearest multiple of the step, or the bound when that is closer to the end: a weight of
    // 1 to 1000 in steps of 50 gives 1, 50, 100, … 1000. A Slider alone counts from its start.
    function onStep(v: real): real {
        return intoBounds(Math.round(Math.round(v / step) * step * factor)) / factor
    }
    // The range takes in a current value outside the bounds, or the SpinBox would show the bound.
    function spinValue(): int {
        // Read the range, so the value is set again after it changes: a SpinBox forgets a value
        // that did not fit.
        return Math.max(spin.from, Math.min(spin.to, shownScaled))
    }
    function commit(v: real): void {
        const rounded = isInt ? Math.round(v) : Math.round(v * factor) / factor
        error = ControlUtil.issueText(option, store(rounded).issues)
        slider.value = Qt.binding(() => control.shown)
        spin.value = Qt.binding(() => control.spinValue())
    }

    onCurrentChanged: error = ""
    onModifiedChanged: if (!modified) error = ""

    spacing: 2
    enabled: option.editable && !option.target.busy && node !== null && !node.readOnly && !node.executes

    FontMetrics { id: metrics }

    RowLayout {
        Layout.alignment: Qt.AlignRight
        spacing: metrics.averageCharacterWidth

        Slider {
            id: slider
            objectName: "slider"
            visible: control.useSlider
            Layout.preferredWidth: metrics.averageCharacterWidth * 22
            from: control.low !== undefined ? control.low / control.factor : 0
            to: control.high !== undefined ? control.high / control.factor : 1
            stepSize: control.step
            value: control.shown
            Accessible.name: control.accessibleName
            onMoved: control.commit(control.onStep(value))
        }

        SpinBox {
            id: spin
            objectName: "spin"
            Layout.preferredWidth: metrics.averageCharacterWidth * 16
            editable: true
            from: control.low !== undefined ? Math.min(control.clampSpin(control.low), control.shownScaled) : -control.spinLimit
            to: control.high !== undefined ? Math.max(control.clampSpin(control.high), control.shownScaled) : control.spinLimit
            stepSize: Math.max(1, Math.round(control.step * control.factor))
            value: control.spinValue()
            Accessible.name: control.accessibleName
            validator: RegularExpressionValidator { regularExpression: /-?[0-9.,\s]*/ }
            // A new function whenever these change, so the text is made again even when the
            // SpinBox's own integer stays the same.
            textFromValue: {
                const factor = control.factor
                const decimals = control.decimals
                const shown = control.shown
                const shownScaled = control.shownScaled
                // The current value with all its digits; any other number with the usual ones.
                return (v, locale) => v === shownScaled ? ControlUtil.numberText(shown, decimals)
                                                        : Number(v / factor).toLocaleString(locale, "f", decimals)
            }
            valueFromText: function(text, locale) {
                const typed = ControlUtil.numberFrom(text)
                return typed === undefined ? value : control.clampSpin(typed * control.factor)
            }
            // From outside the bounds, any change goes to an allowed value.
            onValueModified: control.commit(control.intoBounds(value) / control.factor)

            // Our own, so typing is the same in every style. That of KDE stores the number with each
            // key and writes it again in the field, and nobody can type 0.5 there.
            contentItem: TextField {
                z: 2
                text: spin.displayText
                font: spin.font
                background: null
                leftPadding: 0
                rightPadding: 0
                topPadding: 0
                bottomPadding: 0
                horizontalAlignment: Qt.AlignHCenter
                verticalAlignment: Qt.AlignVCenter
                hoverEnabled: false // the spin box looks at that
                validator: spin.validator
                inputMethodHints: spin.inputMethodHints
                // It has the focus, so a screen reader reads it and not the spin box.
                Accessible.name: spin.Accessible.name
            }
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
