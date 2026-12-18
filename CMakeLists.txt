cmake_minimum_required(VERSION 3.21)

project(HyprConfig VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(HYPRCONFIG_SANITIZE "Build with address and undefined-behaviour sanitizers" OFF)

find_package(Qt6 6.5 REQUIRED COMPONENTS Core Gui Qml Quick)
qt_standard_project_setup()

enable_testing()
# Every test run by ctest gets a temporary HOME, never the real one.
include(cmake/TestIsolation.cmake)

qt_add_executable(hyprconfig
    src/main.cpp
)

qt_add_qml_module(hyprconfig
    URI HyprConfig
    VERSION 1.0
    QML_FILES
        qml/Main.qml
)

target_link_libraries(hyprconfig PRIVATE Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick)

target_compile_options(hyprconfig PRIVATE -Wall -Wextra -Wpedantic)

if(HYPRCONFIG_SANITIZE)
    target_compile_options(hyprconfig PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(hyprconfig PRIVATE -fsanitize=address,undefined)
endif()

install(TARGETS hyprconfig RUNTIME DESTINATION bin)
