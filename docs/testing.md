# Testing

How HyprConfig's tests are organized, how each test keeps away from the developer's real
desktop, and which tests run only in the test lab. Owner: Cmos (`docs/team.md`).

The rules come from "Development isolation" in `CLAUDE.md`. This file explains how to follow
them.

## Running the tests

```sh
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build
ctest --test-dir build --output-on-failure
```

One test, by its ctest name:

```sh
ctest --test-dir build -R luaescape --output-on-failure
```

Prefer `ctest`. It runs every test inside a fake home (see "Isolation" below). A test binary
run by hand, from a debugger or from an IDE gets your real `HOME`. That is fine only for a
test that touches no files, like the Lua escaping test:

```sh
./build/tests/tst_luaescape everySingleByte
```

## Where tests live

- One file per unit under test (a class, or one source file of the core):
  `tests/tst_<name>.cpp`, built as the executable `tst_<name>` and registered in ctest as
  `<name>`. Example: `tests/tst_luaescape.cpp`, executable `tst_luaescape`, ctest name
  `luaescape`.
- Each test executable is added in `tests/CMakeLists.txt` with `qt_add_executable`, gets
  `hyprconfig_set_compile_options()` so warnings and sanitizers match the app, and is
  registered with `add_test`.
- `tests/` stays flat while only the core has tests. When a second area gets its first test
  (a module or the QML UI), the tests move into folders that mirror the source tree:
  `tests/core/`, `tests/modules/<target>/`, `tests/qml/`. That move is a PR of its own that
  only moves files.
- `tests/data/` holds test data. `tests/data/schemas/` holds schemas for tests, laid out like
  `schemas/` (see its `README.md`).
