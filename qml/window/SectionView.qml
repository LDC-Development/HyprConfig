pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprConfig.Core
import HyprConfig.Controls

// A section: title, explanation, its options, and at the end a button for the advanced ones
// (docs/ui-design.md §4.6). A section with nothing to show is not there at all.
ColumnLayout {
    id: sectionView

    required property OptionSection section
    property bool showAdvanced: false

    // The user wants to edit the items of this option, which have a page of their own.
    signal listRequested(option: Option)

    // `advanced` never changes, but `hidden` can. So hidden options stay in these lists and their
    // rows are only made invisible: no row is ever made again while the user edits another one.
    readonly property var normalOptions: Array.from(section.options).filter(o => !o.advanced)
    readonly property var advancedOptions: Array.from(section.options).filter(o => o.advanced)
    readonly property int advancedCount: advancedOptions.filter(o => !o.hidden).length

    visible: advancedCount > 0 || normalOptions.some(o => !o.hidden)
    spacing: 0

    FontMetrics { id: metrics }

    PlainLabel {
        objectName: "sectionTitle"
        Layout.fillWidth: true
        visible: text.length > 0
        wrapMode: Text.Wrap
        font.bold: true
        font.pointSize: metrics.font.pointSize * 1.15
        text: sectionView.section.title
        Accessible.role: Accessible.Heading
    }
    PlainLabel {
        objectName: "sectionDescription"
        Layout.fillWidth: true
        Layout.topMargin: 2
        visible: text.length > 0
        wrapMode: Text.Wrap
        opacity: 0.72
        text: sectionView.section.description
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
        id: advancedButton
        objectName: "advancedButton"
        Layout.topMargin: 4
        visible: sectionView.advancedCount > 0
        flat: true
        text: sectionView.showAdvanced ? qsTr("Hide advanced options")
                                       : qsTr("Show %n advanced option(s)", "", sectionView.advancedCount)
        contentItem: RowLayout {
            spacing: 6

            PlainLabel {
                text: sectionView.showAdvanced ? "▾" : "▸"
                color: advancedButton.palette.buttonText
                Accessible.ignored: true
            }
            PlainLabel {
                text: advancedButton.text
                font: advancedButton.font
                color: advancedButton.palette.buttonText
            }
        }
        onClicked: sectionView.showAdvanced = !sectionView.showAdvanced
    }

    Component {
        id: rowWithLine

        ColumnLayout {
            id: rowItem
            required property Option modelData

            visible: !modelData.hidden
            Layout.fillWidth: true
            spacing: 0

            OptionRow {
                objectName: "optionRow"
                Layout.fillWidth: true
                option: rowItem.modelData
                onListRequested: sectionView.listRequested(rowItem.modelData)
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
