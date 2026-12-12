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
macOS zip, whichever this copy is. It checks that the release's `SHA256SUMS` is
signed by TSSM Dehydrated's own key (`SHA256SUMS.sig`, see "Signed updates"),
then checks the download against `SHA256SUMS` and GitHub's own checksum of the
file. The installer runs after the game closes. It replaces the downloaded
package's files and keeps saves, settings, mods and anything else of yours
beside the game.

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

A release that is not signed with TSSM Dehydrated's key, or whose signature does
not match, is never installed: the game says "This update isn't signed by TSSM
Dehydrated, so it wasn't installed." Nothing is downloaded and nothing is
changed.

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
link. All three refuse a program built with `TSSM_DESKTOP_UPDATE_TEST` (it
trusts the test server and the test signing key;
`tools/desktop/check_release_build.py` checks a program the same way) and a
private signing key among the files.

Last, put every file of the release in one folder, as it will be uploaded, with
`SHA256SUMS` listing every package (desktop, Android, Switch and 3DS), and sign
it (see "Signed updates"):

    python -I tools/update-signing/sign_release.py sign <tssm-sign> <the primary key file> <folder>

`tssm-sign` is built with the game (`cmake --build ... --target tssm-sign`).
The command first refuses the folder if a file `SHA256SUMS` lists is missing or
has another sum, or if any file, or anything inside a `.zip`, `.apk` or
`.tar.gz`, holds an updater test build's parts or a private key. Then it writes
`SHA256SUMS.sig` beside `SHA256SUMS` and checks it the way the game does. Upload
both with the packages. Every release from 0.9.10 on has `SHA256SUMS.sig`;
0.9.9 and earlier copies do not read it.

The signature is of `SHA256SUMS`'s exact bytes. **Whenever `SHA256SUMS`
changes, sign again**, even on a release that is already published: Mac files
added later, a package replaced, a line fixed. Upload the new `SHA256SUMS` and
`SHA256SUMS.sig` together. A `SHA256SUMS` without its matching `.sig` makes
every copy from 0.9.10 on, desktop and device, refuse the update as "not signed
by TSSM Dehydrated".

Signing needs every file `SHA256SUMS` lists in the folder, so for a published
release download its files first (`gh release download <tag> -D <folder>`), then
add or replace the changed ones and write the new `SHA256SUMS`.

After every upload to a release, check what GitHub now serves:

    python -I tools/update-signing/sign_release.py published <tssm-sign> [<tag>]

It reads `SHA256SUMS` and `SHA256SUMS.sig` back from the release (the Latest
one, or the tag given), checks the signature with the keys built into the game,
and checks that every file `SHA256SUMS` lists is in the release with GitHub's
checksum matching its line.

For a trial run, use `sign_release.py check <folder>`, which signs nothing, or a
throwaway key (`tssm-sign keygen trial <a scratch folder>`). Sign with the
primary or backup key only the files that are about to be uploaded: a signature
cannot be withdrawn.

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
   agree with it (it does for a file uploaded as is). It is signed (rule 10).
5. **Sizes and counts.** Each desktop package at most 64 MiB; at most 64 files
   in the release (the desktop packages, `SHA256SUMS` and `SHA256SUMS.sig` among
   the first 64 GitHub lists); its JSON at most 1 MiB; at most 128 files in a
   package and 256 MiB unpacked.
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
10. **Signature.** One file named exactly `SHA256SUMS.sig` in the same release,
    uploaded as `tssm-sign` writes it: three lines, each ending in a line feed,
    with lower-case hex digits (182 bytes):

        tssm-update-signature 1
        key <16 hex digits>
        ed25519 <128 hex digits>

    The signature is Ed25519 (RFC 8032) of `SHA256SUMS`'s exact bytes, by the
    primary key or the backup key; `key` is the first 8 bytes of that key's
    public key. 0.9.10 reads this version 1 only, and refuses the update when
    the file is missing, is any other size or shape, names another key, or
    does not match. A later format can only be added beside it, in a file of
    another name.

## Signed updates

