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

qt_add_executable(tst_luaescape tst_luaescape.cpp luarunner.h)
target_link_libraries(tst_luaescape PRIVATE hyprconfig_core Qt6::Test)
hyprconfig_set_compile_options(tst_luaescape)

add_test(NAME luaescape COMMAND tst_luaescape)
if(HYPRCONFIG_LUA_EXECUTABLE)
    set_tests_properties(luaescape PROPERTIES
        ENVIRONMENT "HYPRCONFIG_TEST_LUA=${HYPRCONFIG_LUA_EXECUTABLE}"
    )
endif()

qt_add_executable(tst_atomicfile tst_atomicfile.cpp)
target_link_libraries(tst_atomicfile PRIVATE hyprconfig_core Qt6::Test)
hyprconfig_set_compile_options(tst_atomicfile)

add_test(NAME atomicfile COMMAND tst_atomicfile)

qt_add_executable(tst_backupstore tst_backupstore.cpp)
target_link_libraries(tst_backupstore PRIVATE hyprconfig_core Qt6::Test)
hyprconfig_set_compile_options(tst_backupstore)

add_test(NAME backupstore COMMAND tst_backupstore)

qt_add_executable(tst_json tst_json.cpp)
target_link_libraries(tst_json PRIVATE hyprconfig_core Qt6::Test)
# The example schema and translation used by the test (tests/data/schemas/README.md).
target_compile_definitions(tst_json PRIVATE
    HYPRCONFIG_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data"
)
hyprconfig_set_compile_options(tst_json)

add_test(NAME json COMMAND tst_json)

qt_add_executable(tst_applanguage tst_applanguage.cpp)
target_link_libraries(tst_applanguage PRIVATE hyprconfig_core Qt6::Test)
hyprconfig_set_compile_options(tst_applanguage)

add_test(NAME applanguage COMMAND tst_applanguage)

qt_add_executable(tst_confirmedversions tst_confirmedversions.cpp)
target_link_libraries(tst_confirmedversions PRIVATE hyprconfig_core Qt6::Test)
hyprconfig_set_compile_options(tst_confirmedversions)

add_test(NAME confirmedversions COMMAND tst_confirmedversions)

qt_add_executable(tst_jsonwriter tst_jsonwriter.cpp)
target_link_libraries(tst_jsonwriter PRIVATE hyprconfig_core Qt6::Test)
hyprconfig_set_compile_options(tst_jsonwriter)

add_test(NAME jsonwriter COMMAND tst_jsonwriter)

qt_add_executable(tst_versionparse tst_versionparse.cpp)
target_link_libraries(tst_versionparse PRIVATE hyprconfig_core Qt6::Test)
hyprconfig_set_compile_options(tst_versionparse)

add_test(NAME versionparse COMMAND tst_versionparse)

# Fake version programs (docs/testing.md, "hyprctl and the running Hyprland"). One source,
# built once per program it stands in for, each knowing only the arguments the core uses.
add_executable(fake_hyprctl fakes/fake_version_program.cpp)
target_compile_definitions(fake_hyprctl PRIVATE
    FAKE_NAME="fake_hyprctl"
    "FAKE_ARGS=\"-j\", \"version\""
)
hyprconfig_set_compile_options(fake_hyprctl)

add_executable(fake_hyprctl_reload fakes/fake_version_program.cpp)
target_compile_definitions(fake_hyprctl_reload PRIVATE
    FAKE_NAME="fake_hyprctl_reload"
    "FAKE_ARGS=\"reload\""
)
hyprconfig_set_compile_options(fake_hyprctl_reload)

add_executable(fake_hyprctl_monitors fakes/fake_version_program.cpp)
target_compile_definitions(fake_hyprctl_monitors PRIVATE
    FAKE_NAME="fake_hyprctl_monitors"
    "FAKE_ARGS=\"-j\", \"monitors\", \"all\""
)
hyprconfig_set_compile_options(fake_hyprctl_monitors)

