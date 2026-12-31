# The Hyprland module (docs/hyprland-module.md).
qt_add_library(hyprconfig_hyprland STATIC
    configtext.cpp
    configtext.h
    hyprland.cpp
    hyprland.h
    hyprlandmodule.cpp
    hyprlandmodule.h
    listcalls.cpp
    listcalls.h
    monitorreader.cpp
    monitorreader.h
    optionanswer.cpp
    optionanswer.h
    optionquery.cpp
    optionquery.h
    trialrequest.cpp
    trialrequest.h
)
target_link_libraries(hyprconfig_hyprland PUBLIC hyprconfig_core)
hyprconfig_set_compile_options(hyprconfig_hyprland)
