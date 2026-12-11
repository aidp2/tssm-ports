# Desktop updates

From 0.9.10, the Windows, Linux and Mac downloads can update themselves. In the
game (F1) or its launcher, open the **Settings** tab; **Updates** is its last
section. Select **Check for updates**. When a newer version is out, select
**Download**. The new version is installed when you quit the game, or at once
with **Restart now** (save your progress first).

Nothing is looked up until you select **Check for updates**. To have the game
look each time it starts, turn on **At start-up** in the same section; it is
off until you do. A new version found at start-up is named at the top of the
game's picture for a few seconds, and at the top of the settings window.
**Updates** turns the checks off altogether.

0.9.9 and earlier have no updater: download 0.9.10 from the Releases page once,
by hand. Your settings and saves carry over.

The updater takes the Windows x64 or x86 zip, the Linux x86-64 tar.gz, or the
macOS zip, whichever this copy is. It checks the download against the release's
`SHA256SUMS` and GitHub's own checksum of the file. The installer runs after the
game closes. It replaces the downloaded package's files and keeps saves,
settings, mods and anything else of yours beside the game.

Update from a folder of your own (Documents, the desktop, a games folder) or,
on a Mac, from Applications. A copy in a folder the game cannot change, such as
Program Files, says so before anything is downloaded; download the new version
by hand there. RecompLauncher keeps its own copy up to date, so the game's own
updates are off when RecompLauncher starts it. A build of your own has no
updater (see "Building a release").

## When an update goes wrong

If a file is locked or a replacement fails, the installer puts the old files
back and starts the game again, which says why in the same places.

A download that does not match its checksum, breaks off, or is for another
system is deleted, and nothing is changed.

A crash, a forced close or a power cut during an update is put right the next
time the game starts: an unfinished download is thrown away, and a half-done
installation goes back to the old version.

If the game does not start at all after an update, run `tssm-update`
(`tssm-update.exe` on Windows) in the game's folder. It puts the version from
before the update back. If that is stopped part way, the game's next start, or
running `tssm-update` again, finishes it. The old files stay in
`.tssm-update/backup` until the new version has been played and quit normally
once. On a Mac, quit the game and move the app from the hidden
`.tssm-update/backup` folder beside it back into place.

## Building a release

Only the packages on the Releases page have the updater: it replaces the game
with the released one, so a build of your own must not have it.

- Windows: the recipe in `src/SB/Core/pc/README.md` ("Building the TSSM
  Dehydrated release").
- Linux and macOS: the "Build it yourself" commands in [LINUX.md](LINUX.md) and
  [MAC.md](MAC.md), with `-DTSSM_DESKTOP_UPDATE=ON` added to each `cmake -S` and
  `tssm-update` to each `cmake --build ... --target tssm`. Set the version to
  the release's.

Keep the helper, `tssm-update`, beside the game in the input to the Windows and
Linux packagers. `tools/macos/make_universal.sh` joins the two Mac ones. The
packagers add the updater marker alongside the helper, or inside the standard
signed app on macOS. With the helper, they refuse a program whose version is
not the one in the package's name (a reused build folder keeps its old
`TSSM_PC_VERSION`), and the Linux and Mac ones refuse a package that holds a
link.

**macOS:** the Mac updater has not yet run on a real Mac. Until
`tssm_desktop_install_test` and `update_e2e.py` (below) have passed on one,
build the Mac release without `-DTSSM_DESKTOP_UPDATE=ON`: what a Mac copy's
updater does wrong could never be put right for that copy, while a Mac copy
without it is only downloaded by hand, as before.

Windows uses the inbox `curl.exe` and `tar.exe` (Windows 10 1803 and later; not
Wine, where the game says there is no curl). When Windows' curl cannot look up
whether GitHub's certificate was revoked (an antivirus that scans HTTPS, a
network that blocks the lookup), the updater asks once more with
`--ssl-revoke-best-effort`: a certificate known to be revoked is still refused.
On Linux, `curl` and `tar` must be installed in `/usr/bin`; the game says so
when curl is missing. They run without the game's `LD_LIBRARY_PATH` and
`LD_PRELOAD`. macOS uses the system tools.

The CMake switch is `TSSM_DESKTOP_UPDATE`. `TSSM_UPDATE` is the one of the
Switch, Android and 3DS builds, which have updaters of their own.
`TSSM_DESKTOP_UPDATE_TEST` makes a test build (below), never a release.

## What every release keeps

A copy of 0.9.10 updates itself to every later release only if each release
keeps to what 0.9.10's updater reads. Its rules cannot change once it is in
players' hands, so a later release must keep all of these. (A later updater may
read more, but the copies already installed read only this.)

1. **Where.** The release is on `aidp2/tssm-ports` (not renamed or moved) and is
   the one GitHub marks **Latest**: the updater asks for
   `/repos/aidp2/tssm-ports/releases/latest`, which never returns a draft or a
   pre-release. Drafts and pre-releases are never offered. A release marked
   Latest without the desktop packages (one for a console alone, say) makes
   every desktop copy say it is up to date: give such a release the desktop
   packages again, or do not mark it Latest.
2. **Names.** Exactly `TSSM-Dehydrated-<version>-Windows-x64.zip`,
   `-Windows-x86.zip`, `-Linux-x86_64.tar.gz` and `-macOS.zip` (the `.dmg` is
   not read). `<version>` is one to four numbers with dots between, each at most
   nine digits: no letters, no `v`, no `-beta`. The tag's name is not read.
