import QtQuick
import QtQuick.Controls
import QtTest
import HyprConfig.Core
import HyprConfig.Controls

// What the controls show, whatever the value is: sensitive values stay hidden in every control,
// a value from the file is shown as it is, and a draft never outlives the value it was for.
Item {
    id: root
    width: 900
    height: 700

    Component { id: fieldComp; FieldControl {} }
    Component { id: rowComp; OptionRow { width: 860 } }
    // Takes the focus away from a control.
    TextField { id: elsewhere; y: 600 }

    TestCase {
        id: testCase
        name: "ControlValues"
        when: windowShown

        function make(id, node, saved) {
            const option = FakeBridge.makeOption(id, node, saved)
            verify(option !== null, "the core accepted the schema node of " + id)
            return option
        }
        function show(option) {
            const field = createTemporaryObject(fieldComp, root, { option: option })
            settle()
            return field
        }
        // Lets the window draw. A ComboBox changes its text again when it is drawn.
        function settle() {
            wait(30)
        }
        // Everything a user can read in an item: the visible texts, as they are drawn.
        function visibleText(item) {
            if (!item.visible)
                return ""
            let text = ""
            if (typeof item.displayText === "string")
                text = item.displayText
            else if (typeof item.text === "string")
                text = item.text
            for (let i = 0; i < item.children.length; ++i)
                text += " " + visibleText(item.children[i])
            return text
        }
        function type(field, text) {
            field.forceActiveFocus()
            keySequence("Ctrl+A")
            for (const c of text)
                keyClick(c)
        }
        function number(value, decimals) {
            return Number(value).toLocaleString(Qt.locale(), "f", decimals)
        }

        // ---- Sensitive values (ui-bridge.md §6.6) ----------------------------------------------

        function test_sensitiveIsHiddenInEveryControl_data() {
            return [
                { tag: "text", node: { type: "string", default: "" }, saved: "hunter2", secret: "hunter2" },
                { tag: "path", node: { type: "string", format: "path", default: "" }, saved: "/srv/hunter2", secret: "hunter2" },
                { tag: "font", node: { type: "string", format: "font-family", default: "" }, saved: "Hunter2 Sans", secret: "Hunter2" },
                { tag: "command", node: { type: "string", default: "", "x-executes": true }, saved: "run hunter2", secret: "hunter2" },
                { tag: "command list", node: { type: "array", items: { type: "string" }, maxItems: 5, default: [], "x-executes": true },
                  saved: ["run", "hunter2"], secret: "hunter2" },
                { tag: "color", node: { type: "string", format: "color", default: "#000000FF" }, saved: "#12AB34FF", secret: "12AB34" },
                { tag: "number", node: { type: "integer", minimum: 0, maximum: 9999, default: 0 }, saved: 7391, secret: number(7391, 0) },
                { tag: "radio choice", node: { type: "string", enum: ["a", "b"], "x-enumLabels": ["Alpha", "Bravo"], default: "a" },
                  saved: "b", secret: "Bravo" },
                { tag: "combo choice", node: { type: "string", enum: ["a", "b", "c", "d"],
                  "x-enumLabels": ["Alpha", "Bravo", "Charlie", "Delta"], default: "a" }, saved: "b", secret: "Bravo" },
                { tag: "switch", node: { type: "boolean", default: false }, saved: true, secret: "On" },
            ]
        }
        function test_sensitiveIsHiddenInEveryControl(data) {
            const node = Object.assign({ title: "Private", "x-sensitive": true }, data.node)
            const field = show(make("v.secret." + data.tag, node, data.saved))
            verify(visibleText(field).indexOf(data.secret) < 0, "hidden at first: " + visibleText(field))
            const reveal = findChild(field, "reveal")
            verify(reveal !== null && reveal.visible)
            mouseClick(reveal)
            tryVerify(() => visibleText(field).indexOf(data.secret) >= 0, 2000, "shown once revealed")
            tryVerify(() => reveal.width > 0 && reveal.x > 0)
            waitForRendering(field)
            mouseClick(reveal)
            tryVerify(() => visibleText(field).indexOf(data.secret) < 0, 2000, "hidden again")
        }

        // ---- Numbers from the file -------------------------------------------------------------

        function test_valueOutOfRangeIsShownAsItIs_data() {
            return [
                { tag: "above", saved: 150, key: Qt.Key_Down, fixed: 100 },
                { tag: "below", saved: -20, key: Qt.Key_Up, fixed: 0 },
            ]
        }
        function test_valueOutOfRangeIsShownAsItIs(data) {
            const option = make("v.range." + data.tag, { type: "integer", minimum: 0, maximum: 100, default: 50, title: "Size" }, data.saved)
            compare(option.invalid, true)
            const spin = findChild(show(option), "spin")
            compare(spin.displayText, number(data.saved, 0))
            option.set(40)
            compare(spin.displayText, number(40, 0))
            option.revert()
            compare(spin.displayText, number(data.saved, 0), "an undo brings the real value back")
            // Any change by the user leads to an allowed value.
            spin.forceActiveFocus()
            keyClick(data.key)
            compare(option.value, data.fixed)
            compare(option.invalid, false)
            compare(spin.from, 0)
            compare(spin.to, 100)
        }

        function test_numberShowsEveryDigit_data() {
            return [
                { tag: "no step", node: { type: "number", default: 1 }, saved: 2.25, text: number(2.25, 2) },
                { tag: "finer than the step", node: { type: "number", minimum: 0, maximum: 5, "x-step": 0.1, default: 1 },
                  saved: 0.125, text: number(0.125, 3) },
                { tag: "more digits than a spin box holds", node: { type: "number", default: 1 },
                  saved: 0.123456789, text: number(0.123456789, 9) },
                { tag: "larger than a spin box holds", node: { type: "integer", default: 1 }, saved: 5000000000, text: number(5000000000, 0) },
                { tag: "usual digits", node: { type: "number", minimum: 0, maximum: 1, "x-step": 0.05, default: 1 }, saved: 0.5, text: number(0.5, 2) },
            ]
        }
        function test_numberShowsEveryDigit(data) {
            const option = make("v.digits." + data.tag, Object.assign({ title: "Scale" }, data.node), data.saved)
            const spin = findChild(show(option), "spin")
            compare(spin.displayText, data.text)
            // Passing through the field changes nothing.
            spin.forceActiveFocus()
            elsewhere.forceActiveFocus()
            compare(option.isModified, false)
            compare(spin.displayText, data.text)
        }

        function test_realBoundsAreExact() {
            const option = make("v.bounds", { type: "number", minimum: 0.07, maximum: 0.29, "x-step": 0.01, default: 0.1, title: "Gap" })
            const spin = findChild(show(option), "spin")
            compare(spin.from, 7)
            compare(spin.to, 29)
        }

        function test_sliderStopsOnMultiplesOfTheStep() {
            const option = make("v.slider", { type: "integer", minimum: 1, maximum: 1000, "x-step": 50, default: 500, title: "Weight" }, 400)
            const field = show(option)
            const slider = findChild(field, "slider")
            slider.forceActiveFocus()
            keyClick(Qt.Key_Right)
            compare(option.value, 450)
            for (const [at, expected] of [[1, 1], [20, 1], [60, 50], [410, 400], [690, 700], [990, 1000], [1000, 1000]])
                compare(field.item.onStep(at), expected)
            // Dragging too: every place the handle can stop at is a multiple, or an end.
            mousePress(slider, slider.width / 2, slider.height / 2)
            for (let x = 4; x < slider.width; x += 9) {
                mouseMove(slider, x, slider.height / 2)
                verify(option.value % 50 === 0 || option.value === 1, "stopped at " + option.value)
            }
            mouseRelease(slider, slider.width - 1, slider.height / 2)
        }

        // ---- Drafts ----------------------------------------------------------------------------

        function drafts() {
            return [
                { tag: "text", node: { type: "string", maxLength: 6, default: "" }, saved: "old", good: "new", refused: "waytoolong" },
                { tag: "path", node: { type: "string", format: "path", maxLength: 6, default: "" }, saved: "/old", good: "/new", refused: "/way/too/long" },
                { tag: "font", node: { type: "string", format: "font-family", maxLength: 6, default: "" }, saved: "Qqold", good: "Qqnew", refused: "Qqwaytoolong" },
                { tag: "color", node: { type: "string", format: "color", "x-alpha": false, default: "#000000" }, saved: "#111111FF", good: "#222222", refused: "#12" },
            ]
        }
        // The item that is typed into, and the text it shows.
        function editor(field) {
            const combo = findChild(field, "combo")
            return combo ? { item: combo.contentItem, text: () => combo.contentItem.text } : { item: findChild(field, "field"), text: () => findChild(field, "field").text }
        }

        function test_typedTextIsStoredOnLeaving_data() { return drafts() }
        function test_typedTextIsStoredOnLeaving(data) {
            const option = make("v.leave." + data.tag, Object.assign({ title: "Name" }, data.node), data.saved)
            const edit = editor(show(option))
            type(edit.item, data.good)
            compare(option.isModified, false, "not while typing")
            elsewhere.forceActiveFocus()
            compare(option.isModified, true)
            verify(String(option.value).startsWith(data.good))
        }

        function test_fontThatIsNotInstalledIsShown() {
            const option = make("v.font.missing", { type: "string", format: "font-family", default: "", title: "Font" }, "Qq Not Installed")
            const combo = findChild(show(option), "combo")
            compare(combo.contentItem.text, "Qq Not Installed")
            // Passing through the field, or pressing Enter in it, must not store anything.
            combo.contentItem.forceActiveFocus()
            keyClick(Qt.Key_Return)
            settle()
            elsewhere.forceActiveFocus()
            settle()
            compare(option.isModified, false)
            compare(combo.contentItem.text, "Qq Not Installed")
            const installed = combo.textAt(0)
            option.set(installed)
            settle()
            compare(combo.contentItem.text, installed)
            compare(combo.currentIndex, 0)
            option.revert()
            settle()
            compare(combo.contentItem.text, "Qq Not Installed")
            compare(combo.currentIndex, -1)
            // Picking from the list stores the entry.
            combo.currentIndex = 1
            combo.activated(1)
            settle()
            compare(option.value, combo.textAt(1))
            compare(combo.contentItem.text, combo.textAt(1))
        }

        function test_escapeBringsTheValueBack_data() { return drafts() }
        function test_escapeBringsTheValueBack(data) {
            const option = make("v.escape." + data.tag, Object.assign({ title: "Name" }, data.node), data.saved)
            const field = show(option)
            const edit = editor(field)
            const before = edit.text()
            type(edit.item, data.refused)
            elsewhere.forceActiveFocus()
            settle()
            compare(option.isModified, false, "refused")
            compare(edit.text(), data.refused, "the draft stays")
            verify(field.item.error.length > 0)
            edit.item.forceActiveFocus()
            keyClick(Qt.Key_Escape)
            compare(edit.text(), before)
            compare(field.item.error, "")
            elsewhere.forceActiveFocus()
            compare(option.isModified, false)
        }

        function test_undoDropsARefusedDraft_data() { return drafts() }
        function test_undoDropsARefusedDraft(data) {
            const option = make("v.undo." + data.tag, Object.assign({ title: "Name" }, data.node), data.saved)
            const field = show(option)
            const edit = editor(field)
            const before = edit.text()
            type(edit.item, data.good)
            keyClick(Qt.Key_Return)
            compare(option.isModified, true)
            type(edit.item, data.refused)
            keyClick(Qt.Key_Return)
            settle()
            compare(edit.text(), data.refused)
            option.revert()
            settle()
            compare(edit.text(), before)
            compare(field.item.error, "")
        }

        function test_undoDropsADraftWhenTheValueStaysTheSame() {
            // Setting the default by hand and undoing it leaves the effective value as it was.
            const option = make("v.undo.same", { type: "string", maxLength: 6, default: "same", title: "Name" })
            const field = show(option)
            option.set("same")
            const edit = editor(field)
            type(edit.item, "waytoolong")
            keyClick(Qt.Key_Return)
            compare(edit.text(), "waytoolong")
            option.revert()
            compare(edit.text(), "same")
            compare(field.item.error, "")
        }

        // ---- Choices ---------------------------------------------------------------------------

        function test_pickingTheSameChoiceKeepsItsSpelling_data() {
            return [
                { tag: "radio", values: ["Shapes", "Text", "Icons"] },
                { tag: "combo", values: ["Shapes", "Text", "Icons", "None"] },
            ]
        }
        function test_pickingTheSameChoiceKeepsItsSpelling(data) {
            const option = make("v.same." + data.tag, {
                type: "string", enum: data.values, "x-enumLabels": data.values, "x-enumCaseInsensitive": true,
                default: "Shapes", title: "Style"
            }, "icons")
            const field = show(option)
            const pick = i => data.tag === "radio" ? mouseClick(findChild(field, "choice" + i)) : findChild(field, "combo").activated(i)
            pick(2)
            compare(option.value, "icons")
            compare(option.isModified, false)
            pick(1)
            compare(option.value, "Text")
            pick(2)
            compare(option.value, "Icons", "another choice is written as the schema spells it")
        }

        function test_pickingTheInheritedChoiceSetsIt() {
            const option = make("v.same.unset", { type: "string", enum: ["a", "b"], "x-enumLabels": ["A", "B"], default: "a", title: "Pick" })
            mouseClick(findChild(show(option), "choice0"))
            compare(option.value, "a", "a value equal to the inherited one is still a value of its own")
        }

        // ---- "Before" and other value texts ----------------------------------------------------

        function test_valueTexts_data() {
            const any = { "x-anyType": ["string", "array-of-string", "integer", "boolean"], maxItems: 5, default: "lock" }
            return [
                { tag: "number without a step", node: { type: "number", default: 1 }, value: 2.25, text: number(2.25, 2) },
                { tag: "number finer than its step", node: { type: "number", "x-step": 0.5, "x-unit": "px", default: 1 }, value: 1.125, text: number(1.125, 3) + " px" },
                { tag: "number with its step's digits", node: { type: "number", "x-step": 0.05, default: 1 }, value: 1, text: number(1, 2) },
                { tag: "text on a boolean", node: { type: "boolean", default: false }, value: "no", text: "“no”" },
                { tag: "number on a boolean", node: { type: "boolean", default: false }, value: 0, text: number(0, 0) },
                { tag: "boolean on text", node: { type: "string", default: "" }, value: true, text: "true" },
                { tag: "text on a number", node: { type: "integer", default: 1 }, value: "ten", text: "“ten”" },
                { tag: "text on a color", node: { type: "string", format: "color", default: "#000000FF" }, value: 5, text: number(5, 0) },
                { tag: "any type: text", node: any, value: "lock", text: "“lock”" },
                { tag: "any type: list", node: any, value: ["a", "b"], text: "2 items" },
                { tag: "any type: boolean", node: any, value: true, text: "On" },
                { tag: "any type: number", node: any, value: 3, text: number(3, 0) },
            ]
        }
        function test_valueTexts(data) {
            const option = make("v.text." + data.tag, Object.assign({ title: "Value" }, data.node), data.value)
            compare(ControlUtil.formatValue(option, option.value, null), data.text)
        }

        function test_countedTexts() {
            compare(ControlUtil.rawText(["a"]), "1 item")
            compare(ControlUtil.rawText(["a", "b", "c"]), "3 items")
            compare(ControlUtil.rawText({ a: 1 }), "1 field")
            compare(ControlUtil.rawText({ a: 1, b: 2, c: 3 }), "3 fields")
        }

        function test_beforeShowsTheRealValue() {
            const option = make("v.before", { type: "number", default: 1, title: "Scale" }, 2.25)
            const row = createTemporaryObject(rowComp, root, { option: option })
            option.set(3)
            compare(findChild(row, "before").text, "Before: " + number(2.25, 2))
        }

        function test_decimals() {
            compare(ControlUtil.decimalsFor(0.05), 2)
            compare(ControlUtil.decimalsFor(3), 0)
            compare(ControlUtil.decimalsFor(1e-7), 7)
            compare(ControlUtil.decimalsFor(1.5e-7), 8)
            compare(ControlUtil.decimalsFor(undefined), 0)
        }
    }
}
