import QtQuick
import QtTest
import HyprConfig.Core
import HyprConfig.Controls

// FieldControl picks the right control for each option of the example schema, and OptionRow
// shows changes, conditions, locks and invalid values as the bridge reports them.
Item {
    id: root
    width: 900
    height: 700

    Component { id: fieldComp; FieldControl {} }
    Component { id: rowComp; OptionRow { width: 860 } }

    TestCase {
        id: testCase
        name: "OptionRow"
        when: windowShown

        // The notes under the explanation, from the row's model, which is what the labels show.
        function notes(row) {
            return row.notes.map(n => n.text).join(" | ")
        }

        // ---- FieldControl --------------------------------------------------------------------

        function test_fieldControlPicksByType_data() {
            return [
                { tag: "boolean", id: "panel.enabled", kind: "switch" },
                { tag: "integer", id: "panel.height", kind: "number" },
                { tag: "number", id: "appearance.scale", kind: "number" },
                { tag: "string enum", id: "panel.position", kind: "choice" },
                { tag: "integer enum", id: "pointer.focus_mode", kind: "choice" },
                { tag: "color", id: "panel.accent", kind: "color" },
                { tag: "path", id: "wallpaper.directory", kind: "path" },
                { tag: "font", id: "appearance.font_family", kind: "font" },
                { tag: "plain string", id: "weather.location", kind: "text" },
                { tag: "command list", id: "idle.lock_command", kind: "command" },
                { tag: "command string", id: "idle.before_sleep_command", kind: "command" },
                { tag: "group", id: "panel.margins", kind: "group" },
                { tag: "list", id: "panel.entries", kind: "list" },
                { tag: "$ref group", id: "panel.border", kind: "group" },
                { tag: "map", id: "media.players", kind: "map" },
            ]
        }

        function test_fieldControlPicksByType(data) {
            const option = FakeBridge.exampleOption(data.id)
            verify(option !== null, "the example schema has " + data.id)
            const field = createTemporaryObject(fieldComp, root, { option: option })
            compare(field.kind, data.kind)
            verify(field.item !== null, "a control was loaded")
        }

        function test_nestedFieldIsEditedByPath() {
            // panel.margins is a group: a control for one of its fields edits only that field.
            const option = FakeBridge.exampleOption("panel.margins")
            const field = createTemporaryObject(fieldComp, root, { option: option, path: ["top"] })
            compare(field.kind, "number")
            const before = Core.valueAt(option.effectiveValue, ["bottom"])
            field.item.commit(12)
            compare(Core.valueAt(option.value, ["top"]), 12)
            compare(Core.valueAt(option.value, ["bottom"]), before, "the other fields are kept")
        }

        // ---- OptionRow -----------------------------------------------------------------------

        function test_rowShowsAnUnsavedChange() {
            const option = FakeBridge.makeOption("r.change", { type: "boolean", default: false, title: "Blur" }, false)
            const row = createTemporaryObject(rowComp, root, { option: option })
            const marker = findChild(row, "modifiedMarker")
            const undo = findChild(row, "undo")
            compare(marker.visible, false)
            compare(undo.visible, false)
            option.set(true)
            compare(marker.visible, true)
            compare(undo.visible, true)
            compare(findChild(row, "title").font.bold, true)
            compare(findChild(row, "before").text, "Before: Off")
            // The buttons that just appeared must be laid out before one can be clicked.
            const reset = findChild(row, "default")
            tryVerify(() => undo.x !== reset.x, 2000, "the undo and default buttons are laid out side by side")
            mouseClick(undo)
            compare(option.value, false)
            compare(option.isModified, false)
            compare(marker.visible, false)
        }

        function test_rowOffersTheDefault() {
            const option = FakeBridge.makeOption("r.default", {
                type: "integer", minimum: 0, maximum: 10, default: 3, title: "Count"
            }, 7)
            const row = createTemporaryObject(rowComp, root, { option: option })
            const reset = findChild(row, "default")
            compare(reset.visible, true)
            mouseClick(reset)
            compare(option.isSet, false)
            compare(option.effectiveValue, 3)
            compare(reset.visible, false)
        }

        function test_rowNamesWhatAConditionDependsOn() {
            const master = FakeBridge.makeOption("r.when.master", { type: "boolean", default: true, title: "Show the panel" })
            const dependent = FakeBridge.makeOption("r.when.size", {
                type: "integer", minimum: 0, maximum: 100, default: 30, title: "Panel size",
                "x-when": { option: "r.when.master", equals: true }
            })
            const row = createTemporaryObject(rowComp, root, { option: dependent })
            compare(dependent.disabled, false)
            master.set(false)
            compare(dependent.disabled, true)
            verify(notes(row).indexOf("Depends on “Show the panel”.") >= 0, notes(row))
            compare(findChild(row, "control").opacity, 0.55)
            master.set(true)
            compare(dependent.disabled, false)
        }

        function test_rowExplainsCommands() {
            const option = FakeBridge.exampleOption("idle.lock_command")
            const row = createTemporaryObject(rowComp, root, { option: option })
            verify(notes(row).indexOf("Commands can only be changed") >= 0, notes(row))
            compare(findChild(row, "default").visible, false, "no reset for a command")
        }

        function test_rowShowsAWrongTypeAsText() {
            const option = FakeBridge.makeOption("r.wrongtype", {
                type: "integer", minimum: 0, maximum: 10, default: 3, title: "Count"
            }, "lots")
            const row = createTemporaryObject(rowComp, root, { option: option })
            compare(option.invalid, true)
            const shown = findChild(row, "wrongTypeValue")
            compare(shown.visible, true)
            compare(shown.text, "\"lots\"")
            compare(findChild(row, "control").active, false, "never edited as a number")
            verify(notes(row).indexOf("The value in the file is not valid") >= 0, notes(row))
            const reset = findChild(row, "default")
            compare(reset.visible, true)
            mouseClick(reset)
            compare(option.invalid, false)
            compare(shown.visible, false)
        }

        function test_rowAutomaticValue() {
            const option = FakeBridge.makeOption("r.auto", {
                type: "string", format: "path", default: "~/Pictures/Wallpapers",
                "x-defaultFromTarget": true, title: "Wallpaper folder"
            })
            const row = createTemporaryObject(rowComp, root, { option: option })
            const automatic = findChild(row, "automatic")
            compare(automatic.visible, true)
            compare(automatic.checked, true)
            compare(option.effectiveValue, undefined, "the example default is never the effective value")
            verify(notes(row).indexOf("Chosen by Example Shell. Example: “~/Pictures/Wallpapers”.") >= 0, notes(row))
            mouseClick(automatic)
            compare(option.value, "~/Pictures/Wallpapers")
            compare(automatic.checked, false)
        }

        function test_rowTextsArePlainText() {
            const option = FakeBridge.makeOption("r.markup", {
                type: "boolean", default: false, title: "Bold & loud",
                description: "Shows a < b and other characters as they are."
            })
            const row = createTemporaryObject(rowComp, root, { option: option })
            compare(findChild(row, "title").textFormat, Text.PlainText)
            compare(findChild(row, "description").textFormat, Text.PlainText)
            compare(findChild(row, "description").text, "Shows a < b and other characters as they are.")
        }

        function test_rowMasksSensitiveValues() {
            const option = FakeBridge.makeOption("r.secret", {
                type: "string", default: "", title: "Token", "x-sensitive": true
            }, "old-secret")
            const row = createTemporaryObject(rowComp, root, { option: option })
            option.set("new-secret")
            compare(findChild(row, "before").text, "Before: ••••••")
        }
    }
}
