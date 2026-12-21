qt_add_library(hyprconfig_core STATIC
    issue.cpp
    issue.h
    json.cpp
    json.h
    luaescape.cpp
    luaescape.h
    scalarcheck.cpp
    scalarcheck.h
    scalarschema.cpp
    scalarschema.h
    schemachoice.cpp
    schemachoice.h
    schemakeywords.cpp
    schemakeywords.h
    schemasyntax.cpp
    schemasyntax.h
    valueschema.cpp
    valueschema.h
    versiondetect.cpp
    versiondetect.h
)

# Headers are included as "core/<file>.h".
target_include_directories(hyprconfig_core PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(hyprconfig_core PUBLIC Qt6::Core)
hyprconfig_set_compile_options(hyprconfig_core)
