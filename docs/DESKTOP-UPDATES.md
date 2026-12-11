# Desktop updates

In the game or its launcher, open **Settings → Updates** and select **Check for
updates**. When a newer desktop release is available, select **Download**. The
new version is installed when you quit the game, or at once with **Restart now**
(save your progress first). You can turn update checks off or opt into a check
at startup in the same section. A new version found at startup is named at the
top of the game's picture for a few seconds, and at the top of the settings
window.

The updater chooses the Windows x64 or x86 ZIP, the Linux x86-64 tar.gz, or the
universal macOS ZIP. It checks the download against the release's `SHA256SUMS`
and GitHub's asset digest when available. The installer runs after the game
closes. It replaces packaged files while keeping saves, configuration and mods.

Use the updater from a writable installation folder or macOS Applications.
RecompLauncher manages its own updates. Source builds use their own build
recipe to keep custom names, icons and other modifications. A macOS bundle with
modified contents must also be updated by hand.

## When an update goes wrong

If a file is locked or a replacement fails, the installer puts the old files
back and starts the game again, which says why in the same places.

A crash, a forced close or a power cut during an update is put right the next
time the game starts: an unfinished download is thrown away, and a half-done
installation goes back to the old version.

If the game does not start at all after an update, run `tssm-update`
(`tssm-update.exe` on Windows) in the game's folder. It puts the version from
before the update back. The old files stay in `.tssm-update/backup` until the
new version has been played and quit normally once. On a Mac, quit the game and
move the app from the hidden `.tssm-update/backup` folder beside it back into
place.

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
signed app on macOS.

Include each desktop archive in the release's `SHA256SUMS`. The updater uses
the same numeric version naming and GitHub release as the console builds.
Windows uses the inbox `curl.exe` and `tar.exe`. On Linux, `curl` and `tar`
must be installed in `/usr/bin`. macOS uses the system tools.

The CMake switch is `TSSM_DESKTOP_UPDATE`. `TSSM_UPDATE` is the one of the
Switch, Android and 3DS builds, which have updaters of their own.
