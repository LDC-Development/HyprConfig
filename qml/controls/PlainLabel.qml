import QtQuick
import QtQuick.Controls

// Every text from the bridge is shown as plain text (ui-bridge.md §1, principle 10). Qt's
// default, AutoText, renders anything that looks like HTML, and an <img src="https://…"> in a
// value or a schema text would then reach the network.
Label {
    textFormat: Text.PlainText
}
