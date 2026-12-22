// Runs the QML tests of the controls in qml/controls/ (tests/qml/tst_*.qml) against the fake
// bridge in tests/fakes/bridge/. See docs/testing.md.

#include <QtQml/qqmlextensionplugin.h>
#include <QtQuickTest/quicktest.h>

Q_IMPORT_QML_PLUGIN(HyprConfig_CorePlugin)
Q_IMPORT_QML_PLUGIN(HyprConfig_ControlsPlugin)

QUICK_TEST_MAIN(qmlcontrols)
