import QtQuick
import QtQuick.Controls

// Why the core refused what the user typed (bridge principle 5). The input stays as typed.
PlainLabel {
    visible: text.length > 0
    wrapMode: Text.Wrap
    color: "#da4453"
}
