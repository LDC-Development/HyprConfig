# A test-only stand-in for the bridge (docs/contracts/ui-bridge.md), in the QML module
# HyprConfig.Core, so the controls in qml/controls/ can be tested before the real bridge exists.
# It uses the real core readers and checks, so values are refused the way the core refuses them.
# Never linked into the app.

qt_add_library(hyprconfig_fakebridge STATIC)

qt_add_qml_module(hyprconfig_fakebridge
    URI HyprConfig.Core
    VERSION 1.0
    SOURCES
        fakebridge.cpp
        fakebridge.h
        fakeschema.cpp
        fakeschema.h
)

target_link_libraries(hyprconfig_fakebridge PUBLIC hyprconfig_core Qt6::Core Qt6::Gui Qt6::Qml)
# The example schema that FakeBridge.exampleOption() reads (tests/data/schemas/README.md).
target_compile_definitions(hyprconfig_fakebridge PRIVATE
    HYPRCONFIG_TEST_DATA_DIR="${PROJECT_SOURCE_DIR}/tests/data"
)
hyprconfig_set_compile_options(hyprconfig_fakebridge)
