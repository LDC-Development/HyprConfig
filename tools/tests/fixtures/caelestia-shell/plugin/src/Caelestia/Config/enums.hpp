#pragma once

namespace caelestia::shell::config {

#define ENUM(Name, ...)                                                                                                \
    namespace Name {                                                                                                   \
    enum Enum : quint8 {                                                                                               \
        __VA_ARGS__                                                                                                    \
    };                                                                                                                 \
    };

ENUM(Display, Shapes, Text, Icons)
ENUM(ClockFormat,
    Auto,
    TwelveHour,
    TwentyFourHour,
)

#undef ENUM

} // namespace caelestia::shell::config
