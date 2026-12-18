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

Dependencies: CMake, Ninja, a C++20 compiler, Qt 6 (Base + Declarative).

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

HyprConfig is written with Claude Code. Code, docs, tests and reviews come from Claude Code
sessions. The two maintainers decide what gets built, discuss the designs, read a summary of
every change and approve it before it is merged. They do not write or review the code line
by line themselves.

What keeps this in check:

- The rules every session follows, security rules first, are in [CLAUDE.md](CLAUDE.md).
- Each maintainer works with their own sessions, and every PR needs the approval of the
  other maintainer, after a review by a session that did not write it.
- CI builds with warnings as errors and runs the tests, also with sanitizers, plus
  clang-tidy. Tests never touch your real configuration or the running Hyprland.
- Changes that need a real system are tested by hand on spare machines.

Contributions written without AI are welcome too.

## License

GPL-3.0. See [LICENSE](LICENSE).