Anyone who could upload to the repository's releases could otherwise put a
program on every copy whose player selects Download. So the updater installs a
release only when its `SHA256SUMS` carries a signature by one of two keys built
into the game (`src/SB/Core/pc/iUpdateSign.cpp`):

- **primary** (key id `ddf7694256d42595`): signs every release;
- **backup** (key id `616e4b425b94d5c4`): kept offline, used only if the
  primary key is lost or leaked.

The private halves are files named `*.tssm-signing-key`. Keep the backup's only
on removable media (two USB sticks, say), never on the PC that holds the
primary: a break-in that takes both leaves no way to replace them. They never
go into the repository, a package, a release, an email or a chat: `.gitignore`
leaves them out, the packagers refuse them, `tssm_no_signing_keys` (ctest)
looks for them among the repository's files, and `tools/git-hooks/pre-commit`
refuses a commit holding one (`git config core.hooksPath tools/git-hooks` turns
it on in a clone). `tssm-sign keygen` made them; it never writes over a key file
and never prints a private key.

To sign a release: `sign_release.py sign` (see "Building a release"), which
runs `tssm-sign sign <primary key file> SHA256SUMS` once the folder passes its
checks; `tssm-sign sign` on its own also refuses a `SHA256SUMS` whose files are
not beside it with those sums. `tssm-sign verify SHA256SUMS` checks a signed
file with the keys built into the game. The signature is plain Ed25519 of the
file, so other tools can check it as well, given the public key.

If the primary key is lost, sign the next releases with the backup key: every
copy from 0.9.10 on accepts it. Then make a new key pair (`tssm-sign keygen`),
add its public key to `iUpdateSign.cpp` on every branch in place of the lost
one, ship it, and keep the new private key offline as the next backup. If the
primary key is leaked, sign with the backup key too, and ship a version whose
updater no longer trusts the primary key (with a new backup key beside the old
backup); copies before that version still accept the leaked key, so tell
players to update. If both keys are lost, copies can no
longer update themselves: the next version is downloaded by hand once, and it
brings new keys.

0.9.9 and earlier copies ignore `SHA256SUMS.sig` and keep updating the way they
did (Android, Switch and 3DS) or by hand (desktop). The Android, Switch and 3DS
updaters of 0.9.10 check the same signature.

A test build (`TSSM_DESKTOP_UPDATE_TEST`, and `tssm_updatetest`) also trusts a
test key, whose private half is public in `tools/desktop/update_server.py`. A
release build never has it: CMake leaves it out, `tssm_update_release_check`
(ctest) checks the build, and the packagers refuse a program that holds it.

## Testing a release

`tssm_updatetest` and `tssm_desktop_install_test` (ctest) cover the updater's
parts with stand-in packages. `tools/desktop/update_e2e.py` plays the whole
update with the real game, from one release's package to the next, against
`tools/desktop/update_server.py`, a stand-in for GitHub on this PC:

1. Build the installed version and the offered one with
   `-DTSSM_DESKTOP_UPDATE_TEST=ON` (the offered one at a higher version), and
   package each the release's way, with `TSSM_PACKAGE_UPDATER_TEST=1` in the
   packager's environment (without it, a packager refuses a test build). With
   that switch the updater asks
   `TSSM_UPDATE_TEST_SERVER` (`http://127.0.0.1:<port>`) instead of GitHub, and
   `TSSM_UPDATE_TEST_AUTO=restart` or `quit` presses Download and Restart now (or
   quits) after the check at start-up.
2. Put the offered package and its `SHA256SUMS` in a folder; in another, a
   package for the other system under this system's name, with its own
   `SHA256SUMS`. The server signs each `SHA256SUMS` with the test key. Never
   sign a test package with the primary or backup key: a signed test build
   would be installable by every copy.
3. `python -I tools/desktop/update_e2e.py --installed <package> --offered <folder>
   --wrong <folder> --assets <a copy of the game's files> --saves <a save folder>
   --out <folder> --lock <the GPU lock>`. The scenarios are listed at the top of
   the script: a restart, a quit, a rollback, a bad checksum, a broken download,
   no checksum file, no signature, a bad signature, a pre-release, no internet,
   a wrong system, a locked file, a folder that cannot be changed, the default
   settings and RecompLauncher.
