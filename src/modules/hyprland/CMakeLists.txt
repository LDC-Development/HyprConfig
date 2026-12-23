# The Hyprland module. For now, only the text of the file it writes.
qt_add_library(hyprconfig_hyprland STATIC
    configtext.cpp
    configtext.h
)
target_link_libraries(hyprconfig_hyprland PUBLIC hyprconfig_core)
hyprconfig_set_compile_options(hyprconfig_hyprland)
