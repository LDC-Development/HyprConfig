find_package(Qt6 REQUIRED COMPONENTS Test)

# Optional: a real Lua interpreter for the escaping round-trip test. Hyprland embeds Lua 5.5.
# When none is found, that one test function is skipped; the other tests still run.
find_program(HYPRCONFIG_LUA_EXECUTABLE
    NAMES lua5.5 lua
    DOC "Lua interpreter used by the Lua string escaping round-trip test (optional)"
)
if(HYPRCONFIG_LUA_EXECUTABLE)
    message(STATUS "Lua round-trip test uses: ${HYPRCONFIG_LUA_EXECUTABLE}")
else()
    message(STATUS "Lua not found: the Lua round-trip test will be skipped")
endif()

qt_add_executable(tst_luaescape tst_luaescape.cpp)
target_link_libraries(tst_luaescape PRIVATE hyprconfig_core Qt6::Test)
hyprconfig_set_compile_options(tst_luaescape)

add_test(NAME luaescape COMMAND tst_luaescape)
if(HYPRCONFIG_LUA_EXECUTABLE)
    set_tests_properties(luaescape PROPERTIES
        ENVIRONMENT "HYPRCONFIG_TEST_LUA=${HYPRCONFIG_LUA_EXECUTABLE}"
    )
endif()