add_executable(fake_caelestia_version fakes/fake_version_program.cpp)
target_compile_definitions(fake_caelestia_version PRIVATE
    FAKE_NAME="fake_caelestia_version"
    "FAKE_ARGS=\"-t\""
)
hyprconfig_set_compile_options(fake_caelestia_version)

qt_add_executable(tst_programrun tst_programrun.cpp)
target_link_libraries(tst_programrun PRIVATE hyprconfig_core Qt6::Test)
add_dependencies(tst_programrun fake_hyprctl)
hyprconfig_set_compile_options(tst_programrun)

add_test(NAME programrun COMMAND tst_programrun)
set_tests_properties(programrun PROPERTIES
    ENVIRONMENT "HYPRCONFIG_TEST_HYPRCTL=$<TARGET_FILE:fake_hyprctl>"
)

qt_add_executable(tst_versiondetect tst_versiondetect.cpp)
target_link_libraries(tst_versiondetect PRIVATE hyprconfig_core Qt6::Test)
add_dependencies(tst_versiondetect fake_hyprctl fake_caelestia_version)
hyprconfig_set_compile_options(tst_versiondetect)

add_test(NAME versiondetect COMMAND tst_versiondetect)
set_tests_properties(versiondetect PROPERTIES
    ENVIRONMENT "HYPRCONFIG_TEST_HYPRCTL=$<TARGET_FILE:fake_hyprctl>;HYPRCONFIG_TEST_CAELESTIA_VERSION=$<TARGET_FILE:fake_caelestia_version>"
)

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

qt_add_executable(tst_keyboardnames tst_keyboardnames.cpp)
target_link_libraries(tst_keyboardnames PRIVATE hyprconfig_core Qt6::Test)
hyprconfig_set_compile_options(tst_keyboardnames)

add_test(NAME keyboardnames COMMAND tst_keyboardnames)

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

qt_add_executable(tst_groupfields tst_groupfields.cpp)
target_link_libraries(tst_groupfields PRIVATE hyprconfig_core Qt6::Test)
hyprconfig_set_compile_options(tst_groupfields)

add_test(NAME groupfields COMMAND tst_groupfields)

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

qt_add_executable(tst_schemafolder tst_schemafolder.cpp)
target_link_libraries(tst_schemafolder PRIVATE hyprconfig_core Qt6::Test)
hyprconfig_set_compile_options(tst_schemafolder)

add_test(NAME schemafolder COMMAND tst_schemafolder)
set_tests_properties(schemafolder PROPERTIES
    ENVIRONMENT "HYPRCONFIG_TEST_APP=$<TARGET_FILE:hyprconfig>;HYPRCONFIG_TEST_SCHEMAS=${PROJECT_SOURCE_DIR}/schemas;HYPRCONFIG_TEST_BUILD=${PROJECT_BINARY_DIR};HYPRCONFIG_TEST_BIN=${CMAKE_INSTALL_FULL_BINDIR};HYPRCONFIG_TEST_CMAKE=${CMAKE_COMMAND}"
)

