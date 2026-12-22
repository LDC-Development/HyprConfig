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

qt_add_executable(tst_json tst_json.cpp)
target_link_libraries(tst_json PRIVATE hyprconfig_core Qt6::Test)
# The example schema and translation used by the test (tests/data/schemas/README.md).
target_compile_definitions(tst_json PRIVATE
    HYPRCONFIG_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data"
)
hyprconfig_set_compile_options(tst_json)

add_test(NAME json COMMAND tst_json)

qt_add_executable(tst_schemasyntax tst_schemasyntax.cpp)
target_link_libraries(tst_schemasyntax PRIVATE hyprconfig_core Qt6::Test)
hyprconfig_set_compile_options(tst_schemasyntax)

add_test(NAME schemasyntax COMMAND tst_schemasyntax)
if(HYPRCONFIG_LUA_EXECUTABLE)
    set_tests_properties(schemasyntax PROPERTIES
        ENVIRONMENT "HYPRCONFIG_TEST_LUA=${HYPRCONFIG_LUA_EXECUTABLE}"
    )
endif()

qt_add_executable(tst_schematext tst_schematext.cpp)
target_link_libraries(tst_schematext PRIVATE hyprconfig_core Qt6::Test)
hyprconfig_set_compile_options(tst_schematext)

add_test(NAME schematext COMMAND tst_schematext)

qt_add_executable(tst_scalarcheck tst_scalarcheck.cpp)
target_link_libraries(tst_scalarcheck PRIVATE hyprconfig_core Qt6::Test)
hyprconfig_set_compile_options(tst_scalarcheck)

add_test(NAME scalarcheck COMMAND tst_scalarcheck)

qt_add_executable(tst_scalarschema tst_scalarschema.cpp)
target_link_libraries(tst_scalarschema PRIVATE hyprconfig_core Qt6::Test)
# The example schema (tests/data/schemas/README.md).
target_compile_definitions(tst_scalarschema PRIVATE
    HYPRCONFIG_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data"
)
hyprconfig_set_compile_options(tst_scalarschema)

add_test(NAME scalarschema COMMAND tst_scalarschema)

qt_add_executable(tst_valueschema tst_valueschema.cpp)
target_link_libraries(tst_valueschema PRIVATE hyprconfig_core Qt6::Test)
# The example schema (tests/data/schemas/README.md).
target_compile_definitions(tst_valueschema PRIVATE
    HYPRCONFIG_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data"
)
hyprconfig_set_compile_options(tst_valueschema)

add_test(NAME valueschema COMMAND tst_valueschema)

qt_add_executable(tst_valuecheck tst_valuecheck.cpp)
target_link_libraries(tst_valuecheck PRIVATE hyprconfig_core Qt6::Test)
# The example schema (tests/data/schemas/README.md).
target_compile_definitions(tst_valuecheck PRIVATE
    HYPRCONFIG_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data"
)
hyprconfig_set_compile_options(tst_valuecheck)

add_test(NAME valuecheck COMMAND tst_valuecheck)

qt_add_executable(tst_valueedit tst_valueedit.cpp)
target_link_libraries(tst_valueedit PRIVATE hyprconfig_core Qt6::Test)
hyprconfig_set_compile_options(tst_valueedit)

add_test(NAME valueedit COMMAND tst_valueedit)

qt_add_executable(tst_schemacatalog tst_schemacatalog.cpp)
target_link_libraries(tst_schemacatalog PRIVATE hyprconfig_core Qt6::Test)
# The example schema (tests/data/schemas/README.md).
target_compile_definitions(tst_schemacatalog PRIVATE
    HYPRCONFIG_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data"
)
hyprconfig_set_compile_options(tst_schemacatalog)

add_test(NAME schemacatalog COMMAND tst_schemacatalog)

qt_add_executable(tst_schemabindings tst_schemabindings.cpp)
target_link_libraries(tst_schemabindings PRIVATE hyprconfig_core Qt6::Test)
# The example schema (tests/data/schemas/README.md).
target_compile_definitions(tst_schemabindings PRIVATE
    HYPRCONFIG_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data"
)
hyprconfig_set_compile_options(tst_schemabindings)

add_test(NAME schemabindings COMMAND tst_schemabindings)

qt_add_executable(tst_schemamigrations tst_schemamigrations.cpp)
target_link_libraries(tst_schemamigrations PRIVATE hyprconfig_core Qt6::Test)
# The example schema (tests/data/schemas/README.md).
target_compile_definitions(tst_schemamigrations PRIVATE
    HYPRCONFIG_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data"
)
hyprconfig_set_compile_options(tst_schemamigrations)

add_test(NAME schemamigrations COMMAND tst_schemamigrations)

qt_add_executable(tst_schemaloader tst_schemaloader.cpp)
target_link_libraries(tst_schemaloader PRIVATE hyprconfig_core Qt6::Test)
hyprconfig_set_compile_options(tst_schemaloader)

add_test(NAME schemaloader COMMAND tst_schemaloader)

qt_add_executable(tst_schematranslation tst_schematranslation.cpp)
target_link_libraries(tst_schematranslation PRIVATE hyprconfig_core Qt6::Test)
hyprconfig_set_compile_options(tst_schematranslation)

add_test(NAME schematranslation COMMAND tst_schematranslation)

qt_add_executable(tst_schemaconformance tst_schemaconformance.cpp)
target_link_libraries(tst_schemaconformance PRIVATE hyprconfig_core Qt6::Test)
# The cases shared with tools/check_schemas.py (tests/data/schemas/conformance/README.md), and the
# schemas the app ships.
target_compile_definitions(tst_schemaconformance PRIVATE
    HYPRCONFIG_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data"
    HYPRCONFIG_SOURCE_DIR="${PROJECT_SOURCE_DIR}"
)
hyprconfig_set_compile_options(tst_schemaconformance)

add_test(NAME schemaconformance COMMAND tst_schemaconformance)

qt_add_executable(tst_optionrules tst_optionrules.cpp)
target_link_libraries(tst_optionrules PRIVATE hyprconfig_core Qt6::Test)
hyprconfig_set_compile_options(tst_optionrules)

add_test(NAME optionrules COMMAND tst_optionrules)

qt_add_executable(tst_optionvalues tst_optionvalues.cpp)
target_link_libraries(tst_optionvalues PRIVATE hyprconfig_core Qt6::Test)
hyprconfig_set_compile_options(tst_optionvalues)

add_test(NAME optionvalues COMMAND tst_optionvalues)

qt_add_executable(tst_bridge tst_bridge.cpp)
target_link_libraries(tst_bridge PRIVATE hyprconfig_bridge hyprconfig_bridgeplugin Qt6::Test)
# The example schema (tests/data/schemas/README.md).
target_compile_definitions(tst_bridge PRIVATE
    HYPRCONFIG_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data"
)
hyprconfig_set_compile_options(tst_bridge)

add_test(NAME bridge COMMAND tst_bridge)
