import QtQuick

// A made-up Nexus page. Only the rows matter to the tests.
ColumnLayout {
    StepperRow {
        label: Tr.tr("Bar size")
        subtext: Tr.tr("Height of the bar in pixels")
        value: Config.bar.size
        from: 20
        to: 80
        stepSize: 2
        onMoved: v => GlobalConfig.bar.size = v
    }

    StepperRow {
        label: Tr.trCtx("Volume", "general")
        value: Math.round(GlobalConfig.general.volume * 100)
        from: 50
        to: 200
        stepSize: 5
    }

    StepperRow {
        value: GlobalConfig.bar.outOfRange
        from: 0
        to: 100
    }

    StepperRow {
        value: GlobalConfig.bar.disputed
        from: 0
        to: 10
    }

    ToggleRow {
        text: Tr.tr("Persistent <b>bar</b>")
        checked: GlobalConfig.bar.persistent
    }

    ToggleRow {
        text: Tr.tr("Something removed")
        checked: GlobalConfig.bar.removedOption
    }
}
