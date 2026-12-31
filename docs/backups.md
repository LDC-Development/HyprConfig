# Backups and undo

Every save makes a timestamped backup of the files it is about to write, and the UI offers undo
(`CLAUDE.md`, ui-bridge §8). This file records how backups work, decided in #14. The code is
`src/core/backupstore.*` and `src/core/atomicfile.*`. `src/core/targetstore.*` uses them to save
and undo ([below](#saving)). Owner: Nullzeiger (`docs/team.md`, core).

The bridge does not depend on anything here (ui-bridge §8.3): the UI sees only a backup's id,
time, reason and file names.

## Where backups live

```
$XDG_STATE_HOME/hyprconfig/backups/<target>/          0700
  20261219T183005.123Z/                               0700, one backup; the folder name is its id
    manifest.json                                     0600
    0-shell.json                                      copy of the first file, same permissions
    1-shell.json                                      copy of the second file
```

- `$XDG_STATE_HOME` defaults to `~/.local/state`; a relative value is ignored, as the XDG spec
  says. Backups are the app's history, which is what the spec puts in "state".
- Not next to the files: `~/.config/hypr` and `~/.config/caelestia` can be owned by dotfiles
  that update them, and Caelestia watches its folder. Extra files there would get in the way.
- `<target>` is the module's fixed name (`hyprland`, `caelestia`), never text from a schema.
- Folders are private (0700). Each copy keeps the permissions of the file it copies, so an
  `x-sensitive` value is no easier to read in a backup than in the original (schema contract,
  `x-sensitive`).

## One backup

- A backup holds **every file one save writes**, so undo puts back the whole save.
- `manifest.json` records the format version, the time, the reason (`Save`, `Restore`,
  `Migrate`), and each file's absolute path and whether it **existed**. A file that did not
  exist (the first `shell.json` of a monitor) is recorded as missing, and restoring the backup
  removes it. A file HyprConfig owns is different: see [Undo](#undo).
- For a file HyprConfig owns, the backup also holds the core's saved state of it, as one more of
  the target's files, so undo brings back both (`docs/contracts/module-interface.md` §4).
- Copies are named `<index>-<file name>`: the index keeps names unique, the name keeps the
  folder readable for a person who looks into it.
- Symbolic links are followed: the backup copies the file the link points to.
- A file that is not a regular file, a broken link, or a file over 16 MiB stops the backup, and
  the save does not write anything (`BackupFailed`).
- A backup is built in a hidden `.tmp-<id>` folder and renamed into place only when complete,
  so a crash never leaves half a backup in the list. Anything in the folder that is not a
  complete backup is ignored.

## Ids and order

- The id is the UTC time of the backup with milliseconds, `YYYYMMDDTHHMMSS.mmmZ`. The UI shows
  the time in the user's own time zone.
- A second backup in the same millisecond gets `-2`, then `-3`, and so on.
- The newest backup is always the one made last, even if the clock went back: an id never
  sorts before an existing one. The time shown is still the time the clock gave.
- Ids from the UI are checked against this exact pattern before any path is built from them.

## How many are kept

- The **50 newest** backups of each target, plus, for each file, the **first** backup that has
  it: the file as it was before HyprConfig first wrote it. Those are never removed, so the user
  can always go back to their own config. That includes a file first written by a later save,
  such as `monitors/DP-1/shell.json`.
- That is at most one extra backup per file, and usually one in all: the first save.
- Nothing is removed because of its age.
- Old backups are removed once the save or undo that made a new one has worked. One that fails
  removes none: the oldest can be the very one that the user is going back to.
- Only folders that are complete backups are removed; anything else in the folder is left alone.

## Undo

`restore(id)` (ui-bridge §8.3):

1. Checks the id, reads the manifest, and refuses (`NoSuchBackup`) a backup that names any file
   the target does not own. A changed manifest can never make HyprConfig write elsewhere.
2. Reads every copy into memory (`ReadFailed` if one is missing or is not a regular file).
3. Backs up the current files, with reason `Restore` (`BackupFailed` stops here).
4. Writes every file back, and removes the ones the backup recorded as missing. When the folder of
   a file is gone, it is created again, with the ones above it. No folder is ever removed.
5. If a write fails (`WriteFailed`), puts back the files it had already changed, from the
   `Restore` backup, and removes that backup: as the newest one, it would make the next undo change
   nothing. If putting them back fails too, the backup stays and the result says so
   (`rollbackFailed`): the files are partly restored, and the UI has to tell the user.

Because of step 3, undoing an undo is a redo: restore the `Restore` backup.

- A file recorded as missing is removed even when it is now a symbolic link: the link itself is
  removed, never the file it points to.
- Step 3 can fail when a current file can no longer be backed up (a broken link, a folder, over
  16 MiB). Then nothing is written and undo is refused with `BackupFailed`: undo never replaces
  a file it could not keep first. The user fixes or moves that file, then undoes again.

- A file HyprConfig owns is never removed, because the user's own config loads it: without
  `hyprconfig.lua`, Hyprland would give an error at the `require("hyprconfig")` line. Where the
  backup recorded it as missing, undo writes what the module gives for no values
  (`docs/contracts/module-interface.md` §4). The backup store knows nothing about Lua, so
  `TargetStore` gives it that text (`FileInstead`). The file is replaced in one step, so it is never
  missing in between.

`putBack(id)` does steps 1, 2 and 4 without a new backup, and only for the files that it is told. A
save uses it when one of its writes fails (ui-bridge §8.1, step 3), for the files that it had already
written. The others are as they were, or another program has changed them since.

## Saving

`TargetStore` (`src/core/targetstore.*`) reads the files of one target, saves the user's changes and
undoes. A save has these steps, and any of them can stop it:

1. Each change goes to its file and is checked against the schema. One refused change stops the
   whole save. So does a command that the user has not confirmed (`CommandNotConfirmed`,
   `docs/contracts/ui-bridge.md` §8.5).
2. The new bytes of every file are made.
3. Every file to write is compared with what the app knows. A file of the target that changed gives
   `ChangedOnDisk`, and one that HyprConfig owns gives `OwnFileChanged`, a question to the user. A yes
   is only for the file as it was then: when it changes again, the next save asks again.
4. One backup of all of them (`BackupFailed`).
5. The files are written. If one fails (`WriteFailed`), `putBack()` puts back the ones before it, and
   the backup is removed: as the newest one, it would make the next undo change nothing. If putting
   them back fails too, the result says so (`rollbackFailed`), and the backup stays.

Step 1 looks at the whole value of an option in a file that HyprConfig owns, also at the parts that
the user did not change: a value that is partly wrong would be missing from the file. Two files that
are the same one through a link are not saved together (`WriteFailed`), because only the last text
would stay.

Nothing is written before step 5, except the backup. Files whose values stay the same are not
written, and a save that changes nothing makes no backup.

Another program can still change a file between steps 3 and 5. That change is lost from the file, but
when it came before the backup, the backup has it.

### Files that another program changes

Between two saves, `FileWatch` (`src/core/filewatch.*`) tells when a file of the target may have
changed, also one that is not there yet, is replaced, or is behind a link. Then `readChanged()`
compares each one with what the app last read (ui-bridge §10):

- One without unsaved changes is read again.
- One with unsaved changes waits. The next save finds the change in step 3 and writes nothing. Only
  then is the file read, with the user's changes on top. Where both changed the same option, the user
  chooses.
- When one can't be read any more, nothing is read, and nothing can be saved until it is repaired.
- A file that HyprConfig owns is watched too, but only to notice whether it can be written. It is not
  read, so when another program changes it, the next save asks.

The watch only shows a change early. When it misses one, step 3 still finds it.

### What the app remembers of its own files

```
$XDG_STATE_HOME/hyprconfig/values/<target>/
  <path root>.json                      0600, for a file such as hyprconfig.lua
  <path root>/<monitor>/values.json     0600, when each monitor has a file
```

- It holds the values that the user saved, and the SHA-256 of the text that was written:
  `{"format": 1, "sha256": "…", "values": {…}}`. The app never reads values from the file itself
  (schema contract §12).
- Only the user can read it, because it can hold an `x-sensitive` value.
- It is written before the file. If the app stops between the two, the hash does not match, and the
  next save asks first. No value is lost.
- It is never a link. When it is one, nothing is written: the app would write through it to a file
  that the user was not asked about.
- It is not trusted. A value goes to the file only when it passes the schema, exists in the installed
  version, has no field that the schema does not list, and has no command field (`x-executes`). Any
  other value stays in the state and is not written.
- A command that the user chose, such as that of a shortcut, is in it as text, and so in the backups. It
  goes to the file only when the user has confirmed it, or when the file runs it already
  (`docs/contracts/ui-bridge.md` §8.5). So a command that something else puts into the state is not
  written before the user has seen it. An undo brings a backup back as it was, and does not ask.
- It is part of the backup, but not of the list of files that the user sees.

## Writing files

Every file is replaced as a whole (`writeFileAtomically()`, with `QSaveFile`): the bytes go to a
temporary file in the same folder, are flushed to disk, and the temporary file is renamed over
the old one. A reader or a crash sees the old file or the new one, never half of each.

- A symbolic link is followed and stays a link (dotfiles managed with stow and similar tools).
- An existing file keeps its current permissions, also on undo. A file restored after it was
  deleted gets the permissions it had in the backup, set before any byte is written.
- A new folder (`createParentFolders()`) gets the usual permissions, as Caelestia does. The caller
  gets the list of the folders it created, because a target may have to restart to see them.

## Limits

- One HyprConfig instance at a time is assumed. If two instances back up the same target in the
  same millisecond, one of them gets `BackupFailed` and writes nothing; no backup is lost.
- Only the target's own folder is made private (0700). The `hyprconfig/` and `backups/` folders
  above it get the usual permissions; they hold no file content.
- A hidden `.tmp-*` folder left by a crash stays until a backup with the same id is made. It is
  never shown and holds at most one backup's files.
