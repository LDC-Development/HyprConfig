import QtQuick
import QtQuick.Controls

// A button whose text is shown as plain text, for texts that come from the bridge.
Button {
    id: button

    contentItem: PlainLabel {
        text: button.text
        font: button.font
        color: button.palette.buttonText
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }
}
