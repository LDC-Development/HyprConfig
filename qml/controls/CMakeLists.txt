# The controls that render one option from its schema type (#18). Built as a QML module of its
# own, HyprConfig.Controls, so the app and the tests load the same files.
#
# For now only the tests build it, against the fake bridge in tests/fakes/bridge/, because the
# real bridge (HyprConfig.Core) is not written yet. When it is, the app links this module too,
# and the add_subdirectory() moves from tests/CMakeLists.txt to the top-level CMakeLists.txt.

qt_add_library(hyprconfig_controls STATIC)

set_source_files_properties(ControlUtil.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)

qt_add_qml_module(hyprconfig_controls
    URI HyprConfig.Controls
    VERSION 1.0
    # The bridge module, whichever provides it: the fake in tests, the real one in the app.
    DEPENDENCIES HyprConfig.Core
    QML_FILES
        BoolControl.qml
        ColorControl.qml
        CommandControl.qml
        CompositeSummary.qml
        ControlUtil.qml
        DraftField.qml
        EnumControl.qml
        FieldControl.qml
        FieldError.qml
        FontControl.qml
        NumberControl.qml
        OptionRow.qml
        PathControl.qml
        PlainButton.qml
        PlainLabel.qml
        PlainToolTip.qml
        RevealButton.qml
        SensitiveCover.qml
        TextControl.qml
)

target_link_libraries(hyprconfig_controls PRIVATE Qt6::Quick Qt6::QuickControls2)
