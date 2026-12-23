qt_add_library(hyprconfig_core STATIC
    atomicfile.cpp
    atomicfile.h
    backupstore.cpp
    backupstore.h
    characters.h
    confirmedversions.cpp
    confirmedversions.h
    duplicates.cpp
    duplicates.h
    issue.cpp
    issue.h
    json.cpp
    json.h
    jsonwriter.cpp
    jsonwriter.h
    luaescape.cpp
    luaescape.h
    migrate.cpp
    migrate.h
    luawriter.cpp
    luawriter.h
    optionrules.cpp
    optionrules.h
    optionsearch.cpp
    optionsearch.h
    optionvalues.cpp
    optionvalues.h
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
target_link_libraries(hyprconfig_core PUBLIC Qt6::Core)
hyprconfig_set_compile_options(hyprconfig_core)

# What QML sees of the core, in a library of its own.
add_subdirectory(bridge)
