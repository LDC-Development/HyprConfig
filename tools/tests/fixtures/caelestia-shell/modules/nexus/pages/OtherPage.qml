import QtQuick

ColumnLayout {
    StepperRow {
        value: GlobalConfig.bar.disputed
        from: 1
        to: 20
    }
}