3. **Versions** are compared number by number, a missing number counting as 0:
   0.9.9 < 0.9.10 < 0.9.11 < 0.10 < 1.0 = 1.0.0. Only a higher version is
   offered, so a copy never goes back; the same version is "up to date".
4. **Checksums.** One file named exactly `SHA256SUMS` in the same release, at
   most 64 KB, with a line `<64 hex digits><two spaces, or a space and *><file
   name>` for each desktop package (as `sha256sum` writes them). A name may have
   two lines only with the same sum. GitHub's own checksum of the upload must
   agree with it (it does for a file uploaded as is).
5. **Sizes and counts.** Each desktop package at most 64 MiB; at most 64 files
   in the release (the desktop packages and `SHA256SUMS` among the first 64
   GitHub lists); its JSON at most 1 MiB; at most 128 files in a package and
   256 MiB unpacked.
6. **Links.** The packages are files uploaded to the release, so their links
   are `https://github.com/aidp2/tssm-ports/releases/download/...`. The updater
   follows GitHub's redirect to `objects.githubusercontent.com` or
   `release-assets.githubusercontent.com`, and, for a file GitHub lists with its
   own checksum (the `digest` it gives every upload), to any other
   `<name>.githubusercontent.com`: the checksum comes from `api.github.com`, so
   where the bytes come from does not matter. `SHA256SUMS` must match its own
   `digest`.
7. **Layout.**
   - Windows zip: the files at the top, no folder. It must have `tssm.exe` and
     `tssm-update.exe` built for the zip's Windows (x64 or x86), and
     `tssm-update-package`.
   - Linux tar.gz: one folder, `TSSM-Dehydrated-<version>-Linux-x86_64/`, the
     version the file's name has, holding `tssm` and `tssm-update` (x86-64
     programs), `run.sh` and `tssm-update-package`.
   - macOS zip: `TSSM-Dehydrated-<version>-macOS/TSSM Dehydrated.app/`, with
     `Contents/Info.plist`, `Contents/_CodeSignature/CodeResources`,
     `Contents/MacOS/tssm`, `Contents/MacOS/tssm-update` and
     `Contents/Resources/tssm-update-package`, signed so that
     `codesign --verify --strict --deep` passes (the ad hoc signature the
     packager makes is enough).
   - `tssm-update-package` holds the line `TSSM desktop update package 1`.
   - Every file the updater takes (rule 8) is a regular file: no symbolic or
     hard links, so no `.so` links on Linux and no `.framework` (its
     `Versions/Current` is a link) on a Mac. A package with one is refused
     whole. Only the two programs and `tssm-update-package` must have bytes;
     another file may be empty.
   - Names may start with `./`, but two entries tar takes as one are refused
     whole: the same name with and without `./`, in another case, or a file
     with another entry under its name (`tssm.exe` and `tssm.exe/x`).
8. **What is installed** (Windows and Linux; on a Mac the whole app is
   swapped). The installer is the *installed* version's `tssm-update`, so
   0.9.10's rules decide what of a later package goes in:
   - at the top: `tssm.exe`/`tssm`, `tssm-update(.exe)`,
     `tssm-update-package`, and any `.txt`, `.md` or `.json` file; on Windows
     any `.dll` and `.bat`; on Linux any `.sh`;
   - `licenses/<name>.txt`;
   - on Linux, `lib/lib<name>.so<...>`.

   Anything else in a package (another folder, a program under another name, a
   `.ini`) is left out by 0.9.10. A release that needs such a file must first
   ship an updater that takes it, and keep the file optional for one release.
   Names use only letters A-Z and a-z, digits, spaces and `_ . - ( )`, and do
   not end in a dot or a space. A package never carries `config.ini`,
   `gamecontrollerdb.txt`, `mods/` or saves: those are the player's. A file the
   new version no longer has stays where it was.
9. **The update folder.** A later version must still read the
   `.tssm-update` folder 0.9.10's installer leaves (`backup/`, `payload/`,
   `complete`, `result.txt`, `lock`, `undo`; `iDesktopUpdateFiles.h`): at its
   first start it finds the update in, keeps the old files until its first
   normal end, and then clears them. `undo` means `tssm-update` was putting the
   old version back and stopped: put back the rest of `backup/`, the program
   last.

## Testing a release

`tssm_updatetest` and `tssm_desktop_install_test` (ctest) cover the updater's
parts with stand-in packages. `tools/desktop/update_e2e.py` plays the whole
update with the real game, from one release's package to the next, against
`tools/desktop/update_server.py`, a stand-in for GitHub on this PC:

1. Build the installed version and the offered one with
   `-DTSSM_DESKTOP_UPDATE_TEST=ON` (the offered one at a higher version), and
   package each the release's way. With that switch the updater asks
   `TSSM_UPDATE_TEST_SERVER` (`http://127.0.0.1:<port>`) instead of GitHub, and
   `TSSM_UPDATE_TEST_AUTO=restart` or `quit` presses Download and Restart now (or
   quits) after the check at start-up.
2. Put the offered package and its `SHA256SUMS` in a folder; in another, a
   package for the other system under this system's name, with its own
   `SHA256SUMS`.
3. `python -I tools/desktop/update_e2e.py --installed <package> --offered <folder>
   --wrong <folder> --assets <a copy of the game's files> --saves <a save folder>
   --out <folder> --lock <the GPU lock>`. The scenarios are listed at the top of
   the script: a restart, a quit, a rollback, a bad checksum, a broken download,
   no checksum file, a pre-release, no internet, a wrong system, a locked file,
   a folder that cannot be changed, the default settings and RecompLauncher.
