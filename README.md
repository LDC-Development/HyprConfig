# HyprConfig

A graphical configurator for **Hyprland** (Lua config, 0.56.2+) and its desktop shells,
starting with **Caelestia**. Built with C++ and QML.

> ⚠️ Early development. Nothing works yet.

## Goals

- Pick your shell and configure everything it offers, without editing files by hand.
- Live preview: changes apply as you make them.
- Safe by design: a backup before every save, one-click undo, and the app never touches
  your own `hyprland.lua` — it writes only its own generated file.
- Keeps up with fast-moving projects: options are described in data files (`schemas/`),
  so new options usually need no code changes.

## Roadmap

1. **Configurator** for existing Hyprland users.
2. **Welcome screen and setup session**: install Hyprland next to KDE, GNOME or any other
   desktop, without conflicts, and configure it graphically.
3. **From a bare Arch install**: one or two commands after `archinstall`, then everything
   happens in a graphical setup.

Details in [ROADMAP.md](ROADMAP.md).

## Planned support

| Target    | Status  |
|-----------|---------|
| Hyprland 0.56.2+ (Lua) | planned |
| Caelestia | planned |
| Other shells | later |

## Building

Dependencies: CMake, Ninja, pkg-config, a C++20 compiler, Qt 6.7 or later (Base + Declarative +
Tools) and libxkbcommon with its libxkbregistry.

```sh
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
./build/hyprconfig
```

Run the tests (Qt Test, part of Qt 6 Base):

```sh
ctest --test-dir build --output-on-failure
```

One test reads the generated Lua back with a real Lua interpreter. It runs when `lua5.5` or
`lua` is installed (Lua 5.2 or later, or LuaJIT; CI uses 5.5, the version Hyprland embeds),
and is skipped otherwise.

## Contributing

See [CONTRIBUTING.md](CONTRIBUTING.md). The easiest way to help is updating a schema when a
shell adds or renames an option.

## About AI

This project is developed with Claude Code and every change is reviewed by the maintainers.
Project rules for contributors using Claude Code are in [CLAUDE.md](CLAUDE.md).

## License

HyprConfig is free software: you can redistribute it and/or modify it under the terms of the GNU
General Public License as published by the Free Software Foundation, either version 3 of the License,
or (at your option) any later version (`GPL-3.0-or-later`). See [LICENSE](LICENSE).
