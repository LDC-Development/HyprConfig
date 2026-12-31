qt_add_library(hyprconfig_core STATIC
    applanguage.cpp
    applanguage.h
    appplaces.cpp
    appplaces.h
    atomicfile.cpp
    atomicfile.h
    backupstore.cpp
    backupstore.h
    characters.h
    chosencommand.cpp
    chosencommand.h
    commandtext.cpp
    commandtext.h
    confirmedversions.cpp
    confirmedversions.h
    duplicates.cpp
    duplicates.h
    filewatch.cpp
    filewatch.h
    installedprograms.cpp
    installedprograms.h
    groupfields.cpp
    groupfields.h
    issue.cpp
    issue.h
    itemcommands.cpp
    itemcommands.h
    json.cpp
    json.h
    jsonwriter.cpp
    jsonwriter.h
    keyboardnames.cpp
    keyboardnames.h
    luacall.cpp
    luacall.h
    luaescape.cpp
    luaescape.h
    migrate.cpp
    migrate.h
    luawriter.cpp
    luawriter.h
    module.cpp
    module.h
    modulecall.cpp
    modulecall.h
    modulecheck.cpp
    modulecheck.h
    monitors.h
    optionrules.cpp
    optionrules.h
    optionsearch.cpp
    optionsearch.h
    optionvalues.cpp
    optionvalues.h
    ownstate.cpp
    ownstate.h
    outsidecall.cpp
    outsidecall.h
    outsidevalues.cpp
    outsidevalues.h
    programrun.cpp
    programrun.h
    scalarcheck.cpp
    scalarcheck.h
    scalarschema.cpp
    scalarschema.h
    schemabindings.cpp
    schemabindings.h
    schemacatalog.cpp
    schemacatalog.h
    schemachoice.cpp
    schemachoice.h
    schemafolder.cpp
    schemafolder.h
    schemakeywords.cpp
    schemakeywords.h
    schemaloader.cpp
    schemaloader.h
    schemamigrations.cpp
    schemamigrations.h
    schemastorage.cpp
    schemastorage.h
    schemasyntax.cpp
    schemasyntax.h
    schematext.cpp
    schematext.h
    schematranslation.cpp
    schematranslation.h
    storedcolor.cpp
    storedcolor.h
    targetedit.cpp
    targetedit.h
    targetfile.cpp
    targetfile.h
    targetstore.cpp
    targetstore.h
    trialcall.cpp
    trialcall.h
    valuecheck.cpp
    valuecheck.h
    valueedit.cpp
    valueedit.h
    valueschema.cpp
    valueschema.h
    versiondetect.cpp
    versiondetect.h
)

# Headers are included as "core/<file>.h".
target_include_directories(hyprconfig_core PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(hyprconfig_core PUBLIC Qt6::Core PRIVATE PkgConfig::XKBREGISTRY)
hyprconfig_set_compile_options(hyprconfig_core)

# Where the schemas are, seen from the folder of the installed program. A relative path, so the app
# also works when its whole folder is somewhere else, as in a package that is being built.
file(RELATIVE_PATH schemas_from_bin
    "${CMAKE_INSTALL_FULL_BINDIR}" "${CMAKE_INSTALL_FULL_DATADIR}/hyprconfig/schemas"
)
set_source_files_properties(schemafolder.cpp PROPERTIES
    COMPILE_DEFINITIONS "HYPRCONFIG_SCHEMAS_FROM_BIN=\"${schemas_from_bin}\""
)

# Where the system keeps the list of keyboard layouts.
pkg_get_variable(xkb_folder xkeyboard-config xkb_base)
if(NOT xkb_folder)
    set(xkb_folder "/usr/share/X11/xkb")
endif()
set_source_files_properties(keyboardnames.cpp PROPERTIES
    COMPILE_DEFINITIONS "HYPRCONFIG_XKB_FOLDER=\"${xkb_folder}\""
)

# What QML sees of the core, in a library of its own.
add_subdirectory(bridge)
