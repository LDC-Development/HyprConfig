# Run by ctest as the test "test_isolation" (see cmake/TestIsolation.cmake): fails unless HOME,
# the XDG base directories and XDG_RUNTIME_DIR point into the build tree's test home, and
# HYPRLAND_INSTANCE_SIGNATURE is not set.

function(expect variable value)
    if(NOT "$ENV{${variable}}" STREQUAL "${value}")
        message(FATAL_ERROR
            "${variable} is '$ENV{${variable}}', expected '${value}': "
            "tests are not isolated from the real home directory")
    endif()
endfunction()

expect(HOME "${EXPECTED_HOME}")
expect(XDG_CONFIG_HOME "${EXPECTED_HOME}/.config")
expect(XDG_DATA_HOME "${EXPECTED_HOME}/.local/share")
expect(XDG_STATE_HOME "${EXPECTED_HOME}/.local/state")
expect(XDG_CACHE_HOME "${EXPECTED_HOME}/.cache")
expect(XDG_RUNTIME_DIR "${EXPECTED_HOME}/runtime")

if(NOT IS_DIRECTORY "${EXPECTED_HOME}/runtime")
    message(FATAL_ERROR "XDG_RUNTIME_DIR '${EXPECTED_HOME}/runtime' does not exist")
endif()

if(DEFINED ENV{HYPRLAND_INSTANCE_SIGNATURE})
    message(FATAL_ERROR
        "HYPRLAND_INSTANCE_SIGNATURE is set: tests could reach the running Hyprland")
endif()
