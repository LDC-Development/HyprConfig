import QtQuick
import QtTest
import HyprConfig.Core
import HyprConfig.Controls

// The controls for booleans, numbers, choices, text, colors and commands, each with an option
// built by the fake bridge from a schema node. The fake validates with the real core checks.
Item {
    id: root
    width: 800
    height: 600

    Component { id: boolComp; BoolControl {} }
    Component { id: numberComp; NumberControl {} }
    Component { id: enumComp; EnumControl {} }
    Component { id: textComp; TextControl {} }
    Component { id: colorComp; ColorControl {} }
    Component { id: commandComp; CommandControl {} }
    Component { id: pathComp; PathControl {} }

    TestCase {
        id: testCase
        name: "ScalarControls"
        when: windowShown

        function make(id, node, saved) {
            const option = FakeBridge.makeOption(id, node, saved)
            verify(option !== null, "the core accepted the schema node of " + id)
            return option
        }

        // ---- Boolean -------------------------------------------------------------------------

        function test_boolToggles() {
            const option = make("t.bool.toggle", { type: "boolean", default: false, title: "Flag" })
            const control = createTemporaryObject(boolComp, root, { option: option })
            compare(control.checked, false)
            compare(option.isSet, false)
            mouseClick(control)
            compare(option.value, true)
            compare(option.isModified, true)
            compare(control.checked, true)
            compare(control.text, "On")
        }

        function test_boolReadOnlyIsDisabled() {
            const option = make("t.bool.ro", { type: "boolean", default: true, title: "Locked", readOnly: true })
            const control = createTemporaryObject(boolComp, root, { option: option })
            compare(control.enabled, false)
            compare(option.set(false).ok, false)
            compare(option.set(false).issues[0].code, Issue.ReadOnly)
        }

        function test_boolDisabledWhileBusy() {
            const option = make("t.bool.busy", { type: "boolean", default: true, title: "Busy" })
            const control = createTemporaryObject(boolComp, root, { option: option })
            compare(control.enabled, true)
            FakeBridge.setBusy(true)
            compare(control.enabled, false)
            compare(option.set(false).issues[0].code, Issue.Busy)
            FakeBridge.setBusy(false)
            compare(control.enabled, true)
        }

        // ---- Numbers -------------------------------------------------------------------------

        function test_integerWithBoundsHasSlider() {
            const option = make("t.int.bounded", {
                type: "integer", minimum: 0, maximum: 100, "x-step": 5, "x-unit": "px",
                default: 20, title: "Size"
            })
            const control = createTemporaryObject(numberComp, root, { option: option })
            compare(control.useSlider, true)
            const spin = findChild(control, "spin")
            compare(spin.from, 0)
            compare(spin.to, 100)
            compare(spin.value, 20)
            compare(spin.stepSize, 5)
            control.commit(45)
            compare(option.value, 45)
            compare(spin.value, 45)
        }

        function test_integerOutOfRangeIsRefused() {
            const option = make("t.int.range", {
                type: "integer", minimum: 0, maximum: 10, default: 5, title: "Small"
            })
            const control = createTemporaryObject(numberComp, root, { option: option })
            control.commit(50)
            compare(option.isSet, false, "the core refused 50")
            compare(control.error, "This value is above the maximum.")
            compare(findChild(control, "spin").value, 5, "the spin box shows the kept value")
            control.commit(7)
            compare(option.value, 7)
            compare(control.error, "")
        }

        function test_numberUsesStepDecimals() {
            const option = make("t.num.step", {
                type: "number", minimum: 0.05, maximum: 1, "x-step": 0.05, default: 0.3, title: "Share"
            })
            const control = createTemporaryObject(numberComp, root, { option: option })
            compare(control.decimals, 2)
            compare(findChild(control, "spin").value, 30)
            control.commit(0.45)
            compare(option.value, 0.45)
        }

        function test_numberWithoutBoundsHasNoSlider() {
            const option = make("t.num.free", { type: "number", default: 1.5, title: "Free" })
            const control = createTemporaryObject(numberComp, root, { option: option })
            compare(control.useSlider, false)
            compare(findChild(control, "spin").from, -2147483647)
        }

        // With Enter, and by leaving the field.
        function test_typedNumbers_data() {
            return [
                { tag: "whole", node: { type: "integer", minimum: 0, maximum: 99, default: 7 }, typed: "42", value: 42 },
                { tag: "with a point", node: { type: "number", minimum: 0, maximum: 1, "x-step": 0.05, default: 0.3 }, typed: "0.45", value: 0.45 },
                { tag: "out of bounds", node: { type: "integer", minimum: 0, maximum: 50, default: 7 }, typed: "80", value: 50 },
            ]
        }
        function test_typedNumbers(data) {
            for (const key of [Qt.Key_Return, Qt.Key_Tab]) {
                const option = make("t.num.typed." + data.tag + key, Object.assign({ title: "Typed" }, data.node))
                const control = createTemporaryObject(numberComp, root, { option: option })
                const text = findChild(control, "spin").contentItem
                text.forceActiveFocus()
                text.selectAll()
                for (const letter of data.typed)
                    keyClick(letter)
                keyClick(key)
                compare(option.value, data.value)
            }
        }

        function test_exclusiveBoundsRoundInward() {
            const option = make("t.int.excl", {
                type: "integer", exclusiveMinimum: 0, exclusiveMaximum: 10, default: 5, title: "Inside"
            })
            const control = createTemporaryObject(numberComp, root, { option: option })
            const spin = findChild(control, "spin")
            compare(spin.from, 1)
            compare(spin.to, 9)
        }

        // ---- Choices -------------------------------------------------------------------------

        function test_fewChoicesAreRadioButtons() {
            const option = make("t.enum.radio", {
                type: "string", enum: ["top", "bottom", "left"],
                "x-enumLabels": ["Top", "Bottom", "Left"], default: "top", title: "Edge"
            })
            const control = createTemporaryObject(enumComp, root, { option: option })
            compare(control.useRadios, true)
            const second = findChild(control, "choice1")
            verify(second !== null)
            compare(second.checked, false)
            mouseClick(second)
            compare(option.value, "bottom")
            compare(findChild(control, "choice1").checked, true)
        }

        function test_manyChoicesAreComboBox() {
            const option = make("t.enum.combo", {
                type: "integer", enum: [0, 1, 2, 3], "x-enumLabels": ["Off", "Low", "Mid", "High"],
                default: 1, title: "Level"
            })
            const control = createTemporaryObject(enumComp, root, { option: option })
            compare(control.useRadios, false)
            const combo = findChild(control, "combo")
            compare(combo.currentIndex, 1)
            combo.activated(3)
            compare(option.value, 3)
            compare(combo.currentIndex, 3)
        }

        function test_caseInsensitiveValueShowsItsChoice() {
            const option = make("t.enum.case", {
                type: "string", enum: ["Shapes", "Text", "Icons"],
                "x-enumLabels": ["Shapes", "Text", "Icons"], "x-enumCaseInsensitive": true,
                default: "Shapes", title: "Style"
            }, "icons")
            const control = createTemporaryObject(enumComp, root, { option: option })
            compare(control.currentIndex, 2)
            compare(option.value, "icons", "the spelling read is kept")
        }

        // ---- Text ----------------------------------------------------------------------------

        function test_textIsSubmittedWhenEditingEnds() {
            const option = make("t.text.edit", { type: "string", maxLength: 16, default: "", title: "Name" })
            const control = createTemporaryObject(textComp, root, { option: option })
            const field = findChild(control, "field")
            field.text = "hello"
            field.editingFinished()
            compare(option.value, "hello")
        }

        function test_refusedTextStaysWithTheReason() {
            const option = make("t.text.long", { type: "string", maxLength: 4, default: "ab", title: "Code" })
            const control = createTemporaryObject(textComp, root, { option: option })
            const field = findChild(control, "field")
            field.text = "abcdef"
            field.editingFinished()
            compare(option.isSet, false, "the core refused a text over maxLength")
            compare(field.text, "abcdef", "what the user typed stays")
            compare(control.error, "This text is too long.")
            field.forceActiveFocus()
            keyClick(Qt.Key_Escape)
            compare(field.text, "ab")
            compare(control.error, "")
        }

        function test_maxLengthCountsCharactersNotUtf16() {
            // Two emoji are 2 characters but 4 UTF-16 units: the core counts characters.
            const option = make("t.text.emoji", { type: "string", maxLength: 2, default: "", title: "Emoji" })
            const control = createTemporaryObject(textComp, root, { option: option })
            const field = findChild(control, "field")
            field.text = "😀😀"
            field.editingFinished()
            compare(option.value, "😀😀")
        }

        function test_sensitiveTextIsMaskedUntilRevealed() {
            const option = make("t.text.secret", {
                type: "string", default: "", title: "Token", "x-sensitive": true
            }, "s3cret")
            const control = createTemporaryObject(textComp, root, { option: option })
            const field = findChild(control, "field")
            compare(field.echoMode, TextInput.Password)
            const reveal = findChild(control, "reveal")
            verify(reveal.visible)
            mouseClick(reveal)
            compare(field.echoMode, TextInput.Normal)
        }

        // ---- Colors --------------------------------------------------------------------------

        function test_colorWithoutAlphaTakesRgb() {
            const option = make("t.color.rgb", {
                type: "string", format: "color", "x-alpha": false, default: "#33CCFF", title: "Accent"
            })
            const control = createTemporaryObject(colorComp, root, { option: option })
            const field = findChild(control, "field")
            field.text = "ff0000"
            field.editingFinished()
            compare(option.value, "#FF0000FF", "typed #RRGGBB is stored opaque, as #RRGGBBAA")
            compare(field.text, "#FF0000")
        }

        function test_badColorIsRefused() {
            const option = make("t.color.bad", { type: "string", format: "color", default: "#000000FF", title: "Ink" })
            const control = createTemporaryObject(colorComp, root, { option: option })
            const field = findChild(control, "field")
            field.text = "#12"
            field.editingFinished()
            compare(option.isSet, false)
            compare(control.error, "This value does not have the expected form.")
        }

        function test_swatchConvertsAlphaLast() {
            const option = make("t.color.swatch", { type: "string", format: "color", default: "#FF000080", title: "Glass" })
            const control = createTemporaryObject(colorComp, root, { option: option })
            const swatch = findChild(control, "swatchColor")
            fuzzyCompare(swatch.color.r, 1, 0.01)
            fuzzyCompare(swatch.color.g, 0, 0.01)
            fuzzyCompare(swatch.color.a, 0x80 / 255, 0.01)
            compare(Core.fromColor(swatch.color, true), "#FF000080")
            compare(Core.fromColor(swatch.color, false), "#FF0000FF")
        }

        // ---- Commands and paths --------------------------------------------------------------

        function test_commandIsShownReadOnly() {
            const option = make("t.command", {
                type: "array", items: { type: "string" }, maxItems: 10,
                default: ["loginctl", "lock-session"], title: "Lock command", "x-executes": true
            })
            const control = createTemporaryObject(commandComp, root, { option: option })
            const field = findChild(control, "field")
            compare(field.readOnly, true)
            compare(field.text, "loginctl lock-session")
            compare(option.lockReason, Option.Command)
            compare(option.set(["rm"]).issues[0].code, Issue.Command)
        }

        function test_pathIsTextThatTheCoreChecks() {
            const option = make("t.path", { type: "string", format: "path", default: "~/Pictures", title: "Folder" })
            const control = createTemporaryObject(pathComp, root, { option: option })
            const field = findChild(control, "field")
            field.text = "/tmp/walls"
            field.editingFinished()
            compare(option.value, "/tmp/walls")
            compare(ControlUtil.localPath("file:///home/user/My%20Pictures"), "/home/user/My Pictures")
        }
    }
}
