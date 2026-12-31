# The bridge (docs/contracts/ui-bridge.md): what QML sees of the core, as the QML module
# HyprConfig.Core. It is not part of hyprconfig_core, which does not depend on Qt Qml.
qt_add_library(hyprconfig_bridge STATIC)

qt_add_qml_module(hyprconfig_bridge
    URI HyprConfig.Core
    VERSION 1.0
    # A folder of the resources where the engine looks for modules by itself.
    RESOURCE_PREFIX /qt/qml
    # Next to the app's own module, where the build finds the types this one has.
    OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}/HyprConfig/Core"
    SOURCES
        chosencommandbridge.h
    commandchoicebridge.h
        conflictbridge.cpp
        conflictbridge.h
        corebridge.cpp
        corebridge.h
        generatedfilebridge.h
        issuebridge.cpp
        issuebridge.h
        migrationbridge.cpp
        migrationbridge.h
        monitorbridge.cpp
        monitorbridge.h
        offersbridge.h
        operationbridge.cpp
        operationbridge.h
        optionbridge.cpp
        optionbridge.h
        pagebridge.cpp
        pagebridge.h
        keyboardbridge.h
        qmlvalue.cpp
        qmlvalue.h
        targetbridge.cpp
        targetbridge.h
        targetfiles.h
        targetoperations.cpp
        targetstart.cpp
        targetstart.h
        targettrial.cpp
        valueschemabridge.cpp
        valueschemabridge.h
)

target_link_libraries(hyprconfig_bridge PUBLIC hyprconfig_core Qt6::Gui Qt6::Qml)
hyprconfig_set_compile_options(hyprconfig_bridge)
