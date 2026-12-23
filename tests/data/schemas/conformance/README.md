# Conformance cases

Cases that the core's loader (`src/core/`) and `tools/check_schemas.py` both run, so they accept
and reject the same files (contract §17, item 6). A rule that only one of them enforces is a bug
in one of them, or a gap in the contract.

| File | Each case has | Run by |
|---|---|---|
| `json.json` | `text`: a JSON document as text | the core (`tst_schemaconformance`), the checker |
| `nodes.json` | `node`: a value node (§5), `root` when it is the root of an option, `defs` for the file's `$defs` | the core, the checker |
| `values.json` | `node` and `defs` as above, a `value`, and the `issues` it has, in order: `path` inside the value and `code` (ui-bridge §6.7 and §9.4) | the core, the checker |
| `documents.json` | `set` and `remove`: changes to the file's `base` document, by JSON pointer; `where`: the place the error is about | the core, the checker |
| `targets.json` | `files`: the schema files of one target, by name, each with `set` and `remove` for the base of `documents.json`; `file` and `where`: the place the error is about; `warnings`: the places the checker warns about, which the core accepts | the core, the checker |
| `translations.json` | the same for a translation file (§10), whose name is `pt_BR.json` | the core, the checker |

`valid` says what both must answer. In `documents.json` the target is `example_shell`, with the
locations in `../locations.json`. When two things in a file clash, such as two paths, `where` is the
one that comes later in the file.

`nodes.json` holds only what the value node reader decides, the rules for the node's own texts (§10)
included. Rules about the other texts and about the root-only keywords (§4) need a whole file, so
their cases are in `documents.json`.

When the contract changes, or a bug shows that the two disagree, add the case here first.
