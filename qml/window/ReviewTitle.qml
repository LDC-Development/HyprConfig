import QtQuick
import QtQuick.Layouts
import HyprConfig.Core
import HyprConfig.Controls

// The name of an option on the review page, where the user finds it, and what its change needs to
// take effect.
ColumnLayout {
    id: reviewTitle

    required property Option option

    spacing: 2

    FontMetrics { id: metrics }

    Rectangle {
        Layout.fillWidth: true
        Layout.bottomMargin: metrics.height * 0.4
        implicitHeight: 1
        color: reviewTitle.palette.mid
        opacity: 0.5
    }
    RowLayout {
        spacing: metrics.averageCharacterWidth * 1.5

        PlainLabel {
            objectName: "reviewTitle"
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            font.bold: true
            text: reviewTitle.option.title
            Accessible.role: Accessible.Heading
        }
        PlainLabel {
            objectName: "reviewApply"
            visible: reviewTitle.option.applyMode !== Option.Live
            opacity: 0.8
            text: reviewTitle.option.applyMode === Option.Restart
                  ? qsTr("needs a restart") : qsTr("reloads %1").arg(reviewTitle.option.target.title)
        }
    }
    PlainLabel {
        objectName: "reviewPlace"
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        opacity: 0.72
        text: WindowUtil.placeOf(reviewTitle.option)
    }
}
