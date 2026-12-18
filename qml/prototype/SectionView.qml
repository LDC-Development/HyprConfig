import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// A section: title, explanation, its options, and at the end a button for the advanced ones.
ColumnLayout {
    id: sectionView

    required property var section
    property string pageKey: ""
    property var view: null
    readonly property string registryKey: pageKey + "/" + section.key
    property bool showChanges: true
    property bool showAdvanced: false
    readonly property var normalOptions: section.options.filter(o => !o.hidden && !o.advanced)
    readonly property var advancedOptions: section.options.filter(o => !o.hidden && o.advanced)

    visible: normalOptions.length + advancedOptions.length > 0
    spacing: 0
    Component.onCompleted: if (view) view.registerSection(registryKey, sectionView)
    Component.onDestruction: if (view) view.unregisterSection(registryKey, sectionView)

    PlainLabel {
        visible: text.length > 0
        text: sectionView.section.title || ""
        font.bold: true
        font.pointSize: Qt.application.font.pointSize * 1.15
    }
    PlainLabel {
        Layout.fillWidth: true
        Layout.topMargin: 2
        visible: text.length > 0
        wrapMode: Text.Wrap
        opacity: 0.72
        text: sectionView.section.description || ""
    }
    Rectangle {
        Layout.fillWidth: true
        Layout.topMargin: 6
        implicitHeight: 1
        color: sectionView.palette.mid
    }

    Repeater {
        model: sectionView.normalOptions
        delegate: rowWithLine
    }
    Repeater {
        model: sectionView.showAdvanced ? sectionView.advancedOptions : []
        delegate: rowWithLine
    }

    Button {
        visible: sectionView.advancedOptions.length > 0
        Layout.topMargin: 4
        flat: true
        text: {
            const n = sectionView.advancedOptions.length
            if (sectionView.showAdvanced)
                return qsTr("▾ Hide advanced options")
            return n === 1 ? qsTr("▸ Show 1 advanced option") : qsTr("▸ Show %1 advanced options").arg(n)
        }
        onClicked: sectionView.showAdvanced = !sectionView.showAdvanced
    }

    Component {
        id: rowWithLine

        ColumnLayout {
            required property var modelData
            Layout.fillWidth: true
            spacing: 0

            OptionRow {
                option: parent.modelData
                view: sectionView.view
                showChanges: sectionView.showChanges
                Layout.fillWidth: true
            }
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: 1
                color: sectionView.palette.mid
                opacity: 0.35
            }
        }
    }
}
