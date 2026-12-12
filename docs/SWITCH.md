# Nintendo Switch (homebrew)

The port builds as a Switch homebrew program, `tssm.nro`, for consoles that run
custom firmware (Atmosphere). It has run on one console: the build of
2026-10-29, and the build of 2026-11-09, which played and imported saves but
froze on Quit (changed since; untested). The builds after that compile, link
and pack but wait for their own run on the console; "Stubs and gaps" below
says what is still unchecked.

From 0.9.9 the same program has online co-op (section "Co-op on the home
network" below): there is one `tssm.nro` for everything, with no separate
co-op file.

## For players

You need:

1. a Switch running Atmosphere;
2. `tssm.nro`: the prebuilt *TSSM Dehydrated* one from this repository's Releases
   page, or your own, built as described under *Building*;
3. your own copy of the game's files, from an Xbox or a GameCube disc (the
   same files the PC build uses). Extract them on a computer: an Xbox disc
   image with an XISO extractor; a GameCube disc in Dolphin (right-click the
   game, **Extract Entire Disc**). A disc image itself (`.iso`, `.rvz`) is not
   read.

Copy them to the SD card:

| Path on the SD card | What |
|---|---|
| `/switch/tssm/tssm.nro` | the program |
| `/switch/tssm/assets/` | the game's files: the folder with `boot.HIP`, `font.HIP`, `FMV/` (Xbox) and the level folders; from a GameCube disc, Dolphin's `files` folder, or the folder holding `files` and `sys`; from a PlayStation 2 disc, the folder with `SYSTEM.CNF` and `BOOT.HIP`. To use another folder (to switch between releases), choose it in the **Game files** tab with **Browse...** and **Use /switch/tssm/assets** brings the default back |

The program writes everything else into the same folder:

| Path | What |
|---|---|
| `/switch/tssm/config.ini` | settings, written with the defaults on the first run |
| `/switch/tssm/saves/` | saves (docs/SAVES.md) |
| `/switch/tssm/mods/` | mods (docs/MODDING.md) |
| `/switch/tssm/last_run.log` | the log of the last run (`last_run.prev.log`: the one before) |
| `/switch/tssm/crash.log` | crash reports |

Nothing goes into the console's own save system: that belongs to the game used
to start the Homebrew Menu.

**Start it with full memory.** Hold R while you start any game from the HOME
menu (title takeover); the Homebrew Menu opens instead, then pick the game (*TSSM
Dehydrated*, or the name you gave a build of your own). Opened from the Album,
homebrew runs as a small applet with a fraction of the memory;
the game says so on screen and + goes back to the Homebrew Menu (X there tries
anyway, and will most likely run out of memory).

**Quitting.** **Quit game** in the settings window (below) returns to the
Homebrew Menu. Progress since the last save is lost: the game's own
save-on-exit does not run, as on PC. HOME, then Close software, also ends the
game, as for any title.

### The settings window

- **- and +** (hold -, press +) open and close it. Docked with no keyboard
  nothing else opens it, so there is no setting to turn it off. In handheld
  mode three fingers on the screen also open it, and so does `[gui] key` on a
  USB keyboard.
- **B** chooses and **A** goes back, by position as in the game (below);
  **L** and **R** change the tab; the d-pad or the left stick moves. In
  handheld mode a tap works as well.
- It fills the screen in both modes, and its text is larger than on a PC.
- What does nothing on the Switch is not shown: the window mode, the choice of
  renderer (it shows OpenGL 3), the Open with key (`[gui] key` stays in
  config.ini), buttons that would open a folder, a file or a web link, the
  keyboard column and the mouse settings of the Controls tab. Nothing in it
  types text either (that would open the system keyboard), except the Co-op
  tab's code and password, which have a pad of keys of their own (below).
- **Xbox extras** (Settings, after Display): the Xbox release's glow,
  spotlights, moving crowds, water and 60 fps levels, each with the GameCube's
  version one choice away (docs/EXTRAS.md). They are the Xbox's by default, as
  on PC.
- **Gameplay settings** (0.9.8; Enhancements, and one in Controls), each off by
  default so the game plays as the original: **Race timer** in 60ths of a
  second, **Camera** (keep your own camera in the Frogfish, first Dennis,
  second Dennis and King Neptune fights), **Gameplay changes** (Manliness
  Points: *Raise Manliness Point cap to max* and, separately, *Mute Manliness
  Point sound*; full health on sliding and driving levels, Patrick's midair
  spin, the springboard bounce slider from 5% to 50%, for jump pressed or held
  from hitting the springboard until you can jump again, at least a fifth of a
  second) and, in
  Controls, **Turn off D-pad movement**: the D-pad stops moving you in play
  but keeps working in every menu, the pause menu and the settings window
  (the stick moves you). docs/GUI.md describes each. The springboard slider
  is moved with the d-pad or the stick like the others and never opens a
  keyboard. Not yet played on a console.
- **0.9.9's settings** (Enhancements, Cheats, Codes, Developer, Co-op): every
  one is off by default, so the game plays as the original, and the window
  uses the short labels of the small screens, as on the 3DS and Android
  (**Replay tasks**, **Rings shown**, **Time: Both times**, **Tokens: One run**, the
  Cheats and Codes tabs' short rows, **Cancel with jump** for Patrick's smash).
  docs/GUI.md describes each. In co-op the host decides every gameplay
  setting for both players. Not yet played on a console.
- **Save screen text** (Settings, Game): Automatic uses the Switch's own
  words ("Please don't close the game or turn off the console."); any other platform's line
  can be chosen.
- **Cheats** (its own tab, docs/CHEATS.md): the game's nine button codes and
  its Extras screen, and a few port cheats. Its text names ZL and ZR for the
  button codes and L and R for flight, and shows the codes and flight's rise
  button in the Switch's printed letters (X and Y are the other way round from
  the Xbox's).
