# The Hyprland module (docs/hyprland-module.md).
qt_add_library(hyprconfig_hyprland STATIC
    animationcalls.cpp
    animationcalls.h
    callfields.cpp
    callfields.h
    commandcalls.cpp
    commandcalls.h
    configtext.cpp
    configtext.h
    devicecalls.cpp
    devicecalls.h
    gesturecalls.cpp
    gesturecalls.h
    hyprland.cpp
    hyprland.h
    hyprlandmodule.cpp
    hyprlandmodule.h
    listanswer.cpp
    listanswer.h
    listcalls.cpp
    listcalls.h
    monitorreader.cpp
    monitorreader.h
    optionanswer.cpp
    optionanswer.h
    optionquery.cpp
    optionquery.h
    rulecalls.cpp
    rulecalls.h
    shortcutcalls.cpp
    shortcutcalls.h
    trialrequest.cpp
    trialrequest.h
)
target_link_libraries(hyprconfig_hyprland PUBLIC hyprconfig_core)
hyprconfig_set_compile_options(hyprconfig_hyprland)
