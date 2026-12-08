# RecompLauncher

[RecompLauncher](https://recomplauncher.com) is a third-party launcher that installs the
Windows, Linux and macOS downloads from this repository's releases, keeps them updated and
backs up their saves. From 0.9.9 each of those downloads carries `recomplauncher.json`, the
file the launcher reads to set the game up. Nothing in this file applies when the game is
started any other way: every change below acts only under the launcher.

## What the file does

`recomplauncher.json` (the repository root; the only copy, packaging takes it from there):

- **Easy Setup.** One input, the folder of game files (Xbox, Dolphin's extracted GameCube
  disc, or PS2), passed as `TSSM_ASSETS`. With a good folder the port's own launcher window
  does not open.
- **One data folder.** `{data}` is `recompdata` inside the game's folder in the launcher. The
  file sets `TSSM_CONFIG={data}/config.ini`, `TSSM_SAVE_DIR={data}/saves` and
  `TSSM_MODS_DIR={data}/mods`; the logs follow the saves to `{data}` (`iLog.h`), local co-op's
  Player 2 to `{data}/local2`. The launcher also sets `RECOMPLAUNCHER=1` and
  `RECOMPLAUNCHER_DATA={data}`.
- **Settings in the launcher.** Eleven rows written into `config.ini` (`section/key`), every
  key, value and default as in `src/SB/Core/pc/iConfigTable.cpp`. None writes `[assets]`
  (the copy below relies on that).
- **Backups:** `{data}/saves`, `{data}/codes.ini`, `{data}/local2`. Open Saves, Mods and Logs
  Folder buttons.
- **Program:** `tssm.exe`, `TSSM Dehydrated.app` or `tssm`, whichever the download has.
- **Name:** "TSSM Dehydrated".

## Where it goes in each download

| Download | Place | Made by |
|---|---|---|
| `TSSM-Dehydrated-<version>-Windows-x64.zip`, `-Windows-x86.zip` | top of the zip, beside `tssm.exe` | `tools/windows/package.py` (`src/SB/Core/pc/README.md`, "Building the TSSM Dehydrated release") |
| `TSSM-Dehydrated-<version>-Linux-x86_64.tar.gz` | beside `tssm` | `tools/linux/package.sh` |
| `TSSM-Dehydrated-<version>-macOS.zip` | beside `TSSM Dehydrated.app`, never inside it (the signature) | `tools/macos/package.sh`; the `.dmg` goes without it |

The Windows zips are named `-Windows-x64.zip` and `-Windows-x86.zip` from 0.9.9 (up to 0.9.8:
`-Windows.zip` and `-Windows-32bit.zip`).

## Checking the file

    python -I tools/recomplauncher/validate.py recomplauncher.json --table src/SB/Core/pc/iConfigTable.cpp --self-test

ctest runs the same (`tssm_recomplauncher_check`). It checks the settings against the
settings table, the launcher guide's rules the schema cannot express, and what the port
relies on (the env and the file's own entries name the same places, nothing in `[assets]`,
the name, the three programs), and that a deliberately broken copy fails each check. The
launcher's JSON schema is not in this repository: give a saved copy with `--schema` (or the
CMake cache variable `TSSM_RECOMPLAUNCHER_SCHEMA`) and a Python with `jsonschema` to add that
check; without either it is skipped and the rest still decide.

## Players the launcher installed before 0.9.9

The launcher installed the game before the file existed, so those players' saves are in the
usual place (`%APPDATA%\tssm\saves`, `~/.local/share/tssm/saves`,
`~/Library/Application Support/TSSM Dehydrated/saves`), `config.ini` and `codes.ini` beside
the program (on a Mac in Application Support) and mods in `mods` beside it. With 0.9.9 the
launcher points the game at the new, empty `{data}`; without help their saves would seem gone.

So at the start of the game (`iSystemInit`, before `config.ini` is read),
`iRecompLauncherCopyOld` (`src/SB/Core/pc/iRecompLauncher.cpp`) copies them across once:

- Only when `RECOMPLAUNCHER` is set (and not `0`), and not in local co-op's Player 2. Outside
  the launcher it does nothing at all.
- Each of the saves, Player 2's `local2` folder, `config.ini`, `codes.ini` and the mods is
  copied when its new place is missing or empty and its old place has something. A
  `config.ini` with no `[assets]` section counts as empty: the game always writes every
  setting, so such a file is one the launcher made with only its own rows, and the player's
  old settings replace it. A new place that has data is never touched.
