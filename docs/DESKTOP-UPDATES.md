# Desktop updates

In the game or its launcher, open **Settings → Updates** and select **Check for
updates**. When a newer desktop release is available, select **Download**, then
**Restart now**. Save your progress before restarting. You can turn update
checks off or opt into a check at startup in the same section.

The updater chooses the Windows x64 or x86 ZIP, the Linux x86-64 tar.gz, or the
universal macOS ZIP. It checks the download against the release's `SHA256SUMS`
and GitHub's asset digest when available. The installer runs after the game
closes. It replaces packaged files while keeping saves, configuration and mods.

Use the updater from a writable installation folder or macOS Applications.
RecompLauncher manages its own updates. Source builds use their own build
recipe to keep custom names, icons and other modifications. A macOS bundle with
modified contents must also be updated by hand.

If a file is locked or a replacement fails, check the installer result in
`.tssm-update/result.txt` beside the desktop executable or macOS app. The
installer keeps the original files it moved under `.tssm-update/backup`
if it cannot restore them. Preserve those copies when recovering an interrupted
install.

## Building a release

Configure with `-DTSSM_DESKTOP_UPDATE=ON` and build both `tssm` and `tssm-update`.
Keep the helper beside the game in the input to the Windows and Linux packagers.
For macOS, build both architectures and use `tools/macos/make_universal.sh` so
the package includes a universal helper. The packagers add the updater marker
alongside the helper, or inside the standard signed app on macOS.

Include each desktop archive in the release's `SHA256SUMS`. The updater uses
the same numeric version naming and GitHub release as the console builds.
Windows uses the inbox `curl.exe` and `tar.exe`. On Linux, `curl` and `tar`
must be installed in `/usr/bin`. macOS uses the system tools.