- `tests/fakes/` will hold fake programs and fake modules (see "hyprctl and the running
  Hyprland"). It is created with the first fake.

### When to split a test file

Split by what is tested, not by length. `tst_luaescape.cpp` is long and stays one file,
because it tests one function. Split when:

1. the file starts testing a second unit: the new unit gets its own file;
2. part of the tests needs a different setup (for example a fake module, a fake `hyprctl`,
   a populated config directory) that the rest does not need;
3. part of the tests is slow enough that you would want to run the fast part alone.

## Writing a test

- Use Qt Test: one test class per file, `QTEST_GUILESS_MAIN` unless the test needs a GUI.
- Name each test function after the behavior it checks: `attacksStayInsideTheString`, not
  `test3`.
- Put tables of inputs in a `_data()` function instead of repeating the same check.
- Never wait with a sleep. Wait for a signal with `QSignalSpy::wait()`, or for a condition
  with `QTRY_VERIFY` / `QTRY_COMPARE`.
- A test never depends on another test, on the order tests run in, or on an earlier run.
  `ctest` empties the fake home before every run, so a test that passes only the second time
  fails.
- No network access, like the app.
- Test data is made up. Never copy a config file from a real machine into `tests/`, not even
  your own: write a small one by hand with placeholder values.
- `tests/.clang-tidy` turns off two checks that clash with Qt Test (it says why). Do not turn
  off more without writing the reason there.

## Isolation

Two barriers keep tests away from the real `~/.config/hypr`, `~/.config/caelestia` and the
running Hyprland. Both are required.

### Barrier 1: ctest

`cmake/TestIsolation.cmake` runs before any test starts. For every test `ctest` runs, it:

- points `HOME`, `XDG_CONFIG_HOME`, `XDG_DATA_HOME`, `XDG_STATE_HOME`, `XDG_CACHE_HOME` and
  `XDG_RUNTIME_DIR` into `build/test-home/`;
- removes `HYPRLAND_INSTANCE_SIGNATURE`, so no test can find Hyprland's IPC socket;
- empties `build/test-home/` at the start of the run. What a run leaves there stays until the
  next run, so you can look into a failure.

The test `test_isolation` fails if this ever stops working. CI sets a fake
`HYPRLAND_INSTANCE_SIGNATURE` to prove that `ctest` removes it.

### Barrier 2: the test itself

Barrier 1 does not exist when a test binary is run directly, so every test that reads or
writes files isolates itself:

- Create a `QTemporaryDir` and point `HOME` and every XDG directory the code uses at it,
  **before** the code under test computes any path.
- Where the code under test accepts a directory, pass the temporary one too.
- Remove `HYPRLAND_INSTANCE_SIGNATURE`.

A new, empty home for every test function:

```cpp
class TestExample : public QObject
{
    Q_OBJECT

    std::unique_ptr<QTemporaryDir> m_home;

  private slots:
    void init()
    {
        m_home = std::make_unique<QTemporaryDir>();
        QVERIFY(m_home->isValid());
        qputenv("HOME", QFile::encodeName(m_home->path()));
        qputenv("XDG_CONFIG_HOME", QFile::encodeName(m_home->filePath(".config")));
        qputenv("XDG_DATA_HOME", QFile::encodeName(m_home->filePath(".local/share")));
        qputenv("XDG_STATE_HOME", QFile::encodeName(m_home->filePath(".local/state")));
        qputenv("XDG_CACHE_HOME", QFile::encodeName(m_home->filePath(".cache")));
        qunsetenv("HYPRLAND_INSTANCE_SIGNATURE");
    }

    void cleanup() { m_home.reset(); }
};
```

Notes:

- `QStandardPaths::setTestModeEnabled(true)` is not enough on its own. It moves Qt's standard
  paths to `~/.qttest/` inside whatever `HOME` is, so a binary run directly still writes inside
  the real home. It also does not change paths that code builds from `HOME` itself.
- Paths inside the test home can be too long for a Unix socket (about 107 bytes). A test that
  needs a socket creates it in a short temporary directory of its own.

## hyprctl and the running Hyprland

No test, and no command run while developing, calls the real `hyprctl` or talks to the
running Hyprland. Code that needs `hyprctl` gets a fake one in tests:

- The fake is a small program in `tests/fakes/`. It never contacts Hyprland. It prints fixed
  output for the arguments it knows and fails for any other arguments, so an unexpected call
  makes the test fail.
- It writes the arguments it received to a file in the test's temporary directory, so the
  test can check exactly what would have been run.
- The test gives the code under test the **absolute path** of the fake. Relying on the order
  of `PATH` is not allowed: if the fake went missing, the real `hyprctl` would run. How the
  core takes that path is the core owner's choice (#13, #15).

The same applies to any other external program the app may start.

## Optional tools

A test may need a tool that is not always installed. The Lua round-trip test needs a Lua
interpreter:

- CMake looks for `lua5.5` or `lua` and passes its path to the test in `HYPRCONFIG_TEST_LUA`.
- Without it, the test skips itself (`QSKIP`) on a developer machine.
- CI passes `-DHYPRCONFIG_LUA_EXECUTABLE=/usr/bin/lua`, so in CI a missing interpreter is a
  failure, never a silent skip.

Any new optional tool follows the same pattern: skipped locally when missing, required in CI.
A test starts an external program with an argument list (`QProcess`), never through a shell
(`CLAUDE.md`, security rule 5).

## QML tests

The UI controls (#18) will be tested with Qt Quick Test, following
`docs/contracts/ui-bridge.md` §2.1:

- A control receives the `Option` it edits as a required property, so any control can be
  tested with any option.
- QML tests point the `Core` singleton at a core built on a schema from
  `tests/data/schemas/` with a fake module, in a temporary `HOME` and with a fake `hyprctl`.

The details are added here with the first QML test.

## Manual tests and the test lab

Tests that need a real system (Hyprland running, Caelestia or other packages installed, real
monitors, a fresh install) are **manual**. There are none yet.

- They run only in the test lab: Cmos's machines, including spare laptops that can be wiped.
  Never on a developer's own desktop, never in CI, never in a default `ctest` run.
- They are built and registered only when the build is configured with an option that is off
  by default (planned name: `-DHYPRCONFIG_MANUAL_TESTS=ON`, added with the first manual
  test), and they carry the ctest label `manual`. A label alone is not enough, because a plain
  `ctest` runs every test it knows.
- They never weaken the isolation of the other tests.

Typical lab runs are listed in `docs/team.md`: a fresh install, Hyprland next to KDE and
GNOME, several monitors, CachyOS, NVIDIA and AMD/Intel GPUs. Any change to installation, the
privileged helper or the setup session is tested on a real machine before it is merged.

Write down what was tested in the PR:

```md
### Tested in the lab
- Machine: spare laptop, Intel GPU, internal screen + one external monitor
- System: Arch Linux, fresh archinstall
- Versions: Hyprland 0.56.2, Caelestia <version>
- Steps: what was done, in order
- Result: what worked, and anything that did not
```

## Before opening a PR

For any PR that touches `src/` or `tests/`:

```sh
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug -DCMAKE_COMPILE_WARNING_AS_ERROR=ON
cmake --build build
ctest --test-dir build --output-on-failure --no-tests=error
```

The sanitizer build, in its own build directory:

```sh
cmake -B build-asan -G Ninja -DCMAKE_BUILD_TYPE=Debug -DHYPRCONFIG_SANITIZE=ON
cmake --build build-asan
ctest --test-dir build-asan --output-on-failure
```

`clang-tidy` on the files you changed, using the compile commands of the first build:

```sh
clang-tidy -p build --removed-arg=-mno-direct-extern-access tests/tst_<name>.cpp
```

`--removed-arg` drops a flag that Qt adds when building with GCC: clang does not know it and
stops with "unknown argument".

CI (`.github/workflows/build.yml`) does the first block on Arch Linux with Lua installed. The
sanitizer build and `clang-tidy` run on your machine.
