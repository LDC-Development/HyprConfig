# The Hyprland module. For now, what the core has to know to load its options, and the text of the
# file it writes.
qt_add_library(hyprconfig_hyprland STATIC
    configtext.cpp
    configtext.h
    hyprland.cpp
    hyprland.h
)
target_link_libraries(hyprconfig_hyprland PUBLIC hyprconfig_core)
hyprconfig_set_compile_options(hyprconfig_hyprland)
