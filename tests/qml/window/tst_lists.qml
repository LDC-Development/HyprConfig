import QtQuick
import QtQuick.Controls
import QtTest
import HyprConfig.Core
import HyprConfig.Controls
import HyprConfig.Window

// Groups, lists, maps and values of several types in the main window (docs/ui-design.md §4.5). Every
// test writes the schema of its option and gets a new target for it, with a real file (bench.h).
Item {
    id: root
    // As in Main.qml, in characters: the machine of the CI has no fonts, and there they are wider.
    width: metrics.averageCharacterWidth * 150
    height: metrics.height * 42

    FontMetrics { id: metrics }
    Component { id: mainComp; MainView { anchors.fill: parent } }

    WindowTestCase {
        id: testCase
        name: "Lists"
        stage: root

        readonly property var side: ({ type: "integer", minimum: 0, default: 0, "x-unit": "px" })
        readonly property var sides: ({
            type: "object", title: "Gaps", default: { top: 5, right: 5, bottom: 5, left: 5 },
            properties: {
                top: Object.assign({ title: "Top" }, side), right: Object.assign({ title: "Right" }, side),
                bottom: Object.assign({ title: "Bottom" }, side), left: Object.assign({ title: "Left" }, side),
            },
            "x-order": ["top", "right", "bottom", "left"], required: ["top", "right", "bottom", "left"],
        })
        readonly property var gradient: ({
            type: "object", title: "Border",
            properties: {
                colors: { type: "array", title: "Colors", items: { type: "string", format: "color", default: "#FFFFFFFF" },
                          minItems: 1, maxItems: 3, "x-ordered": true },
                angle: { type: "integer", title: "Angle", description: "Direction of the gradient.", default: 0, minimum: 0, maximum: 360 },
            },
            "x-order": ["colors", "angle"], required: ["colors"], default: { colors: ["#112233FF"], angle: 45 },
        })
        readonly property var words: ({
            type: "array", title: "Hidden", items: { type: "string", format: "identifier", title: "Item name" },
            maxItems: 4, uniqueItems: true, default: [],
        })
        readonly property var entries: ({
            type: "array", title: "Entries", description: "What the bar shows.", maxItems: 6, "x-ordered": true, "x-itemKey": "id",
            items: {
                type: "object",
                properties: {
                    id: { type: "string", title: "Item", enum: ["logo", "clock", "spacer", "tray"],
                          "x-enumLabels": ["Logo", "Clock", "Spacer", "System tray"], default: "spacer" },
                    enabled: { type: "boolean", title: "Shown", default: true },
                },
                "x-order": ["id", "enabled"], required: ["id"],
            },
            default: [{ id: "logo" }, { id: "spacer" }, { id: "clock" }, { id: "spacer" }],
        })
        readonly property var axes: ({
            type: "object", title: "Axes", propertyNames: { minLength: 4, maxLength: 4 },
            additionalProperties: { type: "number", title: "Value", default: 0 }, maxProperties: 3, default: { ROND: 25, wght: 400 },
        })

        // The window with an option of this schema. Its file has `value`, or nothing.
        function show(node, value) {
            const target = Bench.targetFor(node, value === undefined ? "" : JSON.stringify({ value: value, other: 1 }))
            const view = createTemporaryObject(mainComp, root, { targets: [target] })
            verify(view !== null)
            settle()
            return view
        }
        function optionOf(view) { return view.currentTarget.option("the.option") }
        function press(item, name, index) {
            const items = shown(item, name)
            verify(items.length > (index ?? 0), "there is a " + name)
            mouseClick(items[index ?? 0])
            settle()
        }
        // Types a text in a field in place of the one there, and leaves the field with Enter.
        function type(field, text) {
            field.forceActiveFocus()
            field.selectAll()
            for (const letter of text)
                keyClick(letter)
            keyClick(Qt.Key_Return)
            settle()
        }
        function step(spin, times) {
            for (let i = 0; i < times; ++i)
                spin.increase()
            spin.valueModified()
            settle()
        }
        function field(view, title) {
            const row = shown(view, "groupField").find(f => texts(f, "fieldName")[0] === title)
            verify(row, "there is a field " + title)
            return row
        }
        function save(view) {
            verify(view.currentTarget.save().ok)
            tryCompare(view.currentTarget, "busy", false)
            verify(!view.currentTarget.hasUnsavedChanges)
            return JSON.parse(view.currentTarget.content())
        }
        function names(view) { return texts(view, "itemName").join(" | ") }
        function openList(view) {
            press(view, "openList")
            compare(shown(view, "listPage").length, 1)
        }

        // ---- Groups --------------------------------------------------------------------------

        function test_groupFields() {
            const view = show(gradient, { colors: ["#112233FF"], angle: 45, speed: 3 })
            const option = optionOf(view)
            compare(texts(view, "fieldName"), ["Colors", "Angle"])
            compare(texts(view, "fieldDescription"), ["Direction of the gradient."])
            const spin = shown(field(view, "Angle"), "spin")[0]
            compare(spin.value, 45)
            compare(spin.Accessible.name, "Border, Angle")
            step(spin, 5)
            compare(option.value.angle, 50)
            // The field that the schema does not know is still in the file.
            compare(save(view), { value: { colors: ["#112233FF"], angle: 50, speed: 3 }, other: 1 })
        }

        function test_listInAGroup() {
            const view = show(gradient)
            const option = optionOf(view)
            const colors = () => Array.from(option.effectiveValue.colors)
            compare(shown(view, "listRow").length, 1)
            verify(!shown(view, "remove")[0].enabled, "there has to be one")
            press(view, "addItem")
            compare(colors(), ["#112233FF", "#FFFFFFFF"], "a new one starts with the default of the schema")
            const code = shown(shown(view, "listRow")[1], "field")[0]
            compare(code.Accessible.name, "Border, Colors, item 2")
            type(code, "#00ff99")
            compare(colors(), ["#112233FF", "#00FF99FF"])
            press(view, "addItem")
            verify(!shown(view, "addItem")[0].enabled)
            compare(texts(view, "listFull"), ["There can be at most 3 items."])
            compare(option.value.angle, 45, "the other field is as it was")
        }

        function test_twoColumnsWhenTheyFit() {
            const view = show(gradient)
            const top = title => field(view, title).mapToItem(root, 0, 0).y
            compare(top("Colors"), top("Angle"))
            shrink(view, 80)
            verify(top("Angle") > top("Colors") + shown(view, "listRow")[0].height, "one under the other")
        }
        // The text under a small control is as wide as the column, not as the control.
        function test_textsInTwoColumns() {
            const on = title => ({ type: "boolean", title: title, default: true, description: "A long text about it. ".repeat(8) })
            const wide = { type: "string", title: "Kind", enum: ["a", "b", "c", "d"], default: "a",
                           "x-enumLabels": ["One of the kinds", "Another one", "The third", "The last"] }
            const view = show({ type: "object", title: "Device", default: { left: true }, required: ["left"],
                                properties: { left: on("Left"), right: on("Right"), kind: wide, more: on("More"),
                                              speed: { type: "integer", title: "Speed", default: 1 } },
                                "x-order": ["left", "right", "kind", "more", "speed"] })
            const edges = title => {
                const item = title === "Kind" ? shown(field(view, title), "combo")[0] : shown(field(view, title), "fieldDescription")[0]
                return [item.mapToItem(root, 0, 0).x, item.mapToItem(root, item.width, 0).x].map(Math.round)
            }
            compare(field(view, "Left").mapToItem(root, 0, 0).y, field(view, "Right").mapToItem(root, 0, 0).y)
            compare(edges("Left"), edges("Kind"), "the first column")
            verify(edges("Right")[0] > edges("Left")[1], "the second one starts after it")
            compare(edges("Right"), edges("More"))
            // Without a text, and narrower than the column.
            fuzzyCompare(shown(field(view, "Speed"), "spin")[0].mapToItem(root, 0, 0).x, edges("Kind")[0], 1)
        }
        function shrink(view, characters) {
            view.anchors.fill = undefined
            view.width = metrics.averageCharacterWidth * characters
            view.height = metrics.height * 42
            settle()
        }

        // The window can be as small as 100 characters (Main.qml), and nothing may end outside it.
        function test_fitsTheSmallestWindow_data() {
            return [
                { tag: "gradient", node: gradient },
                { tag: "sides", node: sides, value: { top: 1, right: 2, bottom: 3, left: 4 } },
                { tag: "texts", node: words, value: ["one"], add: "addItem" },
                { tag: "list page", node: entries, open: true },
                { tag: "new item", node: rules, open: true, add: "addItem" },
                { tag: "map", node: axes, add: "addEntry" },
                { tag: "map of several types", node: gameMode, add: "addEntry" },
                { tag: "fields without a value", node: optional, value: { size: [1, 2], text: "a", color: "#112233FF" } },
            ]
        }
        function test_fitsTheSmallestWindow(data) {
            const view = show(data.node, data.value)
            shrink(view, 100)
            if (data.open)
                openList(view)
            if (data.add)
                press(view, data.add)
            let count = 0
            for (const name of ["field", "spin", "remove", "answer", "answerChoice", "typeBox", "entryName", "sameSides", "clearField", "combo"]) {
                for (const item of shown(view, name)) {
                    ++count
                    const right = item.mapToItem(view, item.width, 0).x
                    verify(right <= view.width, name + " ends at " + right + " of " + view.width)
                }
            }
            verify(count > 0)
        }

        // ---- Fields that only count sometimes ------------------------------------------------

        readonly property var shortcuts: ({
            type: "array", title: "Shortcuts", maxItems: 5, "x-itemKey": "keys", default: [],
            items: {
                type: "object",
                properties: {
                    keys: { type: "string", title: "Keys", minLength: 1 },
                    action: { type: "string", title: "Action", enum: ["close", "move", "float", "quit"],
                              "x-enumLabels": ["Close", "Move", "Float", "Quit"], default: "close" },
                    direction: { type: "string", title: "Direction", enum: ["left", "right"], "x-enumLabels": ["Left", "Right"],
                                 default: "left", "x-when": { field: "action", equals: "move" } },
                    far: { type: "boolean", title: "Far", "x-when": { field: "direction", equals: "right" } },
                    on: { type: "boolean", title: "On top", default: false, "x-when": { field: "action", in: ["float", "move"] } },
                },
                "x-order": ["keys", "action", "direction", "far", "on"], required: ["keys"],
            },
        })
        function pickAction(view, index) {
            shown(field(view, "Action"), "combo")[0].activated(index)
            settle()
        }

        function test_onlyTheFieldsThatCount() {
            const view = show(shortcuts, [{ keys: "Q", action: "close", direction: "right" }, { keys: "W", action: "move" }])
            const option = optionOf(view)
            openList(view)
            compare(texts(view, "fieldName"), ["Keys", "Action", "Keys", "Action", "Direction", "On top"])
            pickAction(view, 1)
            // What the file had for a field that did not count is still there, and counts again. The one
            // that depends on it too.
            compare(texts(shown(view, "listRow")[0], "fieldName"), ["Keys", "Action", "Direction", "Far", "On top"])
            verify(shown(field(view, "Direction"), "choice1")[0].checked, "right, as in the file")
            pickAction(view, 3)
            compare(texts(shown(view, "listRow")[0], "fieldName"), ["Keys", "Action"])
            compare(save(view).value, [{ keys: "Q", action: "quit", direction: "right" }, { keys: "W", action: "move" }])
        }

        function test_hiddenFieldsTakeNoRoom() {
            const view = show({ type: "object", title: "Rule", default: { kind: "a" }, "x-order": ["kind", "size"], required: ["kind"],
                                properties: { kind: { type: "string", title: "Kind", enum: ["a", "b"], "x-enumLabels": ["First", "Second"] },
                                              size: { type: "integer", title: "A name that is longer than the other one",
                                                      "x-when": { field: "kind", equals: "b" } } } })
            const start = () => shown(view, "choice0")[0].mapToItem(root, 0, 0).x
            const before = start()
            compare(count(view, "spin"), 0, "its control is not made")
            mouseClick(shown(view, "choice1")[0])
            settle()
            compare(count(view, "spin"), 1)
            verify(start() > before + metrics.averageCharacterWidth * 10)
        }
        // Also the ones that the user cannot see.
        function count(item, name) {
            return Array.from(item.children).reduce((sum, child) => sum + count(child, name), item.objectName === name ? 1 : 0)
        }

        // Another action must not make the rows again, or the user would lose their place.
        function test_theRowsStayWhenOthersCount() {
            const view = show(shortcuts, [{ keys: "Q", action: "close" }])
            openList(view)
            const row = field(view, "Action")
            const combo = shown(row, "combo")[0]
            combo.forceActiveFocus(Qt.TabFocusReason)
            pickAction(view, 1)
            compare(field(view, "Action"), row)
            compare(shown(row, "combo")[0], combo)
            verify(combo.visualFocus)
            // A field that comes back works like before.
            pickAction(view, 0)
            pickAction(view, 1)
            mouseClick(shown(field(view, "Direction"), "choice1")[0])
            settle()
            compare(optionOf(view).value, [{ keys: "Q", action: "move", direction: "right" }])
        }

        function test_reviewOfFieldsThatCount() {
            const view = show(shortcuts, [{ keys: "Q", action: "move", direction: "left" }])
            const option = optionOf(view)
            verify(option.setAt([0, "direction"], "right").ok)
            verify(option.setAt([0, "far"], true).ok)
            compare(changes(view), ["Q, Direction:  Left  →  Right", "Q, Far:  not set  →  On"])
            verify(option.setAt([0, "action"], "float").ok)
            compare(changes(view), ["Q, Action:  Move  →  Float"], "the direction means nothing now")
            compare(ControlUtil.formatValue(option, option.value[0], option.schema.items), "Keys: “Q”; Action: Float")
        }

        // ---- Fields without a value ----------------------------------------------------------

        // No field has a default, and none is needed. So only the program knows what happens without it.
        readonly property var optional: ({
            type: "object", title: "Rule", default: {},
            properties: {
                float: { type: "boolean", title: "Float" },
                kind: { type: "string", title: "Kind", enum: ["a", "b"], "x-enumLabels": ["First", "Second"] },
                opacity: { type: "number", title: "Opacity", minimum: 0, maximum: 1, "x-step": 0.05 },
                scale: { type: "number", title: "Scale", minimum: 0.5, maximum: 3, "x-step": 0.25 },
                speed: { type: "number", title: "Speed", minimum: -1, maximum: 1, "x-step": 0.05 },
                size: { type: "array", title: "Size", items: { type: "integer", minimum: 1, maximum: 9999 }, minItems: 2, maxItems: 2 },
                text: { type: "string", title: "Text" },
                match: { type: "string", title: "Match", minLength: 1 },
                color: { type: "string", title: "Color", format: "color" },
                folder: { type: "string", title: "Folder", format: "path", minLength: 1 },
                always: { type: "integer", title: "Always", default: 3 },
            },
            "x-order": ["float", "kind", "opacity", "scale", "speed", "size", "text", "match", "color", "folder", "always"],
        })
        // Empties a text field, and leaves it with Enter.
        function erase(field) {
            field.forceActiveFocus()
            field.selectAll()
            keyClick(Qt.Key_Delete)
            keyClick(Qt.Key_Return)
            settle()
        }
        function numbersIn(row) { return shown(row, "spin").map(s => s.contentItem.text) }
        // What the number fields say while they are empty.
        function hintsIn(row) { return shown(row, "spin").map(s => s.contentItem.placeholderText) }

        function test_nothingLooksSetWhenItIsNot() {
            const view = show(optional)
            const option = optionOf(view)
            compare(shown(field(view, "Float"), "combo")[0].currentText, "Not set")
            compare(shown(field(view, "Kind"), "combo")[0].currentText, "Not set")
            for (const title of ["Opacity", "Scale", "Speed", "Size"]) {
                const row = field(view, title)
                compare(numbersIn(row).join(""), "", title)
                compare(hintsIn(row), title === "Size" ? ["Not set", "Not set"] : ["Not set"])
                compare(shown(row, "spin")[0].Accessible.description, "Not set")
            }
            for (const title of ["Text", "Match", "Color", "Folder"])
                compare(shown(field(view, title), "field")[0].placeholderText, "Not set", title)
            // The one with a default shows it.
            compare(numbersIn(field(view, "Always")), ["3"])
            compare(hintsIn(field(view, "Always")), [""])
            verify(!option.isModified, "looking changes nothing")
        }

        // On or off, and other choices, have an entry for it.
        function test_choicesWithoutAValue_data() {
            return [{ tag: "Float", name: "float", first: true, second: false }, { tag: "Kind", name: "kind", first: "a", second: "b" }]
        }
        function test_choicesWithoutAValue(data) {
            const view = show(optional)
            const option = optionOf(view)
            const combo = shown(field(view, data.tag), "combo")[0]
            compare(shown(field(view, data.tag), "clearField"), [])
            const pick = index => { combo.activated(index); settle() }
            pick(0)
            verify(!option.isModified, "it was not set before either")
            pick(1)
            compare(option.value, { [data.name]: data.first })
            pick(2)
            compare(option.value, { [data.name]: data.second })
            compare(combo.currentIndex, 2)
            pick(0)
            compare(option.value, {})
            compare(combo.currentText, "Not set")
        }

        function test_numbersWithoutAValue_data() {
            return [
                // The first step goes to 0, or to the closest number that is allowed.
                { tag: "Opacity", name: "opacity", first: 0, second: 0.05, typed: "0.9", number: 0.9, highest: 1 },
                { tag: "Scale", name: "scale", first: 0.5, second: 0.75, typed: "2", number: 2, highest: 3 },
                { tag: "Speed", name: "speed", first: 0, second: 0.05, typed: "-1", number: -1, highest: 1 },
            ]
        }
        function test_numbersWithoutAValue(data) {
            const view = show(optional)
            const option = optionOf(view)
            const row = field(view, data.tag)
            const spin = shown(row, "spin")[0]
            const clear = shown(row, "clearField")[0]
            verify(!clear.enabled && clear.opacity === 0 && clear.Accessible.ignored, "nothing to clear")
            step(spin, 1)
            compare(option.value, { [data.name]: data.first })
            compare(hintsIn(row), [""])
            step(spin, 1)
            compare(option.value[data.name], data.second)
            verify(clear.enabled && clear.opacity === 1 && !clear.Accessible.ignored)
            compare(clear.Accessible.name, "Clear Rule, " + data.tag)
            mouseClick(clear)
            settle()
            compare(option.value, {})
            verify(!spin.contentItem.activeFocus, "a field with the focus does not say that it is not set")
            compare(numbersIn(row), [""])
            compare(hintsIn(row), ["Not set"])
            type(spin.contentItem, data.typed)
            compare(option.value, { [data.name]: data.number })
            // The second time, the highest one is already there. The next first step is as before.
            type(spin.contentItem, "99")
            type(spin.contentItem, "99")
            compare(option.value, { [data.name]: data.highest })
            mouseClick(clear)
            settle()
            step(spin, 1)
            compare(option.value, { [data.name]: data.first })
            // Leaving an empty field changes nothing.
            mouseClick(clear)
            spin.contentItem.forceActiveFocus()
            keyClick(Qt.Key_Return)
            keyClick(Qt.Key_Tab)
            settle()
            compare(option.value, {})
        }

        // The list has all of its numbers or is not there.
        function test_rowOfNumbersWithoutAValue() {
            const view = show(optional)
            const option = optionOf(view)
            const row = field(view, "Size")
            type(shown(row, "spin")[0].contentItem, "800")
            compare(option.value, { size: [800, 800] })
            type(shown(row, "spin")[1].contentItem, "600")
            compare(option.value, { size: [800, 600] })
            compare(shown(row, "clearField").length, 1, "one for both")
            press(row, "clearField")
            compare(option.value, {})
            compare(numbersIn(row), ["", ""])
        }

        function test_textsWithoutAValue() {
            const view = show(optional)
            const option = optionOf(view)
            const input = title => shown(field(view, title), "field")[0]
            for (const [title, name, text, value] of [["Match", "match", "a", "a"], ["Folder", "folder", "b", "b"], ["Color", "color", "#112233", "#112233FF"]]) {
                type(input(title), text)
                compare(option.value, { [name]: value })
                erase(input(title))
                compare(option.value, {}, title + ": the schema takes no empty text there, so it means none")
                compare(texts(field(view, title), "fieldError"), [])
                compare(input(title).placeholderText, "Not set")
            }
            // Here an empty text is a value of its own.
            type(input("Text"), "a")
            erase(input("Text"))
            compare(option.value, { text: "" })
            compare(input("Text").placeholderText, "Empty")
            press(field(view, "Text"), "clearField")
            compare(option.value, {})
            compare(input("Text").placeholderText, "Not set")
        }

        function test_clearingFromTheKeyboard() {
            const view = show(optional, { opacity: 0.5 })
            const row = field(view, "Opacity")
            shown(row, "clearField")[0].forceActiveFocus(Qt.TabFocusReason)
            keyClick(Qt.Key_Space)
            settle()
            compare(optionOf(view).value, {})
            verify(shown(row, "spin")[0].contentItem.activeFocus, "the focus stays in the row")
        }

        // One that the group needs, or that has a default, is never without a value.
        function test_onlyOptionalFieldsCanBeCleared() {
            const node = { type: "object", title: "Rule", default: { name: "a" }, "x-order": ["name", "after", "note"], required: ["name"],
                           properties: { name: { type: "string", title: "Name" }, after: { type: "integer", title: "After", default: 1 }, note: { type: "string", title: "Note" } } }
            const view = show(node, { name: "a", after: 2, note: "b" })
            compare(shown(view, "clearField").length, 1)
            press(field(view, "Note"), "clearField")
            compare(save(view), { value: { name: "a", after: 2 }, other: 1 })
        }

        // An item is in the list or not.
        function test_itemsAlwaysHaveAValue() {
            const view = show({ type: "array", title: "Sides", default: ["l"], maxItems: 3,
                                items: { type: "string", title: "Side", enum: ["l", "r"], "x-enumLabels": ["Left", "Right"] } })
            verify(shown(view, "choice0")[0].checked)
            compare(shown(view, "combo"), [], "nothing to pick for not set")
        }

        // ---- Defaults inside a field ---------------------------------------------------------

        readonly property var curve: ({
            type: "object", title: "Animation", default: {},
            properties: {
                points: { type: "array", title: "Points", items: { type: "number", minimum: -1, maximum: 2, "x-step": 0.05 },
                          minItems: 4, maxItems: 4, default: [0.25, 0.1, 0.25, 1] },
                names: { type: "array", title: "Names", items: { type: "string", title: "Name" }, maxItems: 4, "x-ordered": true, default: ["one", "two"] },
                sizes: { type: "object", title: "Sizes", additionalProperties: { type: "integer", title: "Size", default: 1 }, maxProperties: 3, default: { big: 7 } },
            },
            "x-order": ["points", "names", "sizes"],
        })

        function test_numbersOfADefault() {
            const view = show(curve)
            const option = optionOf(view)
            const row = field(view, "Points")
            compare(numbersIn(row), [0.25, 0.1, 0.25, 1].map(n => n.toLocaleString(Qt.locale(), "f", 2)))
            compare(shown(row, "clearField"), [], "it always has a value")
            type(shown(row, "spin")[1].contentItem, "0.6")
            compare(option.value, { points: [0.25, 0.6, 0.25, 1] }, "the others are the ones that the user saw")
            type(shown(row, "spin")[3].contentItem, "2")
            compare(option.value, { points: [0.25, 0.6, 0.25, 2] })
        }

        // The user sees the list of the default, so every change starts from it.
        function test_listOfADefault_data() {
            return [
                { tag: "remove", press: "remove", names: ["two"] },
                { tag: "move", press: "moveDown", names: ["two", "one"] },
                { tag: "add", press: "addItem", type: "three", names: ["one", "two", "three"] },
            ]
        }
        function test_listOfADefault(data) {
            const view = show(curve)
            const row = field(view, "Names")
            compare(shown(row, "listRow").length, 2)
            press(row, data.press)
            if (data.type)
                type(shown(row, "answer")[0], data.type)
            compare(optionOf(view).value, { names: data.names })
        }
        function test_itemOfADefault() {
            const view = show(curve)
            type(shown(shown(field(view, "Names"), "listRow")[1], "field")[0], "three")
            compare(optionOf(view).value, { names: ["one", "three"] })
        }
        function test_mapOfADefault() {
            const view = show(curve)
            const option = optionOf(view)
            const row = field(view, "Sizes")
            compare(texts(row, "entryName"), ["big"])
            press(row, "addEntry")
            type(shown(row, "answer")[0], "small")
            compare(option.value, { sizes: { big: 7, small: 1 } })
            verify(option.revert().ok)
            settle()
            type(shown(row, "entryName")[0], "huge")
            compare(option.value, { sizes: { huge: 7 } })
            verify(option.revert().ok)
            settle()
            press(row, "remove")
            compare(option.value, { sizes: {} })
        }

        // ---- The space around something ------------------------------------------------------

        // Most people want one number for the space around something.
        function test_sameOnEverySide() {
            const view = show(sides, { top: 5, right: 5, bottom: 5, left: 5, extra: true })
            const option = optionOf(view)
            compare(shown(view, "groupField").length, 0)
            const spin = shown(view, "spin")
            compare(spin.length, 1)
            compare(spin[0].Accessible.name, "Gaps, every side")
            step(spin[0], 3)
            compare(option.value, { top: 8, right: 8, bottom: 8, left: 8 })
            verify(spin[0].visible, "still one number")
            compare(save(view).value, { top: 8, right: 8, bottom: 8, left: 8, extra: true })
            // Each side on its own.
            press(view, "sameSides")
            compare(texts(view, "fieldName"), ["Top", "Right", "Bottom", "Left"])
            verify(!option.isModified, "looking changes nothing")
            step(shown(field(view, "Bottom"), "spin")[0], 1)
            compare(option.value.bottom, 9)
            compare(option.value.top, 8)
            // And together again: they all get the first number.
            press(view, "sameSides")
            compare(shown(view, "groupField").length, 0)
            compare(option.value.bottom, 8)
        }

        function test_differentSidesAreShown() {
            const view = show(sides, { top: 1, right: 2, bottom: 3, left: 4 })
            compare(shown(view, "groupField").length, 4)
            verify(!shown(view, "sameSides")[0].checked)
            const option = optionOf(view)
            verify(option.reset().ok)
            settle()
            compare(shown(view, "groupField").length, 0, "the default has the same on every side")
            verify(option.revert().ok)
            settle()
            compare(shown(view, "groupField").length, 4)
        }

        // Two fields that are equal by chance are no sides.
        function test_equalFieldsStayApart() {
            const node = { type: "object", title: "Range", default: { low: 1, high: 1 }, "x-order": ["low", "high"], required: ["low", "high"],
                           properties: { low: { type: "integer", title: "Lowest" }, high: { type: "integer", title: "Highest" } } }
            const view = show(node)
            compare(texts(view, "fieldName"), ["Lowest", "Highest"])
            compare(shown(view, "sameSides").length, 0)
        }

        // A field that is not in the file counts with its default, as in the program itself.
        function test_missingFieldShowsItsDefault() {
            const view = show(entries, [{ id: "logo" }])
            openList(view)
            const shownSwitch = shown(field(view, "Shown"), "typeControl")
            compare(shownSwitch.length, 0)
            const row = field(view, "Shown")
            const toggle = findSwitch(row)
            compare(toggle.checked, true)
            mouseClick(toggle)
            settle()
            compare(optionOf(view).value, [{ id: "logo", enabled: false }])
        }
        function findSwitch(item) {
            const found = []
            const look = i => {
                if (i instanceof Switch && i.visible)
                    found.push(i)
                for (const child of i.children)
                    look(child)
            }
            look(item)
            verify(found.length > 0, "there is a switch")
            return found[0]
        }

        // The names of fields and entries are up to the schema and the user. This one is what makes a
        // JavaScript value look like a list.
        function test_partCalledLength() {
            const node = { type: "object", title: "Size", default: { length: 1 }, properties: { length: { type: "integer", title: "Length" } } }
            const view = show(node, { length: 3 })
            compare(texts(view, "fieldName"), ["Length"])
            step(shown(view, "spin")[0], 1)
            compare(optionOf(view).value.length, 4)
            const map = show(Object.assign({}, axes, { propertyNames: {}, default: {} }), { length: 3 })
            compare(texts(map, "entryName"), ["length"])
        }

        function test_sidesOfTheWrongType() {
            const view = show(sides, { top: "5", right: "5", bottom: "5", left: "5" })
            compare(texts(view, "wrongTypeValue"), ['"5"', '"5"', '"5"', '"5"'])
        }

        // A part of the wrong type is shown as it is, and the others can be edited.
        function test_partOfTheWrongType() {
            const view = show(gradient, { colors: "red", angle: 45 })
            compare(texts(view, "wrongTypeValue"), ['"red"'])
            step(shown(field(view, "Angle"), "spin")[0], 1)
            compare(optionOf(view).value, { colors: "red", angle: 46 })
        }

        // ---- Lists ---------------------------------------------------------------------------

        function test_listOfTexts() {
            const view = show(words)
            const option = optionOf(view)
            compare(texts(view, "emptyList"), ["No items."])
            press(view, "addItem")
            const input = shown(view, "answer")[0]
            verify(input.activeFocus)
            compare(input.Accessible.name, "Item name")
            type(input, "one")
            compare(option.value, ["one"])
            compare(shown(view, "newItemForm").length, 0)
            verify(shown(view, "addItem")[0].activeFocus, "the next one is a key away")
            press(view, "addItem")
            type(shown(view, "answer")[0], "two")
            compare(option.value, ["one", "two"])
            // Edited in its place.
            type(shown(shown(view, "listRow")[0], "field")[0], "three")
            compare(option.value, ["three", "two"])
            compare(shown(view, "moveUp").length, 0, "the order does not count here")
            press(view, "remove", 0)
            compare(option.value, ["two"])
        }

        function test_refusedItem() {
            const view = show(words, ["one"])
            const option = optionOf(view)
            press(view, "addItem")
            type(shown(view, "answer")[0], "one")
            compare(option.value, ["one"])
            compare(texts(view, "newError"), ["This item is already in the list."])
            compare(shown(view, "answer")[0].text, "one", "the user can go on from there")
            type(shown(view, "answer")[0], "a b")
            verify(texts(view, "newError")[0].length > 0)
            keyClick(Qt.Key_Escape)
            settle()
            compare(shown(view, "newItemForm").length, 0)
            compare(option.value, ["one"])
            press(view, "addItem")
            compare(shown(view, "answer")[0].text, "", "a new start")
            compare(texts(view, "newError"), [])
        }

        function test_movingAnItem() {
            const view = show(gradient, { colors: ["#110000FF", "#220000FF", "#330000FF"], angle: 0 })
            const option = optionOf(view)
            const colors = () => Array.from(option.value.colors)
            verify(!shown(view, "moveUp")[0].enabled)
            verify(!shown(view, "moveDown")[2].enabled)
            const down = shown(view, "moveDown")[0]
            down.forceActiveFocus(Qt.TabFocusReason)
            keyClick(Qt.Key_Space)
            settle()
            compare(colors(), ["#220000FF", "#110000FF", "#330000FF"])
            verify(shown(view, "moveDown")[1].visualFocus, "the focus stays on the item")
            keyClick(Qt.Key_Space)
            settle()
            compare(colors(), ["#220000FF", "#330000FF", "#110000FF"])
            verify(shown(view, "moveUp")[2].visualFocus, "at the end, on the way back")
            compare(shown(view, "moveUp")[2].Accessible.name, "Move Item 3 up")
        }

        function test_removingFromTheKeyboard() {
            const view = show(words, ["one", "two", "three"])
            shown(view, "remove")[1].forceActiveFocus(Qt.TabFocusReason)
            keyClick(Qt.Key_Space)
            settle()
            compare(optionOf(view).value, ["one", "three"])
            verify(shown(view, "remove")[1].visualFocus)
            keyClick(Qt.Key_Space)
            settle()
            verify(shown(view, "remove")[0].visualFocus)
            keyClick(Qt.Key_Space)
            settle()
            compare(optionOf(view).value, [])
            verify(shown(view, "addItem")[0].visualFocus)
        }

        // Lists and maps that a group does not have yet start with their first part.
        function test_partsThatAreNotThereYet() {
            const node = {
                type: "object", title: "Player", default: { label: "x" }, "x-order": ["label", "tags", "sizes"], required: ["label"],
                properties: {
                    label: { type: "string", title: "Label" },
                    tags: { type: "array", title: "Tags", items: { type: "string", title: "Tag" }, maxItems: 3 },
                    sizes: { type: "object", title: "Sizes", additionalProperties: { type: "integer", title: "Size", default: 1 }, maxProperties: 3 },
                },
            }
            const view = show(node)
            const option = optionOf(view)
            press(view, "addItem")
            type(shown(view, "answer")[0], "one")
            compare(option.value, { label: "x", tags: ["one"] })
            press(view, "addEntry")
            type(shown(view, "answer")[0], "big")
            compare(option.value, { label: "x", tags: ["one"], sizes: { big: 1 } })
        }

        // While the program picks the value by itself, there is nothing to edit.
        function test_automaticList() {
            const view = show(Object.assign({ "x-defaultFromTarget": true }, words, { default: ["one"] }))
            const box = shown(view, "automatic")[0]
            verify(box.checked)
            compare(shown(view, "listRow").length + shown(view, "addItem").length, 0)
            mouseClick(box)
            settle()
            compare(optionOf(view).value, ["one"], "it starts with the example")
            compare(shown(view, "listRow").length, 1)
        }

        function test_numbersInOneLine() {
            const node = { type: "array", title: "Offset", items: { type: "number", minimum: -9, maximum: 9, "x-step": 1, "x-unit": "px" },
                           minItems: 2, maxItems: 2, "x-ordered": true, default: [0, 0] }
            const view = show(node)
            const spins = shown(view, "spin")
            compare(spins.length, 2)
            compare(spins[0].mapToItem(root, 0, 0).y, spins[1].mapToItem(root, 0, 0).y)
            compare(shown(view, "listRow").length, 0)
            step(spins[1], 1)
            const value = optionOf(view).value
            compare(value[0], 0)
            verify(value[1] > 0)
            compare(changes(view).length, 1)
            verify(changes(view)[0].startsWith("0 px, 0 px  →  0 px, "), changes(view)[0])
        }

        // Editing an item must not make the rows again, or the user would lose their place.
        function test_editingKeepsTheRows() {
            const view = show(gradient, { colors: ["#110000FF", "#220000FF"], angle: 0 })
            const before = shown(view, "listRow")
            type(shown(before[1], "field")[0], "#445566FF")
            compare(shown(view, "listRow"), before)
            verify(shown(before[1], "field")[0].activeFocus)
        }

        // ---- The page of a list --------------------------------------------------------------

        function test_listPage() {
            const view = show(entries)
            compare(texts(view, "openList"), ["Edit 4 items ›"])
            openList(view)
            compare(shown(view, "pageView").length, 0)
            compare(texts(view, "listHeading"), ["Entries"])
            compare(texts(view, "listPlace"), ["Page › Section"])
            compare(shown(view, "listScope").length, 0, "this program has nothing per monitor")
            compare(names(view), "Logo | Spacer (1) | Clock | Spacer (2)")
            compare(shown(view, "listPage")[0].contentY, 0, "it starts at the top")
            press(view, "back")
            compare(shown(view, "listPage").length, 0)
            compare(shown(view, "pageView").length, 1)
        }

        function test_listPageFromTheKeyboard() {
            const view = show(entries)
            const opener = shown(view, "openList")[0]
            opener.forceActiveFocus(Qt.TabFocusReason)
            keyClick(Qt.Key_Space)
            settle()
            verify(shown(view, "back")[0].visualFocus)
            keyClick(Qt.Key_Space)
            settle()
            verify(opener.visualFocus, "back where the user came from")
        }

        function test_editingItems() {
            const view = show(entries, [{ id: "logo", color: 1 }, { id: "clock", enabled: false }])
            const option = optionOf(view)
            openList(view)
            compare(shown(view, "moveUp")[1].Accessible.name, "Move Clock up")
            press(view, "moveUp", 1)
            compare(names(view), "Clock | Logo")
            press(view, "addItem")
            compare(option.value.length, 3, "the schema knows how a new one starts")
            compare(names(view), "Clock | Logo | Spacer")
            press(view, "remove", 0)
            // What the schema does not know went along with its item.
            compare(save(view).value, [{ id: "logo", color: 1 }, { id: "spacer", enabled: true }])
        }

        // A list in a new item is as long as it has to be, so the core takes the item.
        function test_newItemWithAList() {
            const view = show({ type: "array", title: "Gradients", items: gradientItem, maxItems: 4, default: [] })
            openList(view)
            press(view, "addItem")
            compare(shown(view, "newItemForm").length, 0, "nothing to ask")
            compare(optionOf(view).value, [{ colors: ["#FFFFFFFF"], angle: 0 }])
            compare(names(view), "Item 1")
            compare(texts(view, "fieldName"), ["Colors", "Angle"])
        }
        readonly property var gradientItem: {
            const item = Object.assign({}, gradient)
            delete item.default
            return item
        }

        // Some fields only the user can fill in.
        readonly property var rules: ({
            type: "array", title: "Rules", maxItems: 5,
            items: {
                type: "object",
                properties: {
                    match: { type: "string", title: "Pattern", minLength: 1, maxLength: 9 },
                    after: { type: "integer", title: "After", minimum: 1, "x-unit": "s" },
                    kind: { type: "string", title: "Kind", enum: ["a", "b"], "x-enumLabels": ["First", "Second"] },
                    on: { type: "boolean", title: "On", default: true },
                },
                "x-order": ["match", "after", "kind", "on"], required: ["match", "after", "kind"],
            },
            default: [],
        })

        function test_newItemWithQuestions() {
            const view = show(rules)
            const option = optionOf(view)
            compare(texts(view, "openList"), ["Edit 0 items ›"])
            openList(view)
            press(view, "addItem")
            compare(shown(view, "answer").length, 2)
            verify(shown(view, "answer")[0].activeFocus)
            shown(view, "answer")[0].text = "web"
            shown(view, "answer")[1].text = "soon"
            press(view, "addNew")
            compare(texts(view, "newError"), ["After: this is not a number."])
            shown(view, "answer")[1].text = "0"
            press(view, "addNew")
            compare(texts(view, "newError"), ["After: This number must be at least 1."])
            verify(option.value === undefined || option.value.length === 0, "nothing is added before it is complete")
            shown(view, "answer")[1].text = "30"
            shown(view, "answerChoice")[0].currentIndex = 1
            press(view, "addNew")
            compare(option.value, [{ match: "web", after: 30, kind: "b", on: true }])
            compare(names(view), "Item 1")
        }

        // HyprConfig never writes a command (schema contract §13, rule 4).
        readonly property var steps: ({
            type: "array", title: "Steps", maxItems: 5, "x-ordered": true, "x-itemKey": "name",
            items: {
                type: "object",
                properties: {
                    name: { type: "string", title: "Name" }, seconds: { type: "integer", title: "After", minimum: 1 },
                    action: { "x-anyType": ["string", "array-of-string"], title: "Action", maxItems: 9, "x-executes": true },
                },
                "x-order": ["name", "seconds", "action"], required: ["name", "seconds"],
            },
            default: [{ name: "dim", seconds: 9, action: "dim-it" }],
        })

        function test_listWithCommands() {
            const view = show(steps, [{ name: "lock", seconds: 60, action: ["lock", "--now"] }])
            openList(view)
            verify(/never adds, moves or removes a command/.test(texts(view, "messageText")[0]))
            compare(shown(view, "remove").length + shown(view, "moveUp").length + shown(view, "addItem").length, 0)
            const action = shown(field(view, "Action"), "field")[0]
            compare(action.text, "lock --now")
            verify(action.readOnly)
            step(shown(field(view, "After"), "spin")[0], 5)
            compare(save(view).value, [{ name: "lock", seconds: 65, action: ["lock", "--now"] }])
        }

        function test_defaultWithCommands() {
            const view = show(steps)
            compare(texts(view, "openList"), ["Show 1 item ›"])
            openList(view)
            verify(/once it is in Bench's own file/.test(texts(view, "messageText")[0]))
            verify(!shown(field(view, "After"), "spin")[0].enabled)
        }

        function test_listPageForAMonitor() {
            const view = show(Object.assign({ "x-scopes": ["global", "monitor"] }, entries))
            openList(view)
            compare(texts(view, "listScope"), ["The items for all monitors."])
            verify(view.currentTarget.setScopeMonitor("DP-1").ok)
            settle()
            compare(texts(view, "listScope"), ["The items for DP-1."])
            press(view, "remove", 0)
            compare(optionOf(view).valueIn("DP-1").length, 3)
            compare(optionOf(view).valueIn(""), undefined)
        }

        function test_listPageCloses() {
            const view = show(entries)
            openList(view)
            clickOn(view, "pageEntry", "Page")
            compare(shown(view, "listPage").length, 0)
            openList(view)
            press(view, "remove", 0)
            press(view, "review")
            compare(shown(view, "listPage").length, 0)
            compare(shown(view, "reviewPage").length, 1)
            press(view, "back")
            compare(shown(view, "pageView").length, 1)
        }

        // ---- Maps ----------------------------------------------------------------------------

        function entriesOf(view) { return texts(view, "entryName").join(" ") }

        function test_map() {
            const view = show(axes)
            const option = optionOf(view)
            compare(entriesOf(view), "ROND wght")
            step(shown(shown(view, "mapRow")[0], "spin")[0], 1)
            verify(option.value.ROND > 25)
            compare(option.value.wght, 400)
            press(view, "addEntry")
            const input = shown(view, "answer")
            compare(input.length, 1, "the schema has a value to start with")
            type(input[0], "slnt")
            compare(option.value.slnt, 0)
            compare(entriesOf(view), "ROND slnt wght")
            verify(shown(view, "entryName")[1].activeFocus, "the new one")
            verify(!shown(view, "addEntry")[0].enabled)
            compare(texts(view, "mapFull"), ["There can be at most 3 items."])
            press(view, "remove", 0)
            compare(entriesOf(view), "slnt wght")
        }

        function test_renamingAnEntry() {
            const node = { type: "object", title: "Players", maxProperties: 9, propertyNames: { minLength: 2 },
                           additionalProperties: { type: "object", title: "Player", properties: { label: { type: "string", title: "Label" } }, required: ["label"] },
                           default: {} }
            const view = show(node, { music: { label: "Music", volume: 7 }, video: { label: "Video" } })
            compare(entriesOf(view), "music video")
            compare(shown(shown(view, "mapRow")[0], "groupField").length, 1, "its fields are under its name")
            type(shown(view, "entryName")[0], "video")
            compare(texts(view, "nameError"), ["There is already an entry with this name."])
            compare(Object.keys(optionOf(view).value), ["music", "video"])
            type(shown(view, "entryName")[0], " music ")
            compare(texts(view, "nameError"), [], "the name it has")
            compare(texts(view, "entryName")[0], "music")
            type(shown(view, "entryName")[0], "songs")
            compare(entriesOf(view), "songs video")
            compare(texts(view, "nameError"), [])
            verify(shown(view, "entryName")[0].activeFocus)
            // The entries are in the order of their names, and the user stays with this one.
            type(shown(view, "entryName")[0], "zebra")
            compare(entriesOf(view), "video zebra")
            verify(shown(view, "entryName")[1].activeFocus)
            compare(save(view).value, { zebra: { label: "Music", volume: 7 }, video: { label: "Video" } })
        }

        function test_newEntryWithQuestions() {
            const node = { type: "object", title: "Players", maxProperties: 9,
                           additionalProperties: { type: "object", title: "Player", properties: { label: { type: "string", title: "Label" }, shown: { type: "boolean", title: "Shown", default: true } },
                                                   "x-order": ["label", "shown"], required: ["label"] },
                           default: {} }
            const view = show(node)
            compare(texts(view, "emptyMap"), ["No entries."])
            press(view, "addEntry")
            compare(shown(view, "answer").map(a => a.Accessible.name), ["Name", "Label"])
            shown(view, "answer")[0].text = "music"
            shown(view, "answer")[1].text = "Music"
            press(view, "addNew")
            compare(optionOf(view).value, { music: { label: "Music", shown: true } })
        }

        // ---- Values of several types ---------------------------------------------------------

        readonly property var gameMode: ({
            type: "object", title: "Game mode", propertyNames: { format: "hyprland-option" }, maxProperties: 9,
            additionalProperties: { "x-anyType": ["integer", "number", "boolean"], title: "Value" }, default: { "decoration:rounding": 0 },
        })

        function test_severalTypes() {
            const view = show(gameMode)
            const option = optionOf(view)
            const value = () => option.effectiveValue["decoration:rounding"]
            const box = shown(view, "typeBox")[0]
            compare(box.count, 2, "whole and other numbers are one choice")
            compare(box.currentText, "Number")
            type(shown(view, "field")[0], "0.5")
            compare(value(), 0.5)
            type(shown(view, "field")[0], "12")
            compare(value(), 12)
            type(shown(view, "field")[0], "many")
            compare(value(), 12)
            verify(shown(view, "field")[0].text === "many", "the user can go on from there")
            keyClick(Qt.Key_Escape)
            compare(shown(view, "field")[0].text, "12")
            box.activated(1)
            settle()
            compare(value(), false)
            compare(box.currentText, "On or off")
            mouseClick(findSwitch(shown(view, "mapRow")[0]))
            settle()
            compare(value(), true)
            box.activated(0)
            settle()
            compare(value(), 0)
        }

        // In another type, a value starts with something that the schema allows.
        function test_startOfAnotherType() {
            const node = { "x-anyType": ["boolean", "integer"], title: "Speed", minimum: 5, default: false }
            const view = show(node)
            shown(view, "typeBox")[0].activated(1)
            settle()
            compare(optionOf(view).value, 5)
        }

        function test_nameHint() {
            const view = show(gameMode)
            press(view, "addEntry")
            compare(shown(view, "answer")[0].placeholderText, "decoration:rounding")
            type(shown(view, "answer")[0], "no good")
            compare(texts(view, "newError"), ["This name is not allowed here."])
        }

        function test_textOrList() {
            const node = { "x-anyType": ["string", "array-of-string"], title: "Match", maxItems: 4, default: "one" }
            const view = show(node)
            const option = optionOf(view)
            compare(shown(view, "typeBox")[0].currentText, "Text")
            shown(view, "typeBox")[0].activated(1)
            settle()
            compare(option.value, [])
            press(view, "addItem")
            type(shown(view, "answer")[0], "two")
            compare(option.value, ["two"])
            shown(view, "typeBox")[0].activated(0)
            settle()
            compare(option.value, "")
        }

        // ---- Secrets -------------------------------------------------------------------------

        function test_sensitiveList() {
            const view = show(Object.assign({ "x-sensitive": true }, words), ["hunter2"])
            compare(shown(view, "listRow").length, 0, "not even how many there are")
            compare(texts(view, "cover"), ["••••••"])
            press(view, "reveal")
            compare(shown(view, "listRow").length, 1)
            compare(shown(view, "remove")[0].Accessible.name, "Remove Item 1", "its name does not say it")
        }

        // ---- What a value looks like as text -------------------------------------------------

        function changes(view) {
            settle()
            press(view, "review")
            const lines = texts(view, "changeValues")
            press(view, "back")
            return lines
        }

        function test_reviewOfAGroup() {
            const view = show(sides)
            const option = optionOf(view)
            verify(option.setAt(["top"], 10).ok)
            compare(changes(view), ["Top:  5 px  →  10 px"])
            verify(option.setAt(["left"], 0).ok)
            compare(changes(view), ["Top:  5 px  →  10 px", "Left:  5 px  →  0 px"])
            compare(texts(view, "before"), ["Before: the default, 5 px on every side"])
        }

        function test_reviewOfAList() {
            const view = show(entries)
            const option = optionOf(view)
            verify(option.setAt([2, "enabled"], false).ok)
            compare(changes(view), ["Clock, Shown:  On  →  Off"])
            verify(option.removeAt([0]).ok)
            compare(changes(view), ["Logo, Spacer (1), Clock, Spacer (2)  →  Spacer (1), Clock, Spacer (2)"])
        }

        function test_reviewOfAnotherOrder() {
            const node = Object.assign({ "x-ordered": true }, rules)
            const view = show(node, [{ match: "a", after: 1, kind: "a" }, { match: "b", after: 1, kind: "a" }])
            verify(optionOf(view).move([], 0, 1).ok)
            compare(changes(view), ["Item 1, Item 2  →  2 items, changed or moved"])
        }

        function test_reviewOfAMap() {
            const view = show(axes)
            const option = optionOf(view)
            verify(option.setAt(["wght"], 500).ok)
            verify(option.removeAt(["ROND"]).ok)
            verify(option.addEntry([], "slnt", 1).ok)
            compare(changes(view).length, 3)
            verify(changes(view).some(l => l.startsWith("ROND:  25") && l.endsWith("removed")), changes(view).join("\n"))
            verify(changes(view).some(l => l.startsWith("slnt:  not there")), changes(view).join("\n"))
        }

        function test_reviewOfASecret() {
            const view = show(Object.assign({ "x-sensitive": true }, words), ["hunter2"])
            verify(optionOf(view).set(["other"]).ok)
            compare(changes(view), ["••••••  →  ••••••"])
        }

        // ---- Everywhere ----------------------------------------------------------------------

        function test_everyTextIsPlain() {
            const node = { type: "object", title: "Map", maxProperties: 5, additionalProperties: { type: "string", title: "Value" }, default: {} }
            const list = Object.assign({ "x-itemKey": "match" }, rules)
            const views = [show(node, { a: "<u>x</u>" }), show(list, [{ match: "<b>a</b>", after: 1, kind: "a" }])]
            openList(views[1])
            press(views[1], "addItem")
            let count = 0
            const check = item => {
                if (item instanceof Text) {
                    ++count
                    verify(item.textFormat === Text.PlainText || !item.text.includes("<"), item.text)
                }
                for (const child of item.children)
                    check(child)
            }
            views.forEach(check)
            verify(count > 30, count + " texts")
        }
    }
}
