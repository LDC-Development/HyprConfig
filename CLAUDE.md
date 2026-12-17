# HyprConfig — project rules for Claude Code

HyprConfig is a graphical configurator for Hyprland (Lua config, 0.56.2+) and its
desktop shells. The first supported shell is Caelestia; more shells come later as modules.

Read this whole file before changing anything. These rules apply to every contributor
and every Claude Code session.

## Stack

- **C++20 + Qt 6** for the core (`src/core/`) and the bridge to the UI.
- **QML** for the interface (`qml/`).
- **Python 3** only for developer tools in `tools/` (e.g. generating schemas from a shell's
  source code). Python never ships inside the app and the app never calls it at runtime.
- Build system: **CMake + Ninja**.

## Architecture

```
qml/            UI. Builds itself from schemas. No file I/O, no business logic here.
src/core/       Detection, schema loading, validation, writers, backups, hyprctl IPC.
src/modules/    One folder per target: hyprland/, caelestia/, ... Each module reads and
                writes its own config files through the core.
schemas/        Data files that describe every option (type, default, limits, docs).
                One folder per target, one file per supported version range.
tools/          Python developer scripts. Not shipped.
```

The core is a library separate from the UI, so a CLI can reuse it later without rewrites.

### How config is written

- **Hyprland:** the app owns ONE generated file, `~/.config/hypr/hyprconfig.lua`.
  The user adds `require("hyprconfig")` to their own `hyprland.lua`.
  The app **never** opens, parses or rewrites the user's own `hyprland.lua` or any file it
  requires. Only the generated file is written.
- **Caelestia:** read/write `~/.config/caelestia/shell.json` (and per-monitor files in
  `~/.config/caelestia/monitors/<screen>/shell.json`). Preserve every key the app does not
  know about — never drop unknown keys when saving.
- Every save makes a timestamped backup first, and the UI offers undo.

### Version handling

Detect versions at runtime (`hyprctl version`, shell version) and load the matching schema.
Hard-coding option lists in C++ or QML is not allowed: options live in `schemas/`.

## Security rules (non-negotiable)

Hyprland's config is Lua, and Lua runs arbitrary code. A malicious schema or value must
never become code on a user's machine.

1. Schemas are **data only**. They never contain Lua, shell commands or templates that
   get executed or pasted verbatim.
2. The Lua writer only emits values of known types (bool, int, float, color, enum, string).
   Strings are always escaped with the single escaping function in the core. Never build
   Lua by concatenating unescaped text.
3. Validate every value against its schema (type, min/max, allowed values) before writing.
4. No network access in the app.
5. Do not run shell commands built from user or schema text. Call `hyprctl` with an
   argument list, never through a shell string.

When reviewing a PR, explicitly check for: code or commands hidden in schemas, changes to
the Lua writer or escaping, new process launches, and changes to build or CI scripts.

## C++ rules

- C++20, Qt 6. Prefer Qt containers/types at the QML boundary, std types inside the core.
- No raw `new`/`delete` outside Qt parent-child ownership. Use `std::unique_ptr` or Qt parents.
- No exceptions crossing into QML. Report errors as values/signals the UI can show.
- Code must build with `-Wall -Wextra -Wpedantic` without warnings.
- Run `clang-tidy` and the sanitizer build (`-DHYPRCONFIG_SANITIZE=ON`) before opening a PR
  that touches `src/`.

## QML rules

- The UI renders controls from schema option types (toggle, slider, color picker, combo,
  text). Adding an option must not require QML changes.
- No file access or process launching from QML.

## Build

```sh
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build
./build/hyprconfig
```

## Workflow

- Never commit directly to `main`. Branch, then open a Pull Request.
- One topic per PR. Explain what changed and why in the description.
- Commit messages in English, imperative mood ("Add Caelestia bar schema").
- Code, comments and docs in English (the project is for the whole community).