- **The game's own menus in handheld mode**: touching an item gives it the
  highlight and lifting the finger chooses it; a hint at the bottom of the
  screen ("B Options") is a button. The controller works as always, and a
  touch does nothing during play. `[input] mouse_menus = off` in config.ini
  turns it off.
- **Before the game** (only when the game's files are not found) the same
  tabs show as a launcher, with **Play** and **Quit**.

If a level runs below about 45 frames a second on the console, the SpongeBall
still keeps its full speed: a change from the original game, which slows the
ball at those rates while the falling blocks of the SpongeBall levels do not
slow (`src/SB/Core/pc/PORTING.md`, known divergences). At 60 nothing changes.

### Updates

The TSSM Dehydrated release can update itself from the project's releases on
GitHub. Builds made from the source have no updater unless their builder
turned it on (`TSSM_UPDATE`, below); their settings window has no Updates
section.

The updater needs a network connection (Wi-Fi) and connects only when you ask.
In the settings window, Settings tab, **Updates**:

- **This version**: the version you are running.
- **Check for updates**: asks GitHub for the newest release. The answer is
  "You have the newest version", or "Version X is available (size)".
- **Download and install X**: downloads the new `.nro` (a progress bar shows how
  far it is; **Cancel** stops it), checks it against the release's checksum
  file (SHA256SUMS, which must be signed with TSSM Dehydrated's key in
  SHA256SUMS.sig; an unsigned release is never installed), and puts it in
  place of the `.nro` you started. Then
  **Restart now** quits and starts the new version straight away (progress
  since the last save is lost, as with Quit game), or quit later and start it
  from the Homebrew Menu.
- **Check for updates when the game starts**: off unless you turn it on; then
  the game checks once at each start, and a line at the top of the settings
  window says when a new version is waiting.

**Coming from 0.9.2:** 0.9.2 fetches 0.9.5 with its own updater, which does
not have 0.9.5's host-name fix (`switch/iSwitchUpdate.cpp`). If its **Check
for updates** cannot connect, get 0.9.5 by hand once: copy the new `.nro` over
your old one on the SD card (such as `/switch/tssm/tssm.nro`). Your settings
and saves stay. From 0.9.5 on, the check uses the fixed code.

What it does and does not do:

- It talks to GitHub only (`api.github.com`, `github.com` and its download
  servers), over HTTPS with the console's own certificate checks, and sends
  nothing about you or the console: no IDs, no account, no telemetry. Each
  request carries only the address, `User-Agent: TSSM-port-updater` (GitHub
  wants one), the kind of answer wanted and `Connection: close`.
- It replaces only the `.nro` you started (wherever it is: `/switch/tssm.nro`,
  `/switch/tssm/tssm.nro`, ...). The download goes beside it as
  `<name>.nro.download` and becomes the `.nro` only once its checksum matches.
  Saves, settings, mods and the game's files are never touched.
- Anything that goes wrong (no internet, the server, the checksum, a full card)
  leaves the installed version as it was, and the Updates section says what
  happened. "No update information found" means the releases could not be
  found at all.
- The SD card cannot swap two files in one step, so the install moves the old
  `.nro` to `<name>.nro.bak`, renames the checked download to `<name>.nro`,
  then deletes the `.bak`. If the power goes off between those steps, TSSM is
  missing from the Homebrew Menu: on the SD card, rename `tssm.nro.bak` (in
  the folder you keep the game in, such as `/switch/tssm/`) back to
  `tssm.nro`, and delete any `tssm.nro.download` beside it.
- A copy started with nxlink is not a file on the SD card and cannot update
  itself; start it from the Homebrew Menu.
- The console's date must be about right: the server's certificate is checked
  for its dates, and a clock years off reads as a refused certificate (the
  message says so).
- It needs system version 10.1.0 or newer: older systems lack the root
  certificates GitHub's servers chain to, and the check ends with a refused
  certificate.

### Controls

Joy-Cons (attached or both detached), a Pro Controller, or handheld mode. One
sideways Joy-Con has no right stick, so no camera.

The face buttons follow the Xbox layout the port plays with everywhere, **by
position** (decided 2026-10-29), and everything on screen names them by the
letter **printed** on the Switch:

| Switch button (position) | Does what the Xbox's ... does | Shown as |
|---|---|---|
| B (bottom) | A: jump, accept | B |
| A (right) | B: SpongeBowl, Cartwheel, back | A |
| Y (left) | X: Karate Spin, Star Spin | Y |
| X (top) | Y: Bash, swing | X |
| ZL, ZR | LT, RT | ZL, ZR |
| L, R | white, black | L, R |
| -, + | Back, Start | -, + |

So a prompt that says "B Choose" means the bottom button, and "A Return" the
right one. Where the labels come from (`iPadSwitchLabels`,
`src/SB/Core/pc/iPadTokens.h`):

- **The game's prompts** draw the disc's `pad_button*` pictures, which are the
  Xbox's coloured A, B, X and Y. The Switch set replaces them with pictures
  drawn in code (`iPadPrompts.cpp`; no art is shipped): a dark grey round
  button with the printed letter in white, and dark pills for ZL, ZR, L, R, -
  and +, the way the Switch's own buttons look. Of the three ways to show the
  right letter this is the most legible and the least surprising:
  - swapping which Xbox picture is shown would put the right letter on the
    wrong colour: the red B (the Xbox's "back") on the button that jumps and
    accepts, the green A on the one that goes back;
  - tinting the disc's pictures grey keeps the Xbox's letter, which is baked
    into each picture, so it still needs the swap, and leaves an Xbox-shaped
    letter on a dimmed, low-contrast button;
  - the drawn set is the one the PlayStation, GameCube and keyboard pictures
    already use, so it is drawn the same way on every backend, its white
    letter on dark grey reads at the prompts' small size, and a rebound
    button still shows the button that presses it.
- **Sentences that spell a button out**: "Press the START button" and the
  controller-missing message say +; "Pull" says "Press" (ZR clicks); TR02's
  Sonic Wave race, which kept the PlayStation 2's "Press X ... press L1", says
  B and ZR. They are rewritten in memory, never in the files.
- **The settings window**: the Controls tab names each game button by the Switch
  button in its place (the row config.ini calls `a` is "B"), and the move
  layout reads "Karate Spin on Y"; the built-in file browser's hints, the
  settings combo ("- and +"), the input test's drawing and the on-screen
  touch controls (`input.touch_controls = on`; grey B/A/Y/X, ZL, ZR, R, -
  and +) say the same.
- **The applet-mode screen** (`switch/iSwitch.cpp`) reads libnx's buttons,
  which are named by the printed letter, so its "Press X to try anyway" is the
  top button.

Nintendo's own convention (A on the right accepts) is one constant away
(`kSwitchPrintedLetters` in `src/SB/Core/pc/iPadHostSDL.cpp`); the labels
follow either way. The PC and Android builds use Nintendo's convention for a
Switch Pro Controller plugged into them (bindings name the printed letter, so
A on the right jumps; `tests/input_test.cpp`), and keep their own prompts.
`[pad]` in config.ini rebinds anything (docs/CONTROLS.md); its names are the
Xbox's (`a` is the bottom button).

To see the Switch's labels on a PC, start it with `TSSM_PAD_LABELS=switch`
(PC only): the game's prompts and the overlay's labels become the Switch's,
with or without a controller, and nothing else changes (the bindings and the
controller type stay the PC's).

HOME and Capture belong to the system. The game's clock stops while the HOME
menu is open, while a system applet is in front and while the console sleeps.

## Co-op on the home network

From 0.9.9 `tssm.nro` has online co-op: co-op over the internet and on the home
network (docs/LAN.txt), with a PC, a phone or another Switch. It is the same
program as the normal game, with the same name, icon and Updates section: the
Co-op tab (settings window) is where it starts, and with the tab's switches off
the game plays as it always did. The Co-op tab shows the co-op version code
(eight letters and digits, the same on every platform that has the same game
code); every device in a game needs the same one, which in practice means the
same release. The New 3DS has no co-op.

The program uses the folder `/switch/tssm/` as before. What co-op adds to it:

- the `[coop]` lines in `config.ini` (your name, the last host's address, the
  tab's switches);
- `coop_files.cache` in the saves folder: the record of the game files co-op
  has checked, so the check is quick after the first time.

Saves, game files and the log are the same as without co-op. Only one copy of
the game may be open at a time, as before ("One copy at a time" below).

**Playing:** open the settings window (hold -, press +), Co-op tab.

- **Joining:** the list "Games on this network" shows the games other devices
  host. Pick one with the controller or a tap, then enter the host's code on
  the **code pad**: 32 keys, moved over with the stick or the D-pad and
  pressed with the bottom button, or tapped. The console's keyboard opens for
  the code field as well. "Join by address" stays below, for the internet or
  when the list stays empty. With Wi-Fi off, the list says so.
- **Hosting:** "Host on this network" shows a code, large, for the other player
  to type. "Copy" is not offered: the Switch has no clipboard.
- **Xbox extras:** while joined, the host's choices for the frame lock, the
  spotlights and the crowds are used (docs/MULTIPLAYER.md 16), and their
  Settings rows say so; glow and water stay your own. Yours are back when the
  session ends.
- **Before the game runs:** the launcher (shown when the game's files are not
  found) has a Co-op tab with the switches only; hosting and joining start in
  the game.
- **HOME and sleep:** the game pauses, and its network stops with it. Back
  within about 10 seconds, the game goes on; longer, the session ends and a
  joining player joins again by themselves for a minute. After sleep the
  console's Wi-Fi takes a few seconds to come back; co-op makes its network
  connections again by itself.

## Building

Everything comes from devkitPro. The build runs in devkitPro's MSYS2 shell
(Windows) or any shell with `DEVKITPRO` set (Linux, macOS, the
`devkitpro/devkita64` Docker image).

1. **devkitPro** with the Switch packages:
   `pacman -S switch-dev switch-cmake switch-mesa switch-libdrm_nouveau switch-glad switch-pkg-config`
2. **SDL3**: devkitPro's SDL fork, branch `switch-sdl-3.4` (tested at
   `c329016c0e338ab4397ad930f83330c9fe058348`; upstream SDL's Switch port is
   only for licensed developers), built static with the local patches:

       git clone --depth 1 --branch switch-sdl-3.4 https://github.com/devkitPro/SDL.git <sdl>
       sh tools/switch/build_sdl.sh <sdl> <sdl build dir> <prefix>

   `build_sdl.sh` applies every `tools/switch/sdl/*.patch` not yet applied, so
   running it again on the same clone is how a new patch gets in. `0002` (touch
   events) came after the first builds: a prefix built before it has no touch.

3. **FFmpeg** for the movies: the same decoder-only LGPL configuration as
   Android, static, from FFmpeg's own source (tested: n9.0.2). Paths without
   spaces:

       sh tools/switch/build_ffmpeg.sh <ffmpeg source> <work dir> <prefix>

4. **The port**:

       sh tools/switch/build_port.sh <build dir> <prefix>

   This makes `<build dir>/tssm.nro`, and `tssm.elf` beside it (keep the two
   together: crash reports are offsets into that `tssm.elf`).

`build_port.sh` says why it passes what it passes. The CMake side is the
`TSSM_SWITCH` branch of `CMakeLists.txt`: SDL3 from the prefix
(`TSSM_SDL=system`), librw's OpenGL 3 backend on Mesa through EGL, no Direct3D
or Vulkan, no host tools or unit tests. The .nro carries a RomFS with the
port's own files only (`dist/switch/romfs` and the libraries' licenses), the
NACP and a 256x256 icon. These CMake options set what the Homebrew Menu shows:

| Option | Default | What |
|---|---|---|
| `TSSM_SWITCH_NAME` | `TSSM Dehydrated` | the program's name in the Homebrew Menu (the prebuilt release sets it explicitly, below) |
| `TSSM_SWITCH_AUTHOR` | `TSSM port` | the author line |
| `TSSM_SWITCH_VERSION` | `0.9.9` | the version |
| `TSSM_SWITCH_ICON` | empty | a 256x256 JPEG; empty uses `TSSM_ICON_DIR`'s `icon.jpg` when one was made (docs/ICON.md), otherwise `dist/switch/default_icon.jpg` (the dried sponge and sea star, 256x256) |

CMake caches them, so a build directory keeps what it was configured with
(including an older default) until it is configured again with `-D...`.

`TSSM_PC_TITLE` (the same default name) is what the program calls itself on
screen, as on PC: the settings window's title, the launcher's heading, the
About tab and the first line of config.ini.

The updater (For players, "Updates") is off unless the build turns it on:

| Option | Default | What |
|---|---|---|
| `TSSM_UPDATE` | `OFF` | the Updates section in the settings window; `ON` in the TSSM Dehydrated release (below) |
| `TSSM_UPDATE_REPO` | the project's release repository | the GitHub repository (owner/name) whose latest release it reads |

Leave it off for a build of your own (another name, icon or set of files): a
build with it on offers to replace itself with the public release's `.nro`,
whatever it was before. The configure step warns when it is on with a name
other than `TSSM Dehydrated` or an icon other than
`dist/switch/default_icon.jpg`. With it on, the build needs FFmpeg (libavutil's
SHA-256, already linked for the movies) and the settings window, and
`TSSM_SWITCH_VERSION` must be numbers and dots (`0.9`, `0.9.1`): it is the
version the updater compares, against the version in the release file's name
(`TSSM-Dehydrated-<version>-Switch.nro`), not the release's tag. A release that
carries an older Switch file under its old name (0.9.1 shipped
`TSSM-Dehydrated-0.9-Switch.nro`) is therefore no update for a 0.9 build.

The updater links nothing new: the TLS is the console's own ssl service
(through libnx, already in the image), and `src/SB/Core/pc/iUpdate.h` lists
what it checks. `tssm_updatetest` (a PC build's tests,
`src/SB/Core/pc/tests/update_test.cpp`) runs it against saved copies of the
real releases' JSON and SHA256SUMS (`src/SB/Core/pc/tests/update/`,
remade by `tools/update_fixtures.py`).

The FFmpeg in a .nro is linked statically. Its notice in the About tab says
so, with FFmpeg's copyright line. The LGPL allows a static link when the
program's users can rebuild it with a changed FFmpeg: this repository holds the
program's whole source and these steps, and a shared .nro goes out with the
source of the FFmpeg it was built from (the releases carry it beside the files).

Mesa, libdrm_nouveau and libnx are linked statically too. devkitPro installs no
license files for them, so `dist/switch/licenses` holds them (MIT, MIT, ISC)
with the copyright lines of the sources devkitPro's packages build (switch-mesa
20.1.0-5 is Mesa 20.1.0-rc3; switch-libdrm_nouveau 1.0.1; libnx 4.12.0); the
About tab and the RomFS's `licenses/` carry them. newlib and the GCC runtime are
in the image as well: newlib's licences are its COPYING.NEWLIB and
COPYING.LIBGLOSS, and the GCC runtime's library exception asks nothing of a
program built with it. A release's THIRD-PARTY-NOTICES.txt has all of them.

