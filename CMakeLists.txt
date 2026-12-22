cmake_minimum_required(VERSION 3.21)

project(HyprConfig VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(HYPRCONFIG_SANITIZE "Build with address and undefined-behaviour sanitizers" OFF)
option(HYPRCONFIG_BUILD_TESTS "Build the automated tests" ON)

find_package(Qt6 6.5 REQUIRED COMPONENTS Core Gui Qml Quick QuickControls2)
# REQUIRES 6.5 turns on the Qt policy that puts QML modules under :/qt/qml, where the engine looks
# for them. Without it the app only starts from the build tree, next to the generated qmldir.
qt_standard_project_setup(REQUIRES 6.5)

enable_testing()
# Every test run by ctest gets a temporary HOME, never the real one.
include(cmake/TestIsolation.cmake)

# Warnings and sanitizers shared by every target of the project.
function(hyprconfig_set_compile_options target)
    target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
    if(HYPRCONFIG_SANITIZE)
        target_compile_options(${target} PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
        target_link_options(${target} PRIVATE -fsanitize=address,undefined)
    endif()
endfunction()

# QML modules land in one folder of the build tree, by their URI, where the build finds the types of
# the modules that another one imports.
set(QT_QML_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}")

# The core is a library separate from the UI, so a CLI can reuse it later.
add_subdirectory(src/core)

# The UI, in QML modules that the app and the tests share.
add_subdirectory(qml/controls)
add_subdirectory(qml/window)

qt_add_executable(hyprconfig
    src/main.cpp
)

qt_add_qml_module(hyprconfig
    URI HyprConfig
    VERSION 1.0
    QML_FILES
        qml/Main.qml
)

target_link_libraries(hyprconfig PRIVATE
    hyprconfig_core hyprconfig_bridge hyprconfig_bridgeplugin
    hyprconfig_controlsplugin hyprconfig_windowplugin
    Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickControls2
)
hyprconfig_set_compile_options(hyprconfig)
# Main.qml is compiled against the types of the window module.
add_dependencies(hyprconfig hyprconfig_window)

if(HYPRCONFIG_BUILD_TESTS)
    add_subdirectory(tests)

    # The app starts from a copy outside the build tree, as it does once installed.
    add_test(NAME app_starts
        COMMAND "${CMAKE_COMMAND}" "-DAPP=$<TARGET_FILE:hyprconfig>"
                -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/CheckAppStarts.cmake"
    )
    set_tests_properties(app_starts PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QT_FORCE_STDERR_LOGGING=1"
    )
endif()

include(GNUInstallDirs)
install(TARGETS hyprconfig RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
install(FILES packaging/hyprconfig.desktop DESTINATION "${CMAKE_INSTALL_DATADIR}/applications")
