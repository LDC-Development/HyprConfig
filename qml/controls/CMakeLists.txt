# The controls that render one option from its schema type (#18). Built as a QML module of its
# own, HyprConfig.Controls, so the app and the tests load the same files.
#
# The top-level CMakeLists.txt builds it for the app, against the real bridge. That bridge can't
# edit yet (#90), so tests/CMakeLists.txt builds it a second time, against the fake bridge in
# tests/fakes/bridge/, and names the targets of that copy with these two variables. They go away
# with the fake bridge.
if(NOT DEFINED HYPRCONFIG_CONTROLS_TARGET)
    set(HYPRCONFIG_CONTROLS_TARGET hyprconfig_controls)
    set(HYPRCONFIG_CONTROLS_BRIDGE hyprconfig_bridge)
endif()

qt_add_library(${HYPRCONFIG_CONTROLS_TARGET} STATIC)

set_source_files_properties(ControlUtil.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)

qt_add_qml_module(${HYPRCONFIG_CONTROLS_TARGET}
    URI HyprConfig.Controls
    VERSION 1.0
    DEPENDENCIES HyprConfig.Core
    QML_FILES
        AnyControl.qml
        BoolControl.qml
        ChoiceBox.qml
        ColorControl.qml
        CommandControl.qml
        ControlUtil.qml
        DraftField.qml
        EnumControl.qml
        FieldControl.qml
        FieldError.qml
        FontControl.qml
        GroupControl.qml
        ItemButtons.qml
        ListControl.qml
        ListRow.qml
        MapControl.qml
        MapRow.qml
        NewPartForm.qml
        NewPartQuestion.qml
        NumberControl.qml
        NumberRow.qml
        NumberText.qml
        OptionRow.qml
        PartLoader.qml
        PathControl.qml
        PlainButton.qml
        PlainLabel.qml
        PlainToolTip.qml
        RevealButton.qml
        SensitiveCover.qml
        TextControl.qml
)

target_link_libraries(${HYPRCONFIG_CONTROLS_TARGET} PRIVATE Qt6::Quick Qt6::QuickControls2)
# The controls are compiled against the bridge's types, so those come first.
add_dependencies(${HYPRCONFIG_CONTROLS_TARGET} ${HYPRCONFIG_CONTROLS_BRIDGE})