# The app's start, with the schemas it ships and a fake hyprctl.
qt_add_executable(tst_targetstart tst_targetstart.cpp fakemodule.h)
target_link_libraries(tst_targetstart PRIVATE hyprconfig_bridge hyprconfig_hyprland Qt6::Test)
target_compile_definitions(tst_targetstart PRIVATE HYPRCONFIG_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
add_dependencies(tst_targetstart fake_hyprctl fake_hyprctl_query fake_hyprctl_reload)
hyprconfig_set_compile_options(tst_targetstart)

add_test(NAME targetstart COMMAND tst_targetstart)
set_tests_properties(targetstart PROPERTIES
    ENVIRONMENT "HYPRCONFIG_TEST_HYPRCTL=$<TARGET_FILE:fake_hyprctl>;HYPRCONFIG_TEST_HYPRCTL_QUERY=$<TARGET_FILE:fake_hyprctl_query>;HYPRCONFIG_TEST_HYPRCTL_RELOAD=$<TARGET_FILE:fake_hyprctl_reload>"
)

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

# ---- QML controls (#18), tested against the fake bridge ---------------------------------------
find_package(Qt6 REQUIRED COMPONENTS Quick QuickControls2 QuickTest)

# A second copy of the controls, compiled against the fake bridge. These modules have the same URIs
# as the ones of the app, so they go to a folder of their own.
set(QT_QML_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/qml-fake")

add_subdirectory(fakes/bridge)
set(HYPRCONFIG_CONTROLS_TARGET hyprconfig_fakecontrols)
set(HYPRCONFIG_CONTROLS_BRIDGE hyprconfig_fakebridge)
add_subdirectory(${PROJECT_SOURCE_DIR}/qml/controls ${CMAKE_CURRENT_BINARY_DIR}/controls)

qt_add_executable(tst_qmlcontrols qml/controls/tst_qmlcontrols.cpp)
target_link_libraries(tst_qmlcontrols PRIVATE
    hyprconfig_fakebridgeplugin hyprconfig_fakecontrolsplugin
    Qt6::Quick Qt6::QuickControls2 Qt6::QuickTest
)
target_compile_definitions(tst_qmlcontrols PRIVATE
    QUICK_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/qml/controls"
)
hyprconfig_set_compile_options(tst_qmlcontrols)

add_test(NAME qmlcontrols COMMAND tst_qmlcontrols)
# No display in CI: render offscreen, in software. Fusion is the app's own fallback style.
set_tests_properties(qmlcontrols PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QT_QUICK_CONTROLS_STYLE=Fusion"
)

# ---- The main window (#91), tested against the real bridge --------------------------------------
qt_add_executable(tst_qmlwindow
    qml/window/tst_qmlwindow.cpp qml/window/bench.cpp qml/window/bench.h fakemodule.h
)
target_include_directories(tst_qmlwindow PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(tst_qmlwindow PRIVATE
    hyprconfig_bridge hyprconfig_bridgeplugin hyprconfig_controlsplugin hyprconfig_windowplugin
    Qt6::Quick Qt6::QuickControls2 Qt6::QuickTest
)
target_compile_definitions(tst_qmlwindow PRIVATE
    QUICK_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/qml/window"
    # The example schema (tests/data/schemas/README.md).
    HYPRCONFIG_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data"
)
hyprconfig_set_compile_options(tst_qmlwindow)

add_test(NAME qmlwindow COMMAND tst_qmlwindow)
set_tests_properties(qmlwindow PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QT_QUICK_CONTROLS_STYLE=Fusion"
)

qt_add_executable(tst_optionrules tst_optionrules.cpp)
target_link_libraries(tst_optionrules PRIVATE hyprconfig_core Qt6::Test)
hyprconfig_set_compile_options(tst_optionrules)

add_test(NAME optionrules COMMAND tst_optionrules)

qt_add_executable(tst_optionsearch tst_optionsearch.cpp)
target_link_libraries(tst_optionsearch PRIVATE hyprconfig_core Qt6::Test)
hyprconfig_set_compile_options(tst_optionsearch)

add_test(NAME optionsearch COMMAND tst_optionsearch)

qt_add_executable(tst_optionvalues tst_optionvalues.cpp)
target_link_libraries(tst_optionvalues PRIVATE hyprconfig_core Qt6::Test)
hyprconfig_set_compile_options(tst_optionvalues)

add_test(NAME optionvalues COMMAND tst_optionvalues)

qt_add_executable(tst_luawriter tst_luawriter.cpp luarunner.h)
target_link_libraries(tst_luawriter PRIVATE hyprconfig_core hyprconfig_hyprland Qt6::Test)
hyprconfig_set_compile_options(tst_luawriter)

add_test(NAME luawriter COMMAND tst_luawriter)
if(HYPRCONFIG_LUA_EXECUTABLE)
    set_tests_properties(luawriter PROPERTIES
        ENVIRONMENT "HYPRCONFIG_TEST_LUA=${HYPRCONFIG_LUA_EXECUTABLE}"
    )
endif()

qt_add_executable(tst_listcalls tst_listcalls.cpp listcallstext.h luarunner.h)
target_link_libraries(tst_listcalls PRIVATE hyprconfig_core hyprconfig_hyprland Qt6::Test)
target_compile_definitions(tst_listcalls PRIVATE
    HYPRCONFIG_SCHEMA_DIR="${PROJECT_SOURCE_DIR}/schemas"
)
hyprconfig_set_compile_options(tst_listcalls)

add_test(NAME listcalls COMMAND tst_listcalls)
if(HYPRCONFIG_LUA_EXECUTABLE)
    set_tests_properties(listcalls PROPERTIES
        ENVIRONMENT "HYPRCONFIG_TEST_LUA=${HYPRCONFIG_LUA_EXECUTABLE}"
    )
endif()

qt_add_executable(tst_commandcalls
    tst_commandcalls.cpp commandschema.h listcallstext.h luarunner.h
)
target_link_libraries(tst_commandcalls PRIVATE hyprconfig_core hyprconfig_hyprland Qt6::Test)
target_compile_definitions(tst_commandcalls PRIVATE
    HYPRCONFIG_SCHEMA_DIR="${PROJECT_SOURCE_DIR}/schemas"
)
hyprconfig_set_compile_options(tst_commandcalls)

add_test(NAME commandcalls COMMAND tst_commandcalls)
if(HYPRCONFIG_LUA_EXECUTABLE)
    set_tests_properties(commandcalls PROPERTIES
        ENVIRONMENT "HYPRCONFIG_TEST_LUA=${HYPRCONFIG_LUA_EXECUTABLE}"
    )
endif()

qt_add_executable(tst_rulecalls tst_rulecalls.cpp listcallstext.h luarunner.h)
target_link_libraries(tst_rulecalls PRIVATE hyprconfig_core hyprconfig_hyprland Qt6::Test)
target_compile_definitions(tst_rulecalls PRIVATE
    HYPRCONFIG_SCHEMA_DIR="${PROJECT_SOURCE_DIR}/schemas"
)
hyprconfig_set_compile_options(tst_rulecalls)

add_test(NAME rulecalls COMMAND tst_rulecalls)
if(HYPRCONFIG_LUA_EXECUTABLE)
    set_tests_properties(rulecalls PROPERTIES
        ENVIRONMENT "HYPRCONFIG_TEST_LUA=${HYPRCONFIG_LUA_EXECUTABLE}"
    )
endif()

qt_add_executable(tst_devicecalls tst_devicecalls.cpp listcallstext.h luarunner.h)
target_link_libraries(tst_devicecalls PRIVATE hyprconfig_core hyprconfig_hyprland Qt6::Test)
target_compile_definitions(tst_devicecalls PRIVATE
    HYPRCONFIG_SCHEMA_DIR="${PROJECT_SOURCE_DIR}/schemas"
)
hyprconfig_set_compile_options(tst_devicecalls)

add_test(NAME devicecalls COMMAND tst_devicecalls)
if(HYPRCONFIG_LUA_EXECUTABLE)
    set_tests_properties(devicecalls PROPERTIES
        ENVIRONMENT "HYPRCONFIG_TEST_LUA=${HYPRCONFIG_LUA_EXECUTABLE}"
    )
endif()

qt_add_executable(tst_animationcalls tst_animationcalls.cpp listcallstext.h luarunner.h)
target_link_libraries(tst_animationcalls PRIVATE hyprconfig_core hyprconfig_hyprland Qt6::Test)
target_compile_definitions(tst_animationcalls PRIVATE
    HYPRCONFIG_SCHEMA_DIR="${PROJECT_SOURCE_DIR}/schemas"
)
hyprconfig_set_compile_options(tst_animationcalls)

add_test(NAME animationcalls COMMAND tst_animationcalls)
if(HYPRCONFIG_LUA_EXECUTABLE)
    set_tests_properties(animationcalls PROPERTIES
        ENVIRONMENT "HYPRCONFIG_TEST_LUA=${HYPRCONFIG_LUA_EXECUTABLE}"
    )
endif()

qt_add_executable(tst_storedcolor tst_storedcolor.cpp)
target_link_libraries(tst_storedcolor PRIVATE hyprconfig_core Qt6::Test)
hyprconfig_set_compile_options(tst_storedcolor)

add_test(NAME storedcolor COMMAND tst_storedcolor)

qt_add_executable(tst_targetfile tst_targetfile.cpp)
target_link_libraries(tst_targetfile PRIVATE hyprconfig_core Qt6::Test)
hyprconfig_set_compile_options(tst_targetfile)

add_test(NAME targetfile COMMAND tst_targetfile)

qt_add_executable(tst_targetedit tst_targetedit.cpp)
target_link_libraries(tst_targetedit PRIVATE hyprconfig_core Qt6::Test)
hyprconfig_set_compile_options(tst_targetedit)

add_test(NAME targetedit COMMAND tst_targetedit)

qt_add_executable(tst_module tst_module.cpp fakemodule.h)
target_link_libraries(tst_module PRIVATE hyprconfig_core Qt6::Test)
hyprconfig_set_compile_options(tst_module)

add_test(NAME module COMMAND tst_module)

qt_add_executable(tst_outsidevalues tst_outsidevalues.cpp fakemodule.h)
target_link_libraries(tst_outsidevalues PRIVATE hyprconfig_core Qt6::Test)
hyprconfig_set_compile_options(tst_outsidevalues)

add_test(NAME outsidevalues COMMAND tst_outsidevalues)

qt_add_executable(tst_filewatch tst_filewatch.cpp)
target_link_libraries(tst_filewatch PRIVATE hyprconfig_core Qt6::Test)
hyprconfig_set_compile_options(tst_filewatch)

add_test(NAME filewatch COMMAND tst_filewatch)

qt_add_executable(tst_targetstore tst_targetstore.cpp fakemodule.h largewrites.h)
target_link_libraries(tst_targetstore PRIVATE hyprconfig_core Qt6::Test)
hyprconfig_set_compile_options(tst_targetstore)

add_test(NAME targetstore COMMAND tst_targetstore)

qt_add_executable(tst_hyprlandmodule tst_hyprlandmodule.cpp)
target_link_libraries(tst_hyprlandmodule PRIVATE hyprconfig_core hyprconfig_hyprland Qt6::Test)
add_dependencies(tst_hyprlandmodule fake_hyprctl_reload)
hyprconfig_set_compile_options(tst_hyprlandmodule)

add_test(NAME hyprlandmodule COMMAND tst_hyprlandmodule)
set_tests_properties(hyprlandmodule PROPERTIES
    ENVIRONMENT "HYPRCONFIG_TEST_HYPRCTL=$<TARGET_FILE:fake_hyprctl_reload>"
)

qt_add_executable(tst_monitorreader tst_monitorreader.cpp)
target_link_libraries(tst_monitorreader PRIVATE hyprconfig_core hyprconfig_hyprland Qt6::Test)
add_dependencies(tst_monitorreader fake_hyprctl_monitors)
hyprconfig_set_compile_options(tst_monitorreader)

add_test(NAME monitorreader COMMAND tst_monitorreader)
set_tests_properties(monitorreader PROPERTIES
    ENVIRONMENT "HYPRCONFIG_TEST_HYPRCTL=$<TARGET_FILE:fake_hyprctl_monitors>"
)

add_executable(fake_hyprctl_query fakes/fake_hyprctl_query.cpp)
hyprconfig_set_compile_options(fake_hyprctl_query)

qt_add_executable(tst_listanswer tst_listanswer.cpp)
target_link_libraries(tst_listanswer PRIVATE hyprconfig_core hyprconfig_hyprland Qt6::Test)
hyprconfig_set_compile_options(tst_listanswer)

add_test(NAME listanswer COMMAND tst_listanswer)

qt_add_executable(tst_hyprlandlists tst_hyprlandlists.cpp commandschema.h)
target_link_libraries(tst_hyprlandlists PRIVATE hyprconfig_bridge hyprconfig_hyprland Qt6::Test)
add_dependencies(tst_hyprlandlists fake_hyprctl_query)
target_compile_definitions(tst_hyprlandlists PRIVATE
    HYPRCONFIG_SCHEMA_DIR="${PROJECT_SOURCE_DIR}/schemas"
)
hyprconfig_set_compile_options(tst_hyprlandlists)

add_test(NAME hyprlandlists COMMAND tst_hyprlandlists)
set_tests_properties(hyprlandlists PROPERTIES
    ENVIRONMENT "HYPRCONFIG_TEST_HYPRCTL=$<TARGET_FILE:fake_hyprctl_query>"
)

qt_add_executable(tst_optionquery tst_optionquery.cpp)
target_link_libraries(tst_optionquery PRIVATE hyprconfig_core hyprconfig_hyprland Qt6::Test)
add_dependencies(tst_optionquery fake_hyprctl_query)
target_compile_definitions(tst_optionquery PRIVATE
    HYPRCONFIG_SCHEMA_DIR="${PROJECT_SOURCE_DIR}/schemas"
)
hyprconfig_set_compile_options(tst_optionquery)

add_test(NAME optionquery COMMAND tst_optionquery)
set_tests_properties(optionquery PROPERTIES
    ENVIRONMENT "HYPRCONFIG_TEST_HYPRCTL=$<TARGET_FILE:fake_hyprctl_query>"
)

qt_add_executable(tst_migrate tst_migrate.cpp)
target_link_libraries(tst_migrate PRIVATE hyprconfig_core Qt6::Test)
hyprconfig_set_compile_options(tst_migrate)

add_test(NAME migrate COMMAND tst_migrate)

qt_add_executable(tst_bridge tst_bridge.cpp watch.h)
target_link_libraries(tst_bridge PRIVATE hyprconfig_bridge hyprconfig_bridgeplugin Qt6::Test)
# The example schema (tests/data/schemas/README.md).
target_compile_definitions(tst_bridge PRIVATE
    HYPRCONFIG_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data"
)
hyprconfig_set_compile_options(tst_bridge)

add_test(NAME bridge COMMAND tst_bridge)

qt_add_executable(tst_targetoperations
    tst_targetoperations.cpp fakemodule.h largewrites.h watch.h
)
target_link_libraries(tst_targetoperations PRIVATE
    hyprconfig_bridge hyprconfig_bridgeplugin Qt6::Test
)
hyprconfig_set_compile_options(tst_targetoperations)

add_test(NAME targetoperations COMMAND tst_targetoperations)

qt_add_executable(tst_chosencommands tst_chosencommands.cpp fakemodule.h)
target_link_libraries(tst_chosencommands PRIVATE
    hyprconfig_bridge hyprconfig_bridgeplugin Qt6::Test
)
hyprconfig_set_compile_options(tst_chosencommands)

add_test(NAME chosencommands COMMAND tst_chosencommands)

qt_add_executable(tst_installedprograms tst_installedprograms.cpp)
target_link_libraries(tst_installedprograms PRIVATE hyprconfig_core Qt6::Test)
hyprconfig_set_compile_options(tst_installedprograms)

add_test(NAME installedprograms COMMAND tst_installedprograms)

qt_add_executable(tst_targettrial tst_targettrial.cpp fakemodule.h)
target_link_libraries(tst_targettrial PRIVATE hyprconfig_bridge Qt6::Test)
hyprconfig_set_compile_options(tst_targettrial)

add_test(NAME targettrial COMMAND tst_targettrial)
