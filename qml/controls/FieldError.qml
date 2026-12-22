import QtQuick

// Why the core refused what the user typed (ui-bridge.md §1, principle 5). The input stays as
// typed until it is valid or the user presses Escape.
PlainLabel {
    visible: text.length > 0
    wrapMode: Text.Wrap
    color: "#da4453"
}
