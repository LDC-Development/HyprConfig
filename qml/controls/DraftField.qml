import QtQuick
import QtQuick.Controls

// A text field for a value the core checks (ui-bridge.md §1, principle 5). It shows `current`
// until the user types. What they typed is submitted when they press Enter or leave the field.
// When the core refuses it, it stays, with the reason in `error`. It goes back to `current` on
// Escape, and whenever the value changes or its unsaved edits are dropped (undo), so the field
// never shows a text next to a value that is something else.
//
// Text, path and color controls share it, so they all behave the same.
TextField {
    id: field

    // The value as text.
    required property string current
    // The option's isModified: turning false means an undo, even when `current` stays the same.
    required property bool modified
    // Hides the text, for a sensitive value the user has not revealed (ui-bridge.md §6.6).
    property bool masked: false
    // Why the core refused the text; empty when it did not.
    property string error: ""

    signal submitted(string draft)

    function showCurrent(): void {
        text = Qt.binding(() => field.current)
        error = ""
    }
    // Takes the editResult of a submitted text.
    function finish(result: var): void {
        if (result.ok)
            showCurrent()
        else
            error = result.issues[0].message
    }

    text: current
    echoMode: masked ? TextInput.Password : TextInput.Normal
    onCurrentChanged: showCurrent()
    onModifiedChanged: if (!modified) showCurrent()
    onEditingFinished: if (text !== current || error.length > 0) submitted(text)
    Keys.onEscapePressed: showCurrent()
}
