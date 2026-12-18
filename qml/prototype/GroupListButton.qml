import QtQuick
import QtQuick.Controls

// List whose items have several fields: a summary button that opens the list's own sub-page.
Button {
    required property var option
    property var view: null
    readonly property int count: (option.effectiveValue || []).length

    text: qsTr("Edit %n item(s) ›", "", count)
    Accessible.name: qsTr("Edit %1").arg(option.title)
    onClicked: if (view) view.openList(option)
}
