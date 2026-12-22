# The main window: tabs, sidebar, pages and sections (#91). A QML module of its own,
# HyprConfig.Window, so the app and the tests load the same files.

qt_add_library(hyprconfig_window STATIC)

qt_add_qml_module(hyprconfig_window
    URI HyprConfig.Window
    VERSION 1.0
    DEPENDENCIES
        HyprConfig.Core
        HyprConfig.Controls
    QML_FILES
        FocusFrame.qml
        MainView.qml
        MessagePage.qml
        PageView.qml
        SectionView.qml
        Sidebar.qml
        StatusPage.qml
        TargetView.qml
)

target_link_libraries(hyprconfig_window PRIVATE Qt6::Quick Qt6::QuickControls2)
# The files are compiled against the types of these modules, so those come first.
add_dependencies(hyprconfig_window hyprconfig_bridge hyprconfig_controls)
