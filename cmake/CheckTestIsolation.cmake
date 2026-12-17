# Run by ctest as the test "test_isolation" (see cmake/TestIsolation.cmake): fails unless HOME
# and the XDG base directories point into the build tree's test home.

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
