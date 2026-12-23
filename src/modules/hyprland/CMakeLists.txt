# The Hyprland module. For now, only what the core has to know to load its options.
qt_add_library(hyprconfig_hyprland STATIC
    hyprland.cpp
    hyprland.h
)
target_link_libraries(hyprconfig_hyprland PUBLIC hyprconfig_core)
hyprconfig_set_compile_options(hyprconfig_hyprland)
