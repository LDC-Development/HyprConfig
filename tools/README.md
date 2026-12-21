# Developer tools

Python scripts used by maintainers, never shipped with the app. The app never calls them.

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