## Building the TSSM Dehydrated release

The prebuilt .nro is "TSSM Dehydrated": this program under a neutral name, with
the drawn sponge-block icon and, like every build, none of the game's files
(players copy their own, as above). It is an ordinary build with the options
above, from an empty prefix, in a folder whose path has no spaces and no
personal names. The scripts and CMake keep the source and build folders out of
`tssm.nro` (`-ffile-prefix-map`, `-fmacro-prefix-map`, FFmpeg's configure line
with `<prefix>`, `<source>`, `<build>`); the neutral folder keeps the libraries'
debug information clean as well. In devkitPro's MSYS2 shell:

    R=/c/tssm-rel/switch    # any folder without spaces or personal names
    # $R/src/tssm: this branch, checked out with its submodules
    git clone --branch switch-sdl-3.4 https://github.com/devkitPro/SDL.git $R/src/SDL
    git -C $R/src/SDL checkout c329016c0e338ab4397ad930f83330c9fe058348
    # $R/src/FFmpeg-n9.0.2: https://github.com/FFmpeg/FFmpeg/archive/refs/tags/n9.0.2.tar.gz
    # extracted (sha256 6e374ed621e48faa40639307dff48ba6fe574a509977956d2cce9669b7cc27e9)
    cd $R/src/tssm
    sh tools/switch/build_sdl.sh $R/src/SDL $R/sdl-build $R/prefix
    sh tools/switch/build_ffmpeg.sh $R/src/FFmpeg-n9.0.2 $R/ff-work $R/prefix
    sh tools/switch/build_port.sh $R/build $R/prefix \
        "-DTSSM_SWITCH_NAME=TSSM Dehydrated" \
        "-DTSSM_PC_TITLE=TSSM Dehydrated" \
        -DTSSM_SWITCH_AUTHOR=aidp2 \
        -DTSSM_SWITCH_VERSION=0.9.9 \
        -DTSSM_SWITCH_ICON=$R/src/tssm/dist/switch/default_icon.jpg \
        "-DTSSM_VERSION_LINE=0.9.9 (TSSM Dehydrated)" \
        -DTSSM_UPDATE=ON

