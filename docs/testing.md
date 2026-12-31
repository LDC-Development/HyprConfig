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
test that touches nothing in `HOME`, like the Lua escaping test:

```sh
./build/tests/tst_luaescape everySingleByte
```

Run that way, `luaGuardBlocksEveryWayOut` and `luaReadsBackTheSameBytes` skip themselves:
only `ctest` tells them where the Lua interpreter is (see "Optional tools").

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
  `schemas/` (see `tests/data/schemas/README.md`).
- `tests/fakes/` holds fake programs and fake modules (see "hyprctl and the running
  Hyprland"). The first one is `tests/fakes/bridge/`, a stand-in for the bridge (see "QML
  tests").
- `tests/qml/` holds the QML tests (see "QML tests"). The core tests stay flat in `tests/`
  until the move described above.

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

- points `HOME`, `XDG_CONFIG_HOME`, `XDG_DATA_HOME`, `XDG_STATE_HOME` and `XDG_CACHE_HOME`
  into `build/test-home/`;
- removes `HYPRLAND_INSTANCE_SIGNATURE` and moves `XDG_RUNTIME_DIR` to
  `build/test-home/runtime`, so no test can find Hyprland's IPC sockets, which live in
  `$XDG_RUNTIME_DIR/hypr/`;
- empties `build/test-home/` at the start of the run. What a run leaves there stays until the
  next run, so you can look into a failure.

The test `test_isolation` fails if this ever stops working. CI sets a fake
`HYPRLAND_INSTANCE_SIGNATURE` to prove that `ctest` removes it.

### Barrier 2: the test itself

Barrier 1 does not exist when a test binary is run directly, so every test that reads or
writes files isolates itself:

- Create a `QTemporaryDir` and point `HOME` and every XDG directory the code uses at it,
  **before** the code under test computes any path.
- Point `XDG_RUNTIME_DIR` at a second, separate `QTemporaryDir`. It is created with mode 0700,
  as the runtime directory must be, and its path is short enough for a Unix socket.
- Remove `HYPRLAND_INSTANCE_SIGNATURE`. Removing it is not enough on its own: Hyprland keeps
  its sockets in `$XDG_RUNTIME_DIR/hypr/<signature>/`, and `hyprctl` uses the first instance
  it finds there when the signature is unset. Moving `XDG_RUNTIME_DIR` hides them.
- Where the code under test accepts a directory, pass the temporary one too.

A new, empty home and runtime directory for every test function:

```cpp
class TestExample : public QObject
{
    Q_OBJECT

    std::unique_ptr<QTemporaryDir> m_home;
    std::unique_ptr<QTemporaryDir> m_runtime;

  private slots:
    void init()
    {
        m_home = std::make_unique<QTemporaryDir>();
        m_runtime = std::make_unique<QTemporaryDir>();
        QVERIFY(m_home->isValid());
        QVERIFY(m_runtime->isValid());
        qputenv("HOME", QFile::encodeName(m_home->path()));
        qputenv("XDG_CONFIG_HOME", QFile::encodeName(m_home->filePath(".config")));
        qputenv("XDG_DATA_HOME", QFile::encodeName(m_home->filePath(".local/share")));
        qputenv("XDG_STATE_HOME", QFile::encodeName(m_home->filePath(".local/state")));
        qputenv("XDG_CACHE_HOME", QFile::encodeName(m_home->filePath(".cache")));
        qputenv("XDG_RUNTIME_DIR", QFile::encodeName(m_runtime->path()));
        qunsetenv("HYPRLAND_INSTANCE_SIGNATURE");
    }

    void cleanup()
    {
        // Like ctest's test home, keep the files of a failed test to look into.
        if (QTest::currentTestFailed()) {
            m_home->setAutoRemove(false);
            qInfo("Test home kept at %s", qUtf8Printable(m_home->path()));
        }
        m_home.reset();
        m_runtime.reset();
    }
};
```

Notes:

- `QStandardPaths::setTestModeEnabled(true)` is not enough on its own. It moves Qt's standard
  paths to `~/.qttest/` inside whatever `HOME` is, so a binary run directly still writes inside
  the real home. It also does not change paths that code builds from `HOME` itself.
- Paths inside the test home can be too long for a Unix socket (about 107 bytes). A test that
  needs a socket creates it in a short temporary directory of its own, such as the runtime
  directory above.
- Barrier 2 leaves `XDG_CONFIG_DIRS` and `XDG_DATA_DIRS` alone, so system folders such as
  `/etc/xdg` still appear in Qt's search lists. That is not a safety problem, but results could
  differ between machines. Once the core searches those folders, tests set them too.

## hyprctl and the running Hyprland

No test, and no command run while developing, calls the real `hyprctl` or talks to the
running Hyprland. Code that needs `hyprctl` gets a fake one in tests:

- The fake is a small program in `tests/fakes/`, built as a CMake target (for example
  `fake_hyprctl`). It never contacts Hyprland. It prints fixed output for the arguments it
  knows and fails for any other arguments, so an unexpected call makes the test fail.
- It appends the arguments of each call to a file in `$HOME`. The code under test starts the
  fake as a child process, which inherits the test's temporary `HOME`, so the file lands there
  and the test can check exactly what would have been run.
- CMake gives the test the fake's path the same way it gives the Lua interpreter:

  ```cmake
  set_tests_properties(<name> PROPERTIES
      ENVIRONMENT "HYPRCONFIG_TEST_HYPRCTL=$<TARGET_FILE:fake_hyprctl>")
  ```

  Only test code reads this variable. When it is missing (for example when the binary is run
  directly), the test fails with `QFAIL`. It never falls back to a default path or a `PATH`
  lookup: if the fake went missing, the real `hyprctl` could run.
- The test passes that **absolute path** to the code under test. On the core's side, the class
  that runs `hyprctl` takes the path as a required constructor argument, with no default
  (#13, #15). Only `main()` looks up the real one, once. The path never comes from user
  settings, a schema, a data file or an environment variable read by the core, so it cannot
  become a way to make HyprConfig start another program.

The same applies to any other external program the app may start.

The app itself is safe to run from the build tree. `main()` gets the path of `hyprctl` from
`src/core/appplaces.h`: only the installed app gets `/usr/bin/hyprctl`. Any other build asks
`fake-hyprctl`, which CMake puts next to it, keeps its own state in `build/state`, and saves to
`build/config` in place of `~/.config`. To see the app with another version of Hyprland, change the
version in `build/fake-hyprctl`.

## Optional tools

A test may need a tool that is not always installed. The Lua round-trip test needs a Lua
interpreter:

- CMake looks for `lua5.5` or `lua` and passes its path to the test in `HYPRCONFIG_TEST_LUA`.
- Without it, the test skips itself (`QSKIP`) on a developer machine.
- CI passes `-DHYPRCONFIG_LUA_EXECUTABLE=/usr/bin/lua`, so in CI a missing interpreter is a
  failure, never a silent skip.

Any new optional tool follows the same pattern: skipped locally when missing, required in CI.
A test starts an external program with an argument list (`QProcess`), never through a shell
(`CLAUDE.md`, security rule 5). Only `tst_installedprograms` runs `/bin/sh`, with its own `printf` in an
empty folder: what a shell makes of the quotes is what it tests.

## QML tests

The UI is tested with Qt Quick Test. The folders of `tests/qml/` mirror those of `qml/`, and each
has its own executable, because the two use a different bridge for now:

| Folder | What it tests | Executable | ctest name | Bridge |
|---|---|---|---|---|
| `tests/qml/controls/` | the controls in `qml/controls/` (#18) | `tst_qmlcontrols` | `qmlcontrols` | the fake one |
| `tests/qml/window/` | the main window in `qml/window/` (#91) | `tst_qmlwindow` | `qmlwindow` | the real one |

A control receives the `Option` it edits as a required property (`docs/contracts/ui-bridge.md`
§2.1), and the window its targets, so both can be tested with any of them.

- **The real bridge in tests.** `tst_qmlwindow.cpp` makes the one `Core` before any QML is loaded,
  with a target on `tests/data/schemas/example_shell/1.0.json` and one on a small schema written
  there. The second can be put in any state from a test (`become(Target.Failed, …)`).
- **Saving in tests.** `tst_saving.qml` gets a new target for each test from `Bench.target()`
  (`bench.h`), with real files in a temporary folder. The test plays the other program that changes
  them (`put()`), and says what the module answers after a save (`sayAfterSaving()`).
- **One option of any kind.** `Bench.targetFor(node, text)` makes a target with one option, from a
  schema node written in the test. `tst_lists.qml` tests groups, lists and maps this way.
- **What the user sees.** The tests of the window share `WindowTestCase.qml`: `shown()` and `texts()`
  find only what is visible, by `objectName`.
- **The fake bridge.** The real one can't edit yet (#90), so the tests of the controls use a
  stand-in in `tests/fakes/bridge/`, in the same QML module, and a second copy of the controls
  compiled against it. It builds each option from a schema node with the real core readers
  (`core/valueschema.h`) and checks every edit with the core's own value checks, so a value is
  refused the way the core refuses it. It has one global scope and keeps values in memory: no
  files, saving, monitors or migrations. Its `FakeBridge` singleton is the tests' way in
  (`makeOption()` from a schema node written in the test, `exampleOption()` from
  `tests/data/schemas/example_shell/1.0.json`, `setBusy()`); controls never use it. It goes away
  once #90 is merged, and these tests move to the real bridge.
- **No display.** ctest runs the QML tests with `QT_QPA_PLATFORM=offscreen` and the software
  renderer, in the Fusion style. To run them by hand:

  ```sh
  QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software QT_QUICK_CONTROLS_STYLE=Fusion \
      ./build/tests/tst_qmlwindow
  ```

- **Clicks after a change.** Buttons that just became visible are laid out on the next polish.
  Before clicking one, wait until it has its place (`tryVerify()` on its position); otherwise
  the click can land on its neighbour.
- **Texts after a redraw.** An editable `ComboBox` changes its text again when it is drawn, so a
  test that reads it at once can pass on a text the user never sees. Let the window draw first
  (`settle()` in `tst_controlvalues.qml`).
- **Lint.** These targets check the QML files with `qmllint`, against the bridge's types:

  ```sh
  cmake --build build --target hyprconfig_qmllint hyprconfig_window_qmllint \
      hyprconfig_fakecontrols_qmllint
  ```

  `hyprconfig_controls_qmllint` checks the controls against the real bridge. Until #90 it warns
  about the edit methods, and about nothing else.

## Manual tests and the test lab

Tests that need a real system (Hyprland running, Caelestia or other packages installed, real
monitors, a fresh install) are **manual**. There are none yet.

- They run only in the test lab, which is Cmos's machines: the spare laptops that can be
  wiped, and Cmos's own PC for the multi-monitor and CachyOS runs listed in `docs/team.md`.
  Never on anyone else's machine, never in CI, never in a default `ctest` run.
- A person starts them by hand. An automated run or a Claude Code session never does
  (`CLAUDE.md`, "Development isolation").
- On a machine that is also used day to day, a manual test first backs up every real config
  file it may touch, and restores it at the end, also when the test fails.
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

`CMAKE_COMPILE_WARNING_AS_ERROR` needs CMake 3.24 or later. The project's minimum is 3.21, and
an older CMake ignores the setting without a warning. Arch's CMake is newer.

The sanitizer build, in its own build directory:

```sh
cmake -B build-asan -G Ninja -DCMAKE_BUILD_TYPE=Debug -DHYPRCONFIG_SANITIZE=ON
cmake --build build-asan
ctest --test-dir build-asan --output-on-failure
```

`clang-tidy` on each `.cpp` you changed in `src/` and `tests/`, using the compile commands of
the first build:

```sh
clang-tidy -p build --removed-arg=-mno-direct-extern-access tests/tst_<name>.cpp
```

- `--removed-arg` drops a flag that Qt adds when building with GCC: clang does not know it and
  stops with "unknown argument". It was checked with clang-tidy 23.
- If your clang-tidy does not know `--removed-arg`, use a second build made with clang. Its
  compile commands don't have the GCC flag:

  ```sh
  cmake -B build-clang -G Ninja -DCMAKE_BUILD_TYPE=Debug -DCMAKE_CXX_COMPILER=clang++
  cmake --build build-clang
  clang-tidy -p build-clang tests/tst_<name>.cpp
  ```

- The root `.clang-tidy` reports problems in headers only under `src/` (`HeaderFilterRegex`),
  so headers in `tests/` are not checked.

CI (`.github/workflows/build.yml`) does the first block on Arch Linux with Lua installed. The
sanitizer build and `clang-tidy` run on your machine (#42 proposes running them in CI).
