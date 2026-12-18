import QtQuick
import QtQuick.Controls

// List whose items have several fields: a summary button that opens the list's own sub-page.
Button {
    required property var option
    property var view: null
    readonly property int count: (option.effectiveValue || []).length

    text: count === 1 ? qsTr("Edit 1 item ›") : qsTr("Edit %1 items ›").arg(count)
    onClicked: if (view) view.openList(option)
}