`TSSM_VERSION_LINE` is the About tab's version line (docs/GUI.md). The
configure step prints `Updates: on, ...` with the repository and the version
the updater compares; a new release raises `TSSM_SWITCH_VERSION` (and the
version line) and publishes the file as `TSSM-Dehydrated-<that version>-Switch.nro`
with its line in the release's SHA256SUMS. Checks on the result:

    $DEVKITPRO/devkitA64/bin/aarch64-none-elf-strings -n 3 $R/build/tssm.nacp | sort -u
    grep -a -c -i -F tssm-rel $R/build/tssm.nro

The first prints the name, author and version given above; the second prints 0
(use the folder's own name). The configure step prints the icon and NACP it
used (`Switch: icon ...`, `Switch: NACP ...`), and the RomFS is
`dist/switch/romfs` plus `licenses/`, as for every build.

## Testing on a console

Start the Homebrew Menu by title takeover, press Y (netloader), then on the PC:

    nxlink -s -a <console IP> tssm.nro

With `-s` the game's output streams back to the PC as it runs, as well as into
`last_run.log`. Arguments after `--` reach the game's command line. The log can
name a co-op partner, so the pull-log server (TCP 28772) runs only for a test
sent with nxlink; started from the Homebrew Menu nothing on the console
listens for it.

A crash writes the registers and the call chain to `crash.log` (and the log) as
offsets into the image:

    tssm:   #3  [tssm.elf+0x2a5f10]

    aarch64-none-elf-addr2line -f -C -e tssm.elf 0x2a5f10

Atmosphere also writes its own report to `sd:/atmosphere/crash_reports/`.

## How it works

### Memory below 4 GB

The game keeps pointers in 32-bit fields, so the port's game arena (128 MB,
`iMemMgr.cpp`) and RenderWare's heap (`iLowHeap.cpp`) must sit below 4 GB. PC
and Android reserve them with `VirtualAlloc`/`mmap` hints. Horizon has no
`mmap`, and under Atmosphere's default 39-bit address-space layout for
homebrew the kernel places the heap, alias and stack regions itself, nowhere in
particular.

