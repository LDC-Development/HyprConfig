# HyprConfig

A graphical configurator for **Hyprland** (Lua config, 0.56.2+) and its desktop shells,
starting with **Caelestia**. Built with C++ and QML.

> [!WARNING]
> **In development, not ready to use.** The app opens and shows Hyprland's options, but it can't
> save them yet. There is no release and no package.

The repository is public so that anyone can follow the work. We don't take issues or pull requests
from outside yet: see [Contributing](#contributing).

![The main window with Hyprland's window options](docs/images/main-window.png)

*The development version. The design is not final.*

## Goals

- Everything Hyprland needs for daily use, without editing files by hand: keyboard, monitors,
  shortcuts and more. Then the same for your shell.
- Changes apply as soon as you save. If one needs a restart, the app tells you.
- Safe by design: a backup before every save, one-click undo, and the app never touches
  your own `hyprland.lua` — it writes only its own generated file.
- Keeps up with fast-moving projects: options are described in data files (`schemas/`),
  so new options usually need no code changes.

## Roadmap

1. **Hyprland**: everything for daily use, with the advanced options in a category of their own.
2. **Shells**: the same for desktop shells, starting with Caelestia.
3. **Welcome screen and setup session**: install Hyprland next to KDE, GNOME or any other
   desktop, without conflicts, and configure it graphically.
4. **From a bare Arch install**: one or two commands after `archinstall`, then everything
   happens in a graphical setup.

Details in [ROADMAP.md](ROADMAP.md).

## Status

We are in phase 1.

| Part | Today |
|------|-------|
| Hyprland 0.56.2+ (Lua) | The app finds the version and shows its options. Reading and saving them is in progress. |
| Backups and undo | Written and tested, not connected to the app yet. |
| Caelestia | Its options are described in `schemas/`. The app can't show them yet. |
| Other shells | Later. |
| Setup session and bare Arch install | Not started. |

## Building

Dependencies: CMake, Ninja, pkg-config, a C++20 compiler, Qt 6.7 or later (Base + Declarative +
Tools) and libxkbcommon with its libxkbregistry.

```sh
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
./build/hyprconfig
```

Run from the build folder, the app stays away from your desktop: it uses a stand-in for `hyprctl`
and keeps its own files in that folder.

Run the tests (Qt Test, part of Qt 6 Base):

```sh
ctest --test-dir build --output-on-failure
```

One test reads the generated Lua back with a real Lua interpreter. It runs when `lua5.5` or
`lua` is installed (Lua 5.2 or later, or LuaJIT; CI uses 5.5, the version Hyprland embeds),
and is skipped otherwise.

## Contributing

Not open yet. The base is still changing a lot, so for now only the two maintainers can open issues
and pull requests. You are welcome to read the code, follow the progress and fork it under its
license. When contributions open, this page will say so, and [CONTRIBUTING.md](CONTRIBUTING.md) has
the rules.

Found a security problem? You can report it now, in private: see [SECURITY.md](SECURITY.md).

## About AI

HyprConfig is built with AI assistance (Claude Code). Nullzeiger and Cmos design it, make the
decisions and approve every change.

Every change goes through automated tests, also with sanitizers, through clang-tidy, and through a
review before it gets in.

During one of those tests, we even found security flaws in Caelestia itself, and we reported them
to a maintainer. So I, Nullzeiger, can say that the code in this project is high quality, even
though no human wrote it by hand.

Project rules for contributors using Claude Code are in [CLAUDE.md](CLAUDE.md).

## License

HyprConfig is an independent project. It is not affiliated with Hyprland or Caelestia.

HyprConfig is free software: you can redistribute it and/or modify it under the terms of the GNU
General Public License as published by the Free Software Foundation, either version 3 of the License,
or (at your option) any later version (`GPL-3.0-or-later`). See [LICENSE](LICENSE).
