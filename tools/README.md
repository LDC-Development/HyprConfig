# Developer tools

Python scripts used by maintainers, never shipped with the app. The app never calls them. They use
only the standard library.

## `check_schemas.py`

Checks every schema and translation file against
[`docs/contracts/schema-format.md`](../docs/contracts/schema-format.md). CI runs it, so a broken or
malicious schema never reaches `main`. Run it before opening a PR that touches `schemas/`:

```sh
python3 -I tools/check_schemas.py
```

It prints one line per problem, with the file and the place in it, and exits with 1 when a file
breaks the contract. A translation key that matches nothing is only a warning. To check the
development example instead:

```sh
python3 -I tools/check_schemas.py --target tests/data/schemas/example_shell \
    --locations tests/data/schemas/locations.json
```

- `schema-format.meta.json` is the meta-schema: the structure of a schema file, as standard JSON
  Schema 2020-12. An editor can use it too. The script adds the rules JSON Schema cannot express.
- `schema-locations.json` lists the locations each target's module defines (contract §9.1). When a
  module gains a location, add it here in the same PR.
- The core's loader and this script must agree. Both run the cases in
  [`tests/data/schemas/conformance/`](../tests/data/schemas/conformance/README.md): a new rule
  starts with a case there.

## `gen_caelestia_schema.py`

Drafts a Caelestia schema from the official shell source, so a new release can be reviewed
and added quickly. The output is a **draft**: a maintainer finishes it before it goes into
`schemas/caelestia/`.

1. Check out the official source (`caelestia-dots/shell`) at the released tag, somewhere
   outside this repository. The script does no network access itself.
2. Run it with `python3 -I` (isolated mode, so nothing from the checkout can be imported):

   ```sh
   python3 -I tools/gen_caelestia_schema.py --version 2.6.0 \
       --output /tmp/caelestia-2.6.json /path/to/caelestia-shell
   ```

3. It writes the draft schema and a review report next to it (`caelestia-2.6.report.md`).
   The report lists everything the script guessed or could not decide: placeholder limits,
   commands marked `x-executes`, defaults worked out at run time, guessed formats, and the
   Nexus rows it used or skipped.

What it reads:

- `plugin/src/Caelestia/Config/*.hpp`: names, types, defaults and scopes of every option
  (`CONFIG_*` macros), enum names from `enums.hpp`. An unknown `CONFIG_*` macro stops the
  script instead of being guessed.
- `modules/nexus/**/*.qml`: slider limits become `minimum`, `maximum` and `x-step`. Nexus
  labels only go into `$comment` as hints: titles and descriptions are written in our own
  words.

The source is untrusted: the script only reads it as text, refuses symbolic links and very
large files, and never imports, builds or runs anything from it. The draft is checked against
the parts of `docs/contracts/schema-format.md` the script can break before it is written.

Tests (run from the repository root):

```sh
python3 -I -m unittest discover -s tools/tests -v
```

Set `CAELESTIA_SRC=/path/to/caelestia-shell` to also check the real source.