`switch/iSwitchLowMem.cpp` takes heap pages and maps them at a free address
below 4 GB that it picks itself, with `svcMapProcessCodeMemory` and then
`svcSetProcessMemoryPermission` (read/write): the calls hbloader makes for
every .nro's own data. When the stack region is below 4 GB (the 36-bit layout,
which `override_any_app_address_space=36_bit` in Atmosphere's
`override_config.ini` gives), `svcMapMemory` into it is the second choice. A
block that could not be put low comes back from the heap, and the game refuses
to start with a message naming the address. `tools/switch/memtest` is a
standalone .nro that tries these calls and prints what the console allows.

Switch memory is real from the moment it is mapped (on PC and Android an
untouched reservation costs nothing), so RenderWare's heap defaults to 64 MB
there instead of 256 MB (`TSSM_RWHEAP_MB` still overrides it).

### The platform layer

| File | What |
|---|---|
| `src/SB/Core/pc/iHostSwitch.cpp` | the iHost seam (paths, files, time, threads, diagnostics) |
| `src/SB/Core/pc/switch/iSwitch.cpp` | start-up (RomFS, nxlink, the applet-mode screen, `TSSM_ASSETS`), the applet hook, the quit, the exception handler, the error applet |
| `src/SB/Core/pc/switch/iSwitchLowMem.cpp` | memory below 4 GB |
| `src/SB/Core/pc/switch/iSwitchUpdate.cpp` | the updater's HTTPS and install (`TSSM_UPDATE`) |

Notes:

- **The updater** (`TSSM_UPDATE`). The core (`iUpdate.cpp`, the same on every
  platform) reads the release's JSON, picks `TSSM-Dehydrated-<version>-Switch.nro`,
  fetches SHA256SUMS, then SHA256SUMS.sig (the signature is checked before any
  checksum is trusted, `iUpdateSign.h`), then the file, follows GitHub's redirects
  only to its four hosts, and hashes the download back from the card before
  anything is replaced. A release is signed once for every system, with the
  desktop source's tools: its docs/DESKTOP-UPDATES.md, "Signed updates", which
  `iUpdateSign.h` names, is not on this branch. `iSwitchUpdate.cpp` gives it a TLS connection: nifm for "is the
  console connected", BSD sockets for the name and the TCP connection, and the
  ssl service for TLS with the system's trusted roots and every check on (the
  chain, the host name, the dates). GitHub's API and github.com chain to
  USERTrust ECC, the download servers to ISRG Root X1; the system trusts both
  from 10.1.0. Both chains reach those roots through a cross-signed
  certificate the servers send today (Sectigo's Root E46 signed by USERTrust
  ECC; ISRG's Root YR signed by ISRG Root X1): if a server stops
  sending it, the check fails with a refused certificate until the system
  trusts the newer root. The service runs non-blocking and is polled every
  tenth of a second, so Cancel, a stalled server (20 seconds; time in the HOME
  menu, where the program is suspended, counts as a second at most) and the
  quit are noticed at once. The name lookup (`getaddrinfo`) is the one step
  that cannot be cancelled; a quit waits for it. The core's HTTP/1.1 client runs over it. The install takes the
  running `.nro`'s path from hbloader's argv[0] (`sdmc:/...`), unmounts the
  RomFS (which holds that file open; nothing reads it after start-up), and
  renames the checked download over it with `iHostRenameReplace`. **Restart
  now** is `envSetNextLoad` with that path, then the usual quit: hbloader
  starts the new `.nro` instead of the Homebrew Menu. The quit stops the
  updater's thread first (`quit: stopping the updater`).

- **Files.** The SD card's `rename` does not replace an existing file, which
  every save and config write relies on; `iHostRenameReplace` moves the old file
  to `.bak`, renames the new one in, then deletes the `.bak`. Paths are
  unprefixed (`/switch/tssm/...`), which libnx resolves against the SD card.
- **The log.** newlib has no `pipe()`, so the tee that copies stdout and stderr
  into `last_run.log` is a device in newlib's table for descriptors 1 and 2
  (`iLog.cpp`); it also writes to the nxlink socket. The PC can pull
  `last_run.log` from TCP 28772 only when nxlink started the game: started
  from the Homebrew Menu, nothing listens (the log says `log server off`).
- **One copy at a time.** A program in title mode can be suspended (HOME)
  while another runs from the Album's Homebrew Menu, so two could share
  `/switch/tssm`. The save folder's claim (`iHostClaimInstance`, and the
  log's) is a lock file in `/switch/tssm/tmp/` opened for writing and held
  until the exit (`iSwitchClaimFile`); `userAppExit` closes it before the
  Homebrew Menu takes the process over. Horizon is expected to refuse a second
  open for writing (`TargetLocked`, 2002-0007), and the second program then
  says the game is already open and closes; from the Album, where the error
  applet does not show, it goes back to the Homebrew Menu and its log says
  why. Untested: only the console can show that the second open is refused.
  Any other result is logged and the game goes on as before.
- **Threads.** libnx's default thread stack is small; every thread made without
  a larger stack gets 2 MB (`pthread_create` is wrapped at link time). The main
  thread has hbloader's 1 MB.
- **Co-op's network thread and the updater's worker** are the program's two
  `std::thread`s. Their start is wrapped at link time too, and each moves
  itself to cores 1 and 2, off core 0, the game thread's: a join's key
  derivation, the first check of the game files and a download's checksum
  would otherwise take the game's own core. The log says where each runs
  (`a std::thread (co-op's network thread or the updater's): cores 1 and 2
  ...`), or that the system refused and it stays where it started.
- **Sockets.** They come up at boot with 6 BSD service sessions instead of
  libnx's 3 (the log says how many it got; with 3 it still works). Co-op never
  blocks in a socket call: it polls without waiting and sleeps 2 ms between
  polls, so it holds no session while it waits. Co-op's addresses come from
  nifm (the console's one current network). The applet hook only raises flags
  for co-op (`iNetSock.h`): after sleep the network thread makes every co-op
  socket again, bound to the same port, and after the HOME menu or an applet
  it makes again those that report an error; a socket whose calls fail as dead
  is made again each second until it works. The random bytes of a join's keys
  come from the system's csrng service.
- **Quitting.** hbloader runs the .nro inside its own process and, when it
  returns, loads the Homebrew Menu into the same memory, so nothing of the
  game may be left running or mapped. Every `exit()` goes through
  `iSwitchQuit` (`exit` is wrapped at link time): it stops the pull-log server
  (port 28772; polled with a stop flag, because a blocked `accept` can keep
  `socketExit` waiting for ever), co-op (a goodbye to the other player and its
  network thread joined, while the sockets are certainly up), the SDL audio
  thread, librw's GL context and
  SDL itself (window, EGL and with it Mesa's GPU session, controllers), then
  runs `exit()` as usual. libnx's `userAppExit` then closes the sockets and the
  RomFS, unmaps the low memory last and returns. Each step writes a
  `tssm: switch: quit:` line to `last_run.log` first, synced, so a quit that
  stops halfway shows where. A step that takes more than 10 seconds makes a
  watchdog write it to `crash.log` and end the process. An exit that did not
  come through the quit (the abort handler's `_exit`, `exit()` on another
  thread), or memory that would not unmap, ends the process instead of
  returning: the console goes to HOME (untested) rather than handing the
  Homebrew Menu memory the game still holds. HOME, then Close software, is the system
  ending the process, which needs none of this. Holding that exit
  (`appletLockExit`, not done) would bring the system's request in as an SDL
  quit, and the quit would then have to end the process instead of returning.
- **Touch.** SDL's Switch touch driver sent no finger-down or finger-up events;
  `tools/switch/sdl/0002-switch-touch-events.patch` fixes it. The port turns on
  SDL's touch-to-mouse there, so a tap is a click in the settings window. The
  game does not take that mouse for a mouse (no mouse look, no keyboard
  prompts); in its own menus the same events are a finger
  (`iMouseLook.h`, "A finger"; `iPadKeyboardTouch`): a touch moves the
  highlight through the menu's own links, as the PC's pointer does
  (`iMenuMouse.h`), and the lift is the accept button. A finger that was
  down before a menu came up, or while the settings window was open, is not
  one. On a PC, `TSSM_TEST_MOUSE=<frame>:touch:x:y,<frame>:lift` plays one.
- **The Xbox extras and the Xbox water** (docs/EXTRAS.md, docs/RENDERING.md,
  "Water") are on, as on PC, through the same OpenGL 3 shaders. The water's
  refraction and reflection targets are at most 1024 on a side, and all of
  them draw with one depth buffer (`iXboxWaterPass.cpp`): each target is
  cleared, drawn and finished before the next, and only its colour is read
  afterwards, so a depth buffer each (two for every water area: eight in
  SC02) would only hold memory. At 1280x720 a target is 1024x768: about 3 MB
  of colour each, 25 MB for SC02's eight, plus the one 3 MB depth buffer
  (about 50 MB before). Not yet run on a console: if SC02 or B301 are slow
  there, **Water: GameCube** in Xbox extras is the way back, and the default
  can follow a measurement.
- **GameCube files** are read as on PC (`iGCPackage`, `iGCSwap`, librw's
  GameCube texture and geometry readers), converted as each level loads.
- **HOME and sleep.** SDL's Switch video driver sends no background or
  foreground events, so an applet hook stands in for them: the game clock stops
  (`iTimeSuspend`) and on return starts again and the audio devices restart
  (`iAudioSDLRestart`), as Android's foreground does. Like Android's, that
  restart replaces one still pending and is not held back, so a device that
  stalled before HOME cannot keep the sound off for up to 30 seconds after it.
- **Graphics.** librw's GL3 device on Mesa (switch-mesa 20.1, nouveau) through
  SDL3's EGL: desktop OpenGL 3.3 core first, OpenGL ES 3.1 if that fails. The
  ImGui overlay uses librw's GL loader (glad).
- **The speed work (docs/RENDERING.md) on this driver.** Read from the code, not
  yet run. Vertex arrays, the stream buffers and the shadows before the frame
  use core OpenGL 3.3, nothing newer. The savings for phones ask first and step
  aside: `EXT_multisampled_render_to_texture` is only tried on OpenGL ES with
  `TSSM_GPU_MSRTT=1` (off by default since it lost depth on a phone) and
  nouveau does not offer it, so the frame takes the ordinary path; glad loads
  up to 3.3 here, so `glInvalidateFramebuffer` is not loaded and the discard is
  skipped; drawing the end of a frame single-sampled is for ES only. On the
  desktop context what stays on from the phone work is the glow reading the
  frame in place of a copy and the stencil cleared with the depth, both plain
  OpenGL.
- **Sound devices.** SDL's driver here is called `switch`, which is not on
  `iAudioSDL.cpp`'s list of drivers that move devices, so a removed device means
  a restart, as on Android. The system has one output and SDL reports no removal,
  so this path is not expected to run. HOME and sleep restart the devices anyway.
- **The frame pacer.** The cap, and the movies' ceiling of 60 (which the default
  cap of 60 already meets), work as on a PC: sleep to the deadline, with vsync
  on top. Android's pacing by the display alone is not turned on here; it may
  be worth trying if a console run shows a dropped frame at a steady interval.
- **The compiler.** GCC builds with `-fno-lifetime-dse` (`CMakeLists.txt`):
  it would otherwise treat what an object's memory held before its constructor
  as dead. On another GCC target it deleted `zLoadingScreen::Init`'s `memset`s. A build
  of this code with and without the flag, compared function by function
  (2026-11-06), showed nothing of that kind here: `zLoadingScreen::Init` came out
  the same, and no game function was found to have lost a store the game needs.
  The 208 functions that differ are destructors storing a vtable into a dying
  object, exception clean-up that never runs, code the linker can now no longer
  drop, stores merged differently, register and spill changes, and factory
  functions that wrote extra zeros into memory `xMemAlloc` had already zeroed.
  No damage was found in the builds before the flag; this comes from reading the
  differences, and not every library function's were read.
  `-fwrapv` and `-fno-delete-null-pointer-checks` are
  not used: clang makes the same assumptions on PC and Android, and neither
  covers the pointer subtraction fixed in `xParticleBatch.cpp`.
- **Dialogs.** SDL's Switch port has no file dialogs and no URL opening (its
  stubs answer "unsupported"), so the GUI's own file browser
  (`gui/iGuiFilePicker.cpp`, docs/GUI.md "The built-in file browser") answers
  every folder and file request instead: the launcher's **Browse...**, the
  Mods tab's folder, and the Saves tab's Import. It is driven by the
  controller (d-pad, the accept button opens or chooses, the back button
  returns or cancels, the top button goes up, L/R page), by touch on the
  handheld screen (tap, drag to scroll; with the touch patch above) or both.
- **Moving saves.** Saves to import go in `/switch/tssm/import/` (the game
  makes the folder; **Import...** opens the browser there): a Dolphin `.gci`,
  a `.gcs`, a memory card image (`.raw`, `.gcp`) or a `.zip` from **Every save
  as a .zip**. Exports go to `/switch/tssm/export/` without a question:
  **Export** beside a slot writes the `.gci` under the name Dolphin gives it,
  **Every save as a .zip** `tssm-saves-YYYYMMDD-HHMMSS.zip`, **Every save into
  a GCI folder** a new `gci-YYYYMMDD-HHMMSS/`; the tab's status line names the
  file. A save replaced by an import is kept as backup 1 of its slot, as on
  every platform. "Open the save folder" is not shown (nothing to open it
  with), nor are the Mods tab's "Open" buttons; it offers **Make the mods
  folder** while there is none.

## Stubs and gaps

What is known not to work or not to exist yet, with the place to change it:

- **One console so far.** The build of 2026-10-29 ran on a console (title
  takeover) with nothing wrong reported except save import, which had no
  dialog (fixed since by the built-in browser). The build of 2026-11-09 played
  and imported saves there, and froze on Quit. The quit, the touch fix and the
  settings window's Switch changes after it have not been on a console yet.
  Claims below marked untested are still untested.
- **Memory below 4 GB** (`iSwitchLowMem.cpp`) works on that one console:
  the kernel took the addresses we chose for `svcMapProcessCodeMemory`. The
  quit unmaps it (`iSwitchReleaseAllLow`), as hbloader unmaps each .nro's own
  read/write data; that the kernel allows it is untested. If it refuses, the
  log says `unmap failed` and the process ends instead of returning to the
  Homebrew Menu.
- **The quit** (Notes above) is untested on a console. A good one ends the log
  with `quit: exit(0): back to the Homebrew Menu`, `stopping the log server`,
  `stopping co-op`, `stopping audio`, `destroying the GL context`, `stopping SDL`, `exiting`,
  the `widen: at exit` report, `closing sockets and the RomFS`, `releasing
  the save folder's claim`, two `low memory ... released` and `returning to
  the Homebrew Menu`.
- **0.9.9 on a console** (co-op, and every 0.9.9 setting): the build compiles,
  links and packs, and the host tests and the updater's page tests pass, but it
  has not been played on a console. For co-op the unchecked parts are the
  sockets' six sessions, the network thread's move off core 0, the code pad
  and the console's keyboard in the Co-op tab, the reasons the tab gives when
  Wi-Fi is off or not connected, and a session through HOME and sleep.
- **Touch** (the SDL patch, the settings window's taps, the three-finger
  toggle and the finger in the game's menus) is untested on a console.
- **0.9.4's and 0.9.5's additions** have not been on a console (the Switch had
  no 0.9.4 release: 0.9.5 is its first update from 0.9.2): the Xbox water and
  extras on this GPU (speed in SC02, B301 and TT01's disco), a level loaded
  from GameCube files (its load time), the launcher with every tab; the
  loading screen (its frames are drawn between pieces of the load and do not
  wait for the display), the Cheats tab (its text names ZL and ZR for the
  button codes, L and R for flight, and shows the codes and flight's rise
  button in the Switch's printed letters, X and Y the other way round from
  the Xbox's), the HUD at the screen's edges, the Xbox,
  PlayStation 2 and PlayStation 3 saves through the built-in browser, and the
  updater's host-name fix (the ssl service is given the host name's length
  without its end byte, `switch/iSwitchUpdate.cpp`). That fix is first used by
  0.9.5's own **Check for updates**: the update from 0.9.2 runs 0.9.2's
  updater, the old code (Updates above, "Coming from 0.9.2").
- **The Sonic Wave Guitar's swirl** (`extras.guitar_distortion`) is on from
  0.9.7 with Xbox files: its pass is written for OpenGL 3, as the Xbox water's
  and glow's are (`rw/xboxdistort.cpp`'s GL3 arm; the same shader runs on the PC's
  OpenGL 3 and in Android's GLES 3). Not yet seen on a console.
- **PlayStation 2 files and water** (0.9.7): the folder holding `SYSTEM.CNF` and
  `BOOT.HIP` is read like the other releases' (the Game files tab says which release
  it found); the PS2 water is the **Water** row's `ps2` choice. Neither has been on a
  console.
- **The exception handler** is libnx's documented hook; that hbloader's process
  reaches it is untested.
- **Folder and file dialogs**: SDL has none; the built-in browser stands in
  (Notes above). Tested on a PC with `TSSM_FILE_PICKER=builtin` (controller
  presses, taps, drags and captures through `TSSM_GUI_SCRIPT`), not yet on a
  console. Its accept and back buttons are the overlay's, which ImGui takes
  by position (the bottom button, B, accepts; the right one, A, goes back), as
  the game does. There is no on-screen keyboard: nothing in the browser types
  a name.
- **Docked/handheld switch mid-game**: the window is always the screen's size
  (windowed, so SDL resizes it on a dock change; untested), the render size is
  chosen at boot from the display SDL reports, and the final blit scales; the
  render targets are not re-created. SDL makes a new window surface there, and
  librw now sets the swap interval only when it changes, so with `video.vsync =
  off` a dock change may turn vsync back on until the next start. Harmless.
- **The launcher** (`gui/iGuiLauncher.cpp`) shows only when the game files are
  not found (`[gui] launcher = always` counts as auto here), at the screen's
  size, with every tab of the settings window (L and R change the tab there
  too); it draws with SDL_Renderer on Mesa, which is untested, and its folder
  picker is the built-in browser (above).
- **Prompts not checked on a console**: the Switch labels were checked on a
  PC with `TSSM_PAD_LABELS=switch` (Controls above).
- **File times**: libnx has no `utimes`, so an imported memory-card save keeps
  today's date (`iHostSetFileTime` returns false).
- **Time zone**: whether newlib's `localtime_r` gives the console's zone or UTC
  is unchecked (the save list's dates show it).
- **Not done yet**: shader warm-up at boot (Mesa compiles each shader on its
  first draw, every launch), CPU boost while loading
  (`appletSetCpuBoostMode`), keeping the screen awake during movies
  (`appletSetMediaPlaybackState`), holding the HOME-menu exit while a save is
  written (`appletLockExit`), a measured peak memory, frame rate.
- **The frame metrics** (`TSSM_PERF`, `rw/perf.cpp`) build here but have no
  per-thread clock or per-thread report: newlib has neither, so their CPU columns
  read as wall time. Nothing runs them unless a build sets that variable.
- **Turning a saving off** on the console takes a rebuild: `TSSM_GPU_OPT`,
  `TSSM_GL_VAO` and the rest are environment variables, and the Homebrew Menu
  has no way to set one.
- **newlib's notices** are not in the RomFS's `licenses/`: a shared build
  passes them on beside the .nro (Building, above).
- **No CI.** A job in the `devkitpro/devkita64` image would keep the target
  building.
- **The updater** has not run on a console. Untested there: the ssl service
  in non-blocking mode, its trust in GitHub's current certificate chains, the
  rename of the running `.nro` once the RomFS is unmounted, and the restart
  through `envSetNextLoad`. Its core is tested on a PC (`tssm_updatetest`).
  Each step writes a `tssm: update:` line to `last_run.log`.