- The old places are as the game used to look for them: `config.ini` beside the program
  (macOS: Application Support), its `[game] save_folder` and `[assets] mods_folder` if set,
  else the per-user folder's `saves`, and `mods` beside the program or in the per-user folder.
- A mod in use (`[assets] mod` in the old `config.ini`, unless `[assets] mods` was off) kept its
  saves apart, in the per-user `mods/<name>/saves` (or in `[game] save_folder`, shared with the
  disc's, when that was set). They and that mod's `local2` go to
  `{data}/saves/mods/<name>/saves` and `.../local2`, after the disc's saves and not while those
  failed (the new saves folder would then hold something, and the disc's would never copy).
- Copy, never move: the old files stay as they were. One log line (`last_run.log`) for each
  thing copied or failed.
- A copy goes to `<new place>.copying` and is renamed into place only when complete. If it
  fails, that temporary is removed and the new place is left as it was, so nothing
  half-copied hides the old saves and the next start tries again. A leftover temporary from
  a start that was killed is removed first.

`tssm_launchercopytest` (`src/SB/Core/pc/tests/launchercopytest.cpp`) checks all of this.

This is temporary: the launcher's guide advises against copy code (it goes stale). When those
players have had time to update, delete `iRecompLauncher.h`/`.cpp`, the test, their CMake
lines and the one call in `iSystemInit`.

## The other small changes

Each acts only under the launcher:

- **A mod's saves** (`iSaveStore.cpp`, `iSaveStoreRoot`): one `TSSM_SAVE_DIR` cannot keep the
  disc's saves and a mod's apart, so with `RECOMPLAUNCHER` set (not `0`, not Player 2) and a
  mod in use they are `{data}/saves/mods/<name>/saves`, as `<user>/mods/<name>/saves` is
  without the launcher, inside the folder the launcher backs up. Outside the launcher
  `TSSM_SAVE_DIR` means what it always did (the tests rely on it).
- **Mods folder** (`iMod.cpp`, `FindFolder`): with `RECOMPLAUNCHER` set, the folder
  `TSSM_MODS_DIR` names is made when missing, so Open Mods Folder works on a fresh install.
- **Code request files** (`iCodesState.cpp`, `iCodesRequestFolder`): in
  `{data}/requests` when `RECOMPLAUNCHER_DATA` is set (else the per-user folder, as before).
- **macOS graphics warm-up list** (`iSystem.cpp`): the player's `gl-pipelines.txt` in
  `{data}/cache`, which the launcher's backups leave out, when `RECOMPLAUNCHER_DATA` is set.

Not changed: `coop_files.cache` stays in the saves folder. Local co-op's Player 2 inherits
`RECOMPLAUNCHER_DATA` and is given a copy of Player 1's cache in its own saves folder
(`iCoopLocal.cpp`), so moving it under `{data}/cache` would make the two copies share one file.

## Updates

No desktop build updates itself (no updater in the Windows, Linux or macOS code), so there is
nothing to turn off under `RECOMPLAUNCHER=1`. The Android app's own updater is a separate
question: the launcher's Android version installs the APK, and `RECOMPLAUNCHER` is not visible
there.

## Starting a download as the launcher would

    python -I tools/recomplauncher/start_like_launcher.py --install <unpacked download> --game <game files> --user <stand-in user folder>

reads the download's own `recomplauncher.json`, sets the variables it names plus
`RECOMPLAUNCHER=1` and `RECOMPLAUNCHER_DATA`, points the per-user folder at the stand-in (old
data put there in advance shows the one-time copy), runs the game for `--exit-after` frames
and lists every file it created or changed, failing if any is outside `{data}`. It opens a
game window: take the GPU lock where the machine is shared.

## Not tested without the launcher

Checked here: the file against the launcher's schema and the settings table, the copy
(`tssm_launchercopytest`), and a packaged Windows x64 zip started as above, with old saves,
`config.ini` and mods from before (everything it wrote was in `{data}`). Not checked: the launcher itself (whether it writes `section/key` into the right INI
section, whether it makes `{data}/mods`, how it picks between the x64 and x86 zips, how an
update treats files the old version left beside the program).
