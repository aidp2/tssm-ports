# Nintendo 3DS (homebrew)

**Still in progress.** The 3DS port runs the whole game, but it has been played on a
console only a little: expect rough edges, and see *Known gaps* at the end.

The port builds as a homebrew program for the **New 3DS, New 3DS XL and New 2DS XL**
running custom firmware (Luma3DS), in two packages made from the same program:

- `tssm.cia`, installed with a CIA installer (such as FBI) and started from the HOME Menu;
- `tssm.3dsx`, started from the Homebrew Launcher.

Both use the same folder on the SD card, so the settings and saves are the same in
either. The top screen shows the game at 400 x 240, drawn with citro3d, in stereoscopic 3D
when the 3D slider is up; the bottom screen holds the settings menu.

An original 3DS, 3DS XL or 2DS is not supported and will not be: it has a third of the
CPU and half the memory the game gets on a New 3DS. The game checks at start and says so
on the screen.

## Playing

### What you need

1. A New 3DS, New 3DS XL or New 2DS XL running Luma3DS.
2. `tssm.cia` or `tssm.3dsx` (or both): the prebuilt *TSSM Dehydrated* ones from this
   repository's Releases page, or your own, built as described under *Building*. Your own
   is named *TSSM Dehydrated* unless you give it a name of your own (`TSSM_3DS_TITLE`),
   and can take its HOME Menu icon and animated banner from your game files (*An icon from
   your own game files*, *An animated HOME Menu banner from your own game files*).
3. Your own copy of the game's **Xbox**, **GameCube** or **PlayStation 2** files (the same
   files the PC, Android and Switch builds use).
4. For sound, the console's DSP firmware dump, `sdmc:/3ds/dspfirm.cdc`. Make it once:
   open the Rosalina menu (L + Down + SELECT), Miscellaneous options, Dump DSP firmware.
   Without it the game runs silent and the log says so.

**No sound?** Without that file the bottom screen says so when the game starts, with how to
make it, until you tap it (the game keeps running), and the settings menu's Audio section
says the same while the file is missing. Make the file, then restart the game. An emulator
(Citra, Azahar) has no Rosalina menu, but the game needs the same file there: dump it from
your own 3DS as above and copy it into the emulator's `sdmc/3ds` folder (File > Open Citra
Folder, in Azahar Open Azahar Folder, then `sdmc`, then `3ds`). The game tells the two
cases apart and the bottom screen says the right one.

### Installing

**The .cia.** Copy `tssm.cia` anywhere on the SD card (for example `/cias/`), open a CIA
installer such as FBI, find the file and choose *Install CIA*. The HOME Menu then has
"TSSM Dehydrated" (or the name you gave your own build) with
a sponge block icon (or an icon made from your own game files: see *An icon from your own
game files*). A newer `tssm.cia` installs
over the old one the same way; the settings and saves are files on the SD card
and stay. To remove it: System Settings, Data Management, Nintendo 3DS, Software (or FBI's
Titles, Delete Title). The `.cia` file itself can be deleted once installed.

**The .3dsx** goes in `/3ds/tssm/tssm.3dsx` and starts from the Homebrew Launcher. For a
quick test it can also be sent over the network: in the Homebrew Launcher press Y (the
network loader), then on the PC run `3dslink -a <console IP> tssm.3dsx`.

### The game's files

Put the SD card in a PC and copy the files of your Xbox, GameCube or PlayStation 2 game
disc into the SD card's `3ds/tssm/files` folder (make the folder if it is not there):
`boot.HIP`, `font.HIP`, `plat.HIP`, the level folders (`B1`, `BB`, `JK`, `MN`, ...) and
`FMV`. Xbox: as they are at the top of the disc. GameCube (since 0.9.7): in Dolphin,
right-click the game, choose *Extract Entire Disc*, and copy what is in the `files` folder
it makes. PlayStation 2: the files on the disc as they are at its top (7-Zip opens the
disc's ISO), `BOOT.HIP` and `SYSTEM.CNF` among them; the names in capitals are fine. Not
the folder above them, and not a disc image. The About tab's *Release* row says which
disc's files the game found; below it, the tab lists what differs with each disc's files
(longer loads with the GameCube files, which are converted as each level loads, and about
a third to a half longer than the Xbox files' with the PlayStation 2 files; the title screen; the PS2's simpler distant
models, mono music and sound mix). Copy all of them: a level
whose `.HIP` or `.HOP` is missing stops the game when it is entered, with the file's name
on the bottom screen. A missing movie is skipped.

If the game does not find the files (no folder, an empty one, or no readable `font.HIP`
and `boot.HIP` in it) it says so before anything else: the top screen names the folder,
the bottom screen says what is missing (and, when it sees one, a disc image or the files
one folder too far down). START closes the game.

Everything the game writes goes into the same folder:

| Path on the SD card | What |
|---|---|
| `/3ds/tssm/files/` | the game's Xbox, GameCube or PlayStation 2 files (you copy these) |
| `/3ds/tssm/tssm.3dsx` | the .3dsx, when you use it |
| `/3ds/tssm/config.ini` | settings, written with the defaults on the first run |
| `/3ds/tssm/saves/` | saves (`docs/SAVES.md`) |
| `/3ds/tssm/mods/` | mods (`docs/MODDING.md`) |
| `/3ds/tssm/import/`, `/3ds/tssm/export/` | saves to import, and exported saves |
| `/3ds/tssm/last_run.log` | the log of the last run (`last_run.prev.log`: the one before) |
| `/3ds/tssm/crash.log` | crash reports |

### Controls

The buttons follow the Xbox layout the port uses everywhere, **by position**, as on the
Switch: the bottom button does what the Xbox's A does, and so on round. Everything on
screen names a button by the letter **printed** on the 3DS.

| 3DS control | Does what the Xbox's ... does | In the game |
|---|---|---|
| B (bottom) | A | jump, double jump; menus: accept; car: drive |
| A (right) | B | SpongeBowl, Cartwheel; menus: back; bungee: let go |
| Y (left) | X | Karate Spin, Star Spin, Smash; menus: options |
| X (top) | Y | Bash, swing; skip a cutscene |
| ZL | LT | camera: tap to centre, hold for the close-up; shows the HUD |
| ZR | RT | talk, pick up and throw, Sonic Wave; car: nitro |
| L, R | white, black | nothing in normal play (R also wakes the menus) |
| SELECT | Back | upgrade window |
| START | Start | pause |
| D-pad | D-pad | walk; menus |
| Circle Pad | left stick | move |
| C-Stick | right stick | camera |
| touch screen | - | settings menu and, with *Two-screen menus* on, upgrades and level select |

So a prompt that says "B Choose" means the bottom button, and "A Return" the right one.
The game's button pictures are drawn with the 3DS's letters.

The Circle Pad and the C-Stick do not quite reach the range SDL scales them by, so 85% of
that range counts as full tilt; the dead zone is the Xbox release's (26% of full tilt per
axis). These are the `3ds` preset's defaults (`input.preset = auto` picks it); `[pad]` in
`config.ini` rebinds anything (`docs/CONTROLS.md`), with the Xbox's names (`a` is the
bottom button, `lt` ZL, `white` L).

### The settings menu (bottom screen)

**START + SELECT** (together, in either order) opens the settings menu on the bottom
screen, and closes it again. While it is closed the bottom screen says "START + SELECT:
menu" for 10 seconds after the game starts, then fades to black; a tap on the bottom
screen brings the line back for another 10 seconds. `[gui] bottom_hint_seconds` in
`config.ini` changes the 10 (-1 keeps the line, 0 never shows it). Started without the
sound firmware file, the game shows the no-sound note above the line instead, until a tap
(*No sound?*, above). The game keeps running on the top screen while the menu is open, but
takes no input from the buttons.

- **Buttons**, by position as in the game: the D-pad or the Circle Pad moves, **B**
  chooses, **A** goes back (and closes a box), **L** and **R** change the tab. In the file
  browser **X** goes up a folder and L and R move a page.
- **Touch:** tap anything; drag a scroll bar (a stylus helps: the text is small).
- **Tabs:** Settings, Enhancements, Controls, Saves, Mods, Cheats, About. **Resume** closes the menu; **Quit
  game** asks, then returns to the HOME Menu (the .cia) or the Homebrew Launcher (the
  .3dsx), the same way HOME's Close does (progress since the last save is lost).
- **Settings:** the frame rate (30, or 60 for light scenes), field of view, the glow and
  the screen warp, the four volumes, the save screens' text, the save folder, the menu's
  text size, *Updates* and the *HOME Menu banner* (below). What
  does nothing on the 3DS (the renderer, window and render size, anti-aliasing, vertical
  sync, rumble, touch controls, the keyboard and mouse settings, the Xbox extras) is left
  out.
- **Save screen text** (since 0.9.4): what the save and load screens say in place of the
  Xbox disc's "Please don't turn off your Xbox console." Automatic is the 3DS's own words
  ("Please don't turn off the power or close the game."); the other choices are the Xbox's
  and the GameCube's original lines, the PS2's, a plain one, and the PC's, the phone's and
  the Switch's. It changes at once, a line already on screen too (`[game] save_text` in
  `config.ini`).
- **The GameCube look** (since 0.9.4): the 3DS plays the Xbox files the way the GameCube
  release looks. Every `[extras]` key (glow, spotlights, crowds, water, frame_lock;
  `docs/EXTRAS.md`) is `gamecube` here and has no row in the menu: the moving spotlights of
  No Cheese!, Bubble Blowing Baby Hunt and Turn the Tables on Plankton are off, the fish
  crowds of No Cheese! and Sandwich Driving 101 stand still, and the water (the tanks in
  Google-Eyes and Smelly Knick Knacks, the sea in Dennis Strikes Back) is the GameCube's.
  The 3DS's renderer has no Xbox glow, light beams or Xbox water, so those stay `gamecube`
  whatever `config.ini` says. The Sonic Wave Guitar's swirl (0.9.5 on the other ports) is
  not on the 3DS either.
- **Enhancements:** the start-up screens and the logo movies, the HUD, the race timer, the
  boss cameras, 3D (Auto, Always or Off) and 3D depth (*3D*, below; on this tab since
  0.9.8) and the gameplay changes. `docs/GUI.md` describes each row.
- **Race timer** (since 0.9.8): Enhancements, HUD, *Race timer: In 60ths* shows the timer
  of the races and timed challenges as minutes:seconds:60ths (`[video] race_timer_60ths`,
  off by default).
- **Boss cameras** (since 0.9.8): Enhancements, Camera, *Own camera* for the Frogfish,
  Dennis (first and second) and King Neptune keeps your own camera in that fight
  (`[camera]`, each off by default).
- **Gameplay changes** (since 0.9.8, each off by default): *Manliness cap: Raise to max*,
  *Manliness sound: Mute* (the Manliness Points counter makes no sound; separate from the
  cap), *Slide/drive health: Full health*, *Patrick air spin: On* and *Springboards* (5% to
  50% higher when jump is pressed or held from hitting the springboard until you can jump
  again, at least a fifth of a second).
- **No D-pad moving** (since 0.9.8): Controls, Settings: the D-pad no longer moves you
  (`[input] dpad_move_off`, off by default); the Circle Pad still does.
- **HUD when paused** (since 0.9.7): *Stay at the edges* keeps the HUD at the screen's
  edges while the game is paused (`[video] ui_edges_paused`, off by default).
- **Two-Screen Comfort** (since 0.9.9): Enhancements, two switches, each off by default and
  each working without the other. *Bigger HUD and text* enlarges the HUD, the bosses' health
  bar and the talk and text boxes on the top screen (`[enh] 3ds_big_hud` in `config.ini`);
  beside the game's own pause menus the HUD goes back to its normal size.
  *Two-screen menus* shows the upgrade window's and the pause level select's choices on the
  bottom screen, where you can tap them or use the D-pad and buttons, and moves the HUD
  aside on the top screen while either is open (`[enh] 3ds_two_screen_menus`). The game's
  normal purchase and warp confirmations still apply.
- **HUD position** (since 0.9.6): Enhancements, *HUD position*, *Screen edges* puts the HUD at
  the top screen's real edges (the health top left, the manliness meter top right, the
  chests bottom left, the tokens and the nitro bottom right); *4:3 area* is the original
  place. It switches at once (`[video] ui` in `config.ini`).
- **Cheats** (since 0.9.5): the game's nine button codes and its Extras screen as switches
  and buttons, and a few port cheats (`docs/CHEATS.md`). Its text names ZL and ZR for the
  codes' buttons and L and R for flight, and shows the codes and flight's rise button in
  the 3DS's printed letters (X and Y are the other way round from the Xbox's).

The game sees START and SELECT a moment late: each is held back for up to 120 ms in case
the other follows. If the menu ever misbehaves, `[gui] overlay = off` in `config.ini`
turns it off: the bottom screen stays dark and START and SELECT go straight to the game.

**Saves.** Put a save in `/3ds/tssm/import/` (with a card reader, or FTP): a Dolphin
`.gci`, a GameShark `.gcs`, a memory card image (`.raw`, `.gcp`), or the `.zip` that
**Every save as a .zip** writes on the PC, the phone or the Switch. Then Saves,
**Import...**: choose the file, pick the slots, Import. A save it replaces is kept as a
backup. **Export** beside a slot, **Every save as a .zip** and **Every save into a GCI
folder** write into `/3ds/tssm/export/`. A file too big for the memory free at the time is
refused with a message (a 16 MB Dolphin card fits); anything over 64 MB is no save.

From 0.9.5 **Import...** also takes the Xbox's, the PlayStation 2's and a PlayStation 3's
saves (`docs/SAVES.md` sections 7 to 9; they are converted with the game's own files),
which has not been tried on a 3DS yet. Exporting to those consoles is left out of the 3DS:
its code would take memory the game plays in, and the PC does it with the same saves.

### Updates

The prebuilt *TSSM Dehydrated* files (0.9.4 and later) can update themselves from this
repository's Releases page. Install 0.9.4 by hand once (the files before 0.9.2 have no
updater, and 0.9.2's cannot reach GitHub on a real 3DS: *Coming from 0.9.2*, below); after
that the game can fetch and install each new version itself. Builds made
from the source have no updater unless their builder turned it on (`TSSM_UPDATE`,
*Building the TSSM Dehydrated release*); their settings menu has no Updates section.

Nothing goes online unless you ask. In the settings menu, Settings tab, near the bottom
(just above the HOME Menu banner section), **Updates**:

- **This version**: the version you are running.
- **Check for updates**: asks GitHub for the newest release. The answer is "You have the
  newest version", or "Version X is available (size)".
- **Download and install X**: downloads the new file (a progress bar shows how far it is;
  **Cancel** stops it), checks it against the release's checksum file (SHA256SUMS, which
  must be signed with TSSM Dehydrated's key in SHA256SUMS.sig; an unsigned release is never
  installed, nor used by the banner maker), and
  installs it the way your copy was installed:
  - **the .cia** (started from the HOME Menu): the release's
    `TSSM-Dehydrated-<version>-3DS.cia`, installed over this title by the system's own
    installer, as FBI does. Then **Restart now** quits and starts the new version straight
    away (progress since the last save is lost, as with Quit game), or close the game later
    and start it from the HOME Menu.
  - **the .3dsx** (started from the Homebrew Launcher): the release's
    `TSSM-Dehydrated-<version>-3DS.3dsx`, put in place of the `.3dsx` you started (wherever
    it is: `/3ds/tssm/tssm.3dsx`, `/3ds/tssm.3dsx`, ...). Quit, and start it again from the
    Homebrew Launcher.
- **Check for updates when the game starts**: off unless you turn it on; then the game
  checks once at each start, and a line at the top of the menu says when a new version is
  waiting (since 0.9.7 the bottom screen also says *Update available* under the START +
  SELECT line). Since 0.9.7 the check waits until the title screen is up (60 steady
  frames): from 0.9.4 to 0.9.6 it ran during the start-up loads, where it could fail with
  "The connection to the update server broke off".

**Coming from 0.9.2 on a console:** 0.9.2's updater cannot reach GitHub on a real 3DS (it
always says "Could not connect to the update server": it misread the console's answer to
the connect, and emulators answer differently). Get 0.9.4 by hand once, the way you
installed 0.9.2: the new `.cia` installed over the old one with FBI (*Installing*), or the
new `.3dsx` copied over your old one. Your settings and saves stay. From 0.9.4 on, the
menu's updater works.

What it does and does not do:

- It talks to GitHub only (`api.github.com`, `github.com` and its download servers), over
  HTTPS with the certificate checks always on, and sends nothing about you or the console:
  no IDs, no account, no telemetry. Each request carries only the address, `User-Agent:
  TSSM-port-updater` (GitHub wants one), the kind of answer wanted and `Connection: close`.
- A copy with pictures of its own is never replaced: a .cia or .3dsx built with an icon or
  banner made from your game files (or any picture of your own), and a .cia remade with
  makerom from the public program and a banner of your own. The check still says when a
  new version is out, and why it will not install it; install that one by hand if you want
  it.
- Saves, settings, mods and the game's files are never touched. The download goes to the
  SD card first (`/3ds/tssm/update.cia.download`, or `<your .3dsx>.download` beside it) and
  is deleted afterwards.
- Anything that goes wrong (no internet, the server, the checksum, a full card, the
  system's installer) leaves the installed version as it was, and the Updates section says
  what happened. "No update information found" means the releases could not be found at
  all.
- HOME and sleep work during a check or a download; a download the console slept through
  stops with "the connection broke off" (try again). During the few seconds the .cia
  install itself takes, HOME and sleep wait.
- A .cia update goes in only when the version inside it (the one the HOME Menu shows) is
  the version in its file name. Anything else is refused and the installed one stays.
- A copy sent with 3dslink is not a file on the SD card and cannot update itself; start it
  from the Homebrew Launcher.
- If the console loses power in the second the .3dsx is swapped, the Homebrew Launcher may
  not list the game any more: on the SD card, rename `<your .3dsx>.bak` back to `<your
  .3dsx>` (it is the version you had), delete `<your .3dsx>.download`, and update again.
- The console's date must be about right: the server's certificate is checked for its
  dates, and a clock years off reads as a refused certificate (the message says so).

### HOME Menu banner (the .cia only)

Settings, HOME Menu banner: **Make my banner** gives this console's HOME Menu a 3D Patty Wagon
banner (the car driving, with a voice clip of your choice) and an icon, made from your own
Xbox, GameCube or PlayStation 2 files. Nothing of the game is in the program or the release; the banner is made
on the console, for this console only, and is not to be shared. Choices: the name on the HOME
Menu (TSSM Dehydrated, the whole game name, or your own text through the system keyboard) and
the icon picture (automatic: the Xbox's life ring, the GameCube disc's save icon `SBGCIcon.tpl`,
or its banner picture `opening.bnr`); a name too long for one line is broken between words near
its middle. **Banner sound** (since 0.9.9, with a (?) note) picks what the HOME Menu plays:
**Patrick: How much of a man...** (the default and the only sound before 0.9.9: Patrick's "How
much of a man do I have to be?", the Macho Sound Pack's first clip, `Extra_PSGLO_099a`, 2.94 s
trimmed to 2.80 s) or **SpongeBob: We're meeen!** (one of the five lines he says at random when
he picks up Manliness Points in a fight: `PL/plsx.HIP`'s sound group `ONEL_SB_GOT_MANLINESS_SG`,
its sound `SBGLO_102a`, the same group, order and sound in all three releases; 1.31 s, its
trailing silence trimmed to 1.23 s). Like the name and the icon, a
change is used at the next **Make my banner**; the choice is kept in `banner-maker.ini`
(`sound=patrick` or `spongebob`; a file without it is `patrick`), so the run after an update
makes the same banner. The PlayStation 2 disc has no such picture, so with its files the icon list has only
**Automatic (the standard icon)** and the icon stays the standard one (the name is still
changed). **Put back the standard look** installs the usual icon, banner and name again. A
.3dsx has no HOME Menu title, so there the section only says so.

- **What it needs once: the game's own .cia, which the game fetches itself.** The system lets a
  program read its own icon, banner and RomFS but not its code, so the new title is rebuilt from
  the release .cia of this version; it is only read. When `3ds/tssm/game.cia` is not on the SD card
  (any .cia of this title and version in `3ds/tssm`, `cias` or the SD card's top also works; a
  player who installed by the release's QR code has none), **Make my banner** and **Put back the
  standard look** download it as the first step of the run, with a progress bar and B to cancel on
  the maker's own screens: the player never handles a file. The fetch is this version's
  `TSSM-Dehydrated-<version>-3DS.cia` from the newest release the updater uses (the same HTTPS hosts
  and checks: `SHA256SUMS` must carry a valid `SHA256SUMS.sig`, the file's SHA-256 must match its
  line there, and it must be this title at this version before it is saved; `iUpdateFetchAsset`,
  tested in `tssm_updatetest`; the SOC service is closed again before the maker takes its memory).
  HOME and sleep are held during the fetch (as for the rest of the run); a connection that still
  breaks off leaves no partial file. Off the network, or when the newest release no longer has
  this version's file, the run stops with a failure screen that waits for A (connect to the
  internet and try again; copying the .cia to `3ds/tssm/game.cia` by hand is the second hint),
  and the game starts. While a made banner is in use, the updater keeps each new version's
  verified .cia as `3ds/tssm/game.cia`, even when the old one was deleted. The section shows only
  "Install file: ready" or "will be downloaded when needed"; when the kept file is there it also
  has **Delete the install file** (with a (?) note and a one-line confirm) to free the 5 MB: the
  game downloads it again when it needs it. The confirmation says it needs the internet when a
  download is due.
- **The quiet download.** A made banner from an older version with no .cia of this version on
  the SD card (an install by QR code or FBI, a deleted file, and every update made by 0.9.9's
  updater) never makes the start-up wait for the network: the game starts, and once it runs
  (after about 5 seconds of steady frames, and after the updater's own start-up check) it fetches
  this version's .cia in the background on the updater's lowest-priority worker, checked exactly
  as an update is (the signed `SHA256SUMS`, then the file's SHA-256, then this title and version),
  and keeps it as `3ds/tssm/game.cia`. The next start makes the banner again from it, offline. It
  holds nothing: HOME and sleep work as always. Opening the overlay or a sleep stops it, and it
  starts over once the game runs again (three times at most); a failure (no network, a 404, a bad
  signature) is tried again at the next start, at most once per start. It is skipped when the
  updater's check found a newer version (that update keeps its own .cia). The log's lines start
  with `tssm: banner maker: quiet download:`.
- **The run.** The button saves the choices (`3ds/tssm/banner-maker.ini`), leaves a flag file and
  restarts the game. The start-up sees the flag before the game's memory is taken (the car, its
  skin and 60 posed frames need about 26 MB), shows the work on both screens and streams the new
  title straight into the system's installer (AM; no .cia is written to the SD card; the title
  ID, the saves and the settings stay). `3ds/tssm/banner-maker.log` has the steps. A failed run
  leaves the installed title as it was; a run the player started says why and waits for A. A run
  that got past checking the .cia then starts the game in a fresh process (as the maker always
  did); one that stopped before that (the download failed, the .cia was damaged) goes straight on
  into the game's start-up. A damaged `3ds/tssm/game.cia` is deleted, so the next run gets a whole
  one. `3ds/tssm/banner-maker.running` is there while the maker works: a run cut off by the power
  is told at the next start (a 5-second notice). When the system closes the program during the
  maker's screens, it ends there and the game does not start.
- **How the title is rebuilt.** `3ds/banner/bmCia.cpp`: the ExeFS `icon` and `banner` are
  swapped (and the icon in the .cia's meta section); the ExeFS header and its hashes, the NCCH
  header (sizes, the ExeFS hash, the RomFS offset; signed again with makerom's public test key, as
  makerom signs the release's: the key is built into the open-source makerom, the NCCH header's
  signature in the release verifies with it, it is used only when the .cia's own access descriptor
  names its modulus, and no Nintendo or console key is involved), the TMD's content size, hash and content-info hash and the CIA
  header's size are rewritten; `.code`, `logo` and the RomFS are copied. Three passes over the
  .cia (check it against its own TMD, hash the new content, stream it). `tssm_ciatest` and
  `tssm_makertest` (CMake `-DTSSM_BANNERMAKE=ON`, host tools) run this code on a PC:
  `tools/3ds/banner_cia_test.sh` checks that rebuilding the release with its own art gives the
  same file, that the ExeFS equals makerom's for the same icon and banner, and ctrtool's hash
  checks.
- **Updates keep it.** The updater replaces a title with art of its own only when the icon and
  banner are the ones the maker recorded in the settings file (their SHA-256); the new version
  comes with the standard look. At the next start with this version's .cia on the SD card (the
  one the updater kept, or the quiet download's), the game makes the banner again by itself: a
  3-second notice first ("A new version was installed. Your HOME Menu banner is being made again
  (about 1-2 minutes, then the console restarts). B: later"). B puts it off to a later start;
  otherwise `tried_for` records the version before the work, so a run that fails or is cut off is
  not repeated at every start. An automatic run never waits for a button: a failure is a
  5-second notice, then the game starts. Until the banner is back, the Settings section says so
  in plain words (comes back by itself at a later start, or at the next start, or making it by
  itself did not work), and **Make my banner** does it at once.
- **Versions only count up.** The system refuses a title older than the one installed, and the
  HOME Menu takes a new icon and name only when the version changes, so every run installs the
  title one version above the installed one (what the system and FBI show as its version). The
  game knows its own version from the build, not from the installed title: when the installed
  number is at or above a new release's, the updater installs the release one version above it.
  A release .cia keeps its own number (0.9.8 is 152), so a fresh install shows the real version.
  The new version is also in the title's content ID (its low half, `bmCia.cpp`): the system
  refuses a title with the ID of the one that runs (0xC8E083FC), as the same banner made
  twice had. `tssm_ciaidtest` checks it on a made-up .cia.
- **The restart.** When a run is done the console restarts by itself after 3 seconds (A restarts
  at once). The HOME Menu keeps the old icon and name until that restart. If the restart does not
  happen, the screen says to restart before opening the HOME Menu, and the game starts again.
- **The PlayStation 2 files in the banner maker.** They differ from the Xbox files in two of
  its inputs: the car's skins and the voice clip. The car's model (`patty_wagon_bind.dff`) and
  its anim table are the Xbox's byte for byte; the drive animation has the Xbox's format
  (`SKB1`) with one key a step apart, so the release is told by `PL/PLY2.HIP`'s `PLAT` chunk
  first (`bm::ps2GameFiles`) and the report says `release: PlayStation 2`. The skins
  (`patty_wagon.RW3`, `patty_wagon_02.RW3`) are 256x256 8-bit with a 32-bit palette, swizzled
  for the GS and with mipmaps; `readPs2Texture` (`3ds/banner/bmRw.cpp`) reads level 0 the way
  librw's PS2 raster does (unswizzle, the palette's CSM1 order, alpha 0x80 as opaque) and
  refuses any other PS2 format by name. The clip is the same sound (`Extra_PSGLO_099a.WAV`,
  `C9A153B6` in `MN/MNUC.HIP`), found through the PS2 sound table's `VAGp` entries and decoded
  as mono PS-ADPCM at 44,100 Hz as `iSndPS2Decode` does (2.94 s, cut to 2.80 s like the
  Xbox's). Against the Xbox files: the same 3052 vertices, 3996 triangles and a CGFX of the same
  size (432,408 bytes); the skins differ only where DXT1 and a 256-colour palette round
  differently (two small swatches, a light blue and an orange, are paler and redder in the
  PS2 disc's own palette); the sound matches the Xbox's to a correlation of 0.9999. The
  maker's memory peak is the Xbox files' (`tssm_bannermake`'s heap count 33.1 MB for both).
  `tools/3ds/banner_from_game_files.py` still reads the Xbox files only.

### 3D (the slider)

The 3D slider turns stereoscopic 3D on and sets how deep it is; all the way down is 2D.
The world is drawn for each eye; the HUD, the menus, text and the movies stay at the
screen's depth. The point the eyes meet at follows SpongeBob (or Patrick), so he sits at
the screen and the world goes in behind him; through a fly-through or a cutscene it holds
where it was. The title screen, the pause menu, the options and the galleries are flat. A
New 2DS XL has no slider and is always 2D.

The settings menu's Enhancements tab has a **3D** group:

- **3D:** **Auto** (the default) turns 3D off by itself for a while where the game would
  stutter. **Always** keeps 3D on even where it runs slowly. **Off** is always 2D. With
  Auto and Always the slider still sets how deep the 3D is, and all the way down is still
  2D.
- **3D depth** (0 to 100): how deep the 3D is with the slider at the top.

Both take effect at the next frame, easing in or out as the slider does, and are saved to
`config.ini` with the other settings (the depth when you let go of its slider). In
`config.ini` they are two lines (the game adds both, at their defaults, to a `config.ini`
from an older build; nothing else in the file changes):

    [video]
    stereo = auto
    stereo_depth = 50

`stereo` is `auto`, `always` or `off`, in capitals or not (`Always` and `OFF` work too);
any other word is taken as `auto`, and the log says so. `stereo_depth` is the menu's 3D
depth.

**Auto (the speed guard).** The second eye about doubles the GPU's work. In Auto, when a
busy place keeps losing frames in 3D (not one stutter or two, but about one frame in seven
running late over two seconds, or the GPU over its time for a frame), the game eases 3D out
there by itself and plays in 2D, then eases 3D back in once its frame times say a 3D frame
would fit again: after 3 seconds the first time, twice as long after each later drop (at
most a minute; back to 3 seconds when a level loads). The log says each time 3D goes off
and comes back. **Always** never turns 3D off: it stays on, and the game runs slower where
it has to.

### Drawing effects (`[3ds] effects`)

Every effect is on by default (`effects = all`). `none` is the fastest: it leaves out the
shadows, the fog, the glow, the heat warp and the loading-screen picture. A list picks
some:

    [3ds]
    effects = fog,rtt

| Word | Turns on |
|---|---|
| `none` | nothing |
| `fog` | the fog |
| `rtt` | pictures drawn into textures (render to texture) |
| `shadow` | the characters' shadows (and `rtt`) |
| `glow` | the HDR glow (and `rtt` and `copy`) |
| `warp` | the heat warp (and `copy`) |
| `copy` | screen copies (needed by the glow and the warp) |
| `orthoz` | the depth range of parallel cameras (the treasure chest on the pause and Extras screens) |
| `selftest` | a GPU self-test at start-up, for testing (each step needs its effect on) |
| `all` | all of the above but `selftest` (the default) |

Words go in any case, separated by commas, spaces or `+`; an unknown one is named in the
log and ignored. If the game freezes with one on, set `effects = none` and look at
`last_run.log`; the log says near the start which effects a run has.

### Movies and sound

Movies (`FMV/*.bik`) play their own sound beside the game's, and the picture follows the
sound: on the 3DS a frame that is already late is skipped. Movies need the FFmpeg build
step below; without it they are skipped. The game's own sounds pause while a movie plays,
as on the console.

### Sleep and the HOME Menu

Closing the lid or pressing HOME pauses the game: its clock stops, and the sound stops with
it. When you come back it carries on from the same moment. Back from the HOME Menu the
sound starts again by itself. After a sleep the sound simply carries on; if it has not
come back after about a second, the game starts it again. (An earlier build could hang
after the lid was opened, both screens black and no button working, while it restarted the
sound after the sleep.)

### If something goes wrong

- `last_run.log` (and `last_run.prev.log`) in `/3ds/tssm/` say what happened. Closing the
  game writes a `tssm: 3ds: quit:` line before each step, so a console that goes wrong
  while closing leaves the step it was in as the last line. Sleep and wake are written the
  same way, each line saved to the SD card at once, so if the screens stay black after the
  lid is opened, the log's last line is the step the game stopped at.
- A crash writes the registers and the code addresses on the stack to `crash.log`;
  Luma3DS's own exception screen and dump (`/luma/dumps/arm11/`) follow. Both packages run
  at the address the ELF was linked at, so the addresses are `tssm.elf`'s:

      arm-none-eabi-addr2line -f -C -e tssm.elf 0x2a5f10

- To read the log while the game runs: `3dslink -s` streams the game's output back (only
  for a .3dsx sent with 3dslink; Windows Firewall blocks that incoming connection by
  default), or `TSSM_3DS_LOG_SERVER=on` in `test-env.txt` (*Test settings*, below) makes
  the game serve `last_run.log` on TCP port 28772. Otherwise the game opens no network
  connection at all (unless 3dslink started it).

## Building

Everything but the two `.cia` tools comes from devkitPro. The build runs in devkitPro's
MSYS2 shell (Windows) or any shell with `DEVKITPRO` set (Linux, macOS, the
`devkitpro/devkitarm` Docker image).

1. **devkitPro** with the 3DS packages:
   `pacman -S 3ds-dev 3ds-cmake 3ds-pkg-config` (devkitARM, libctru, citro3d, citro2d and
   the 3DS tools: 3dsxtool, smdhtool, 3dslink, picasso, tex3ds). Tested with devkitARM's
   GCC 16.1. A build with the updater (`TSSM_UPDATE`, *Building the TSSM Dehydrated
   release*) also needs devkitPro's mbedtls: `pacman -S --needed 3ds-mbedtls` (tested:
   2.28.8-1, which brings 3ds-zlib).
2. **The source and its submodules**:

       git clone --branch 3ds <this repository's address> tssm
       cd tssm
       git submodule update --init --depth 1

3. **SDL 3**: upstream SDL's own 3DS port, from this repository's `third_party/SDL`,
   built static, with the patches in `tools/3ds/sdl/` applied to that source first (they
   put time limits on the 3DS audio driver's waits, so a wake from sleep cannot leave it
   waiting for ever):

       sh tools/3ds/build_sdl.sh third_party/SDL <sdl build dir> <prefix>

   The script applies the patches itself and skips one that is already applied, so git
   shows `third_party/SDL` as modified afterwards; that is expected.

4. **FFmpeg** (optional, for the movies): the decoder-only LGPL build the Switch and
   Android use, for armv6k, from an FFmpeg release (tested: n9.0.2), installed into the
   same prefix:

       sh tools/3ds/build_ffmpeg.sh <ffmpeg source> <work dir> <prefix>

   None of the three paths may contain spaces (FFmpeg's configure); build into a plain
   folder.
5. **The port**:

       sh tools/3ds/build_port.sh <build dir> <prefix> [-DTSSM_ICON_DIR=<icons>]

   This makes `<build dir>/tssm.3dsx`, `tssm.cia` (step 6) and `tssm.elf` beside them.
   Keep the ELF with them: crash reports are addresses in that `tssm.elf`.
   `build_port.sh` runs CMake's configure step only when the build folder is new, so the
   `-D` settings here and in step 6 count on the first run only: pass them then, or
   delete the build folder first. The build applies the port's patches inside
   `third_party/librw`, so git shows that submodule as modified afterwards; that is
   expected.
6. **For `tssm.cia`**: makerom (Project_CTR, tested v0.19.0) and bannertool (tested 1.2.0,
   the diasurgical fork), which devkitPro does not have. CMake finds them on the `PATH`, in
   the folder `TSSM_CTR_TOOLS` names (a CMake variable or an environment variable), or as
   `-DTSSM_MAKEROM=<makerom>` and `-DTSSM_BANNERTOOL=<bannertool>`; without them it says so
   and makes the .3dsx alone. The target is `tssm_cia`, part of the default build.
   bannertool cuts the HOME Menu name at 32 characters; with Python 3 on the `PATH` (or
   `-DTSSM_PYTHON=<python>`) `tools/3ds/smdh_names.py` writes it whole. devkitPro's MSYS2
   shell has no Python of its own: pass a Windows one, for example
   `-DTSSM_PYTHON=/c/Python314/python.exe`, on the first run (or delete the build folder
   first; see step 5).

On Windows, run all of it from devkitPro's MSYS2 shell; its CMake wants MSYS paths
(`/e/...`, not `E:/...`). GCC writes large temporary files to `TMP`/`TEMP`: point them at
a drive with room if the system drive is short of space.

`build_port.sh` says why it passes what it passes. The CMake side is the `TSSM_3DS` branch
of `CMakeLists.txt` (`CMAKE_SYSTEM_NAME` `Nintendo3DS`, from devkitPro's `3DS.cmake`):
SDL 3 from the prefix, the citro3d renderer (`TSSM_RENDER_BACKENDS=C3D`), the settings
menu on the bottom screen (`TSSM_GUI`), FFmpeg's movie decoder when the prefix has it, no
host tools or unit tests. The .3dsx carries a RomFS with the libraries' licences only, an
SMDH with the name "TSSM Dehydrated" (`TSSM_3DS_TITLE` replaces
it), the description "Homebrew port <version>" (`TSSM_3DS_VERSION`), the author "aidp2"
(`TSSM_3DS_AUTHOR`) and a 48x48
icon: the one made from your own game files with `TSSM_3DS_ICON` (see *An icon from your
own game files*), or else `TSSM_ICON_DIR`'s `icon-48.png` when one was made
(`docs/ICON.md`), otherwise libctru's default.

### The .cia

`tssm.cia` is the same `tssm.elf` and RomFS as the .3dsx, packed by makerom with
`tools/3ds/tssm.rsf`, an SMDH made by bannertool (name and description "TSSM
Dehydrated", publisher "aidp2" (`TSSM_3DS_AUTHOR`), region free, New 3DS
only, no system save data; `tools/3ds/smdh_names.py` then writes the whole name, which
bannertool cuts at 32 characters) and a banner. The banner picture, the icon and the
banner's sound are the port's own, made by `tools/3ds/draw_cia_art.ps1` (a sponge block
and the name) and `tools/3ds/make_chime.py` (a two-note chime) into `dist/3ds/cia_*`;
nothing of the game's or anyone's logo goes in, and `tools/check_icon_art.py` knows the
pictures. A banner and an icon made from your own game files can replace the plain ones:
see *An animated HOME Menu banner from your own game files* and *An icon from your own
game files*.

| RSF setting | Value | Why |
|---|---|---|
| UniqueId | `0xF7553` (title ID `000400000F755300`) | in the 0xF0000-0xFFFFF range homebrew uses; the same for every build, so a new one installs over the old |
| ProductCode | `CTR-H-TSSM` | the usual homebrew form |
| Logo | `Homebrew`, in the ExeFS (`-exefslogo`) | makerom's built-in community splash, nothing of the game's. The HOME Menu reads a title's logo when it starts it; a .cia with none stops there with an error screen |
| SystemModeExt | `124MB` | the New 3DS mode the Homebrew Launcher gives a .3dsx: the same heap and linear heap |
| SystemMode | `64MB` | an old 3DS gets only as far as the "not supported" screen |
| CpuSpeed, EnableL2Cache | `804MHz`, on | what the .3dsx asks for at start |
| ReleaseKernel | 2.44 | puts the linear heap where the .3dsx has it |
| StackSize | `0x3000` | only the start-up's: libctru moves the main thread to its 1 MB stack |
| MaxCpu, CanAccessCore2 | `0x9E`, on | core 2 for SDL's audio thread on a New 3DS; the system core's 30% if core 2 is refused |
| FileSystemAccess | DirectSdmc, DirectSdmcWrite | everything is in `sdmc:/3ds/tssm`, as for the .3dsx |
| SaveDataSize | 0 | saves are files on the SD card |
| ServiceAccessControl | APT:U, fs:USER, hid:USER, ir:rst, gsp::Gpu, dsp::DSP, soc:U, cfg:u, ptm:sysm; with `TSSM_UPDATE` also ac:u, am:net, ssl:C | what the program uses; the updater adds the network's state (ac:u), the title installer (am:net, as FBI's CIA has) and the ssl service's random numbers for its TLS (ssl:C) |
| EnableCrypt | off | homebrew CIAs are not encrypted; Luma3DS runs them |

At run time only where closing goes differs: libctru's exit returns an installed title to
the HOME Menu and a .3dsx to the Homebrew Launcher. The log's start says which it is, and
the settings menu's Quit names that menu.

The title version follows `TSSM_3DS_VERSION`: 0.9.9 is the TMD's and the ticket's 0.9.9
(`0 << 10 | 9 << 4 | 9`, 153; 0.9.8 was 152, 0.9.7 151), which the system compares when one build is
installed over another. makerom v0.19.0 loses the minor number, so CMake gives makerom the
major and the micro and `tools/3ds/cia_version.py` then writes the whole version into the
TMD and the ticket (no hash covers the field). Without Python the version stays `major.0.micro` (a
warning says so). The releases up to 0.9.1 carry 0.0.0 and 0.0.1.

### Building the TSSM Dehydrated release

The prebuilt `tssm.3dsx` and `tssm.cia` on this repository's Releases page, *TSSM
Dehydrated*, are this build with six settings: the name "TSSM Dehydrated"
(`TSSM_3DS_TITLE`: the SMDH's short and long title in the Homebrew Launcher and the HOME
Menu, the About tab's heading and the game-files screen), the release's version
(`TSSM_3DS_VERSION`, 0.9.9 for TSSM Dehydrated 0.9.9), author "aidp2", the updater
(`TSSM_UPDATE`), the port's own icon for both files (`dist/3ds/cia_icon.png`) and the
banner picture
`dist/3ds/cia_banner_dehydrated.png` with the port's chime (`TSSM_3DS_BANNER` takes a
256x128 PNG as well as a .bnr). `tools/3ds/draw_cia_art.ps1 -OutDir dist\3ds -Subtitle
Dehydrated -BannerFile cia_banner_dehydrated.png -BannerOnly` draws that picture. Nothing
of the game is in either file: the RomFS holds the licence texts only (and the updater's
CA list, below). The .cia keeps the
title ID `000400000F755300`, so it installs over an earlier build's .cia (the settings and
saves are files on the SD card and stay).

The program keeps source file names (in its assert messages; `build_ffmpeg.sh` maps
FFmpeg's folders out itself and names them by their role in FFmpeg's configure line), so
build in a work folder whose path has no spaces and nothing private in it, from a
checkout of this branch inside it. In devkitPro's MSYS2 shell, with makerom and
bannertool on the `PATH` and FFmpeg n9.0.2's source extracted into the work folder:

    R=/c/tssm-rel/3ds     # the work folder
    S=$R/src              # this branch, checked out with its submodules (Building, step 2)
    cd $S
    MAP="-ffile-prefix-map=$(cygpath -m $R)/= -ffile-prefix-map=$R/="
    CFLAGS="$MAP" CXXFLAGS="$MAP" sh tools/3ds/build_sdl.sh third_party/SDL $R/sdl $R/prefix
    sh tools/3ds/build_ffmpeg.sh $R/FFmpeg-n9.0.2 $R/ffmpeg $R/prefix
    CFLAGS="$MAP" CXXFLAGS="$MAP" sh tools/3ds/build_port.sh $R/build $R/prefix \
      -DTSSM_PYTHON=/c/Python314/python.exe \
      "-DTSSM_3DS_TITLE=TSSM Dehydrated" -DTSSM_3DS_VERSION=0.9.9 -DTSSM_3DS_AUTHOR=aidp2 \
      -DTSSM_3DS_ICON=$S/dist/3ds/cia_icon.png \
      -DTSSM_3DS_BANNER=$S/dist/3ds/cia_banner_dehydrated.png \
      -DTSSM_UPDATE=ON

`-DTSSM_PYTHON` names any Python 3 (step 6; `tools/3ds/cia_version.py` also needs it, for
the .cia's title version). On Linux or macOS, `MAP` is
`-ffile-prefix-map=$R/=`. The files are `$R/build/tssm.3dsx` and `$R/build/tssm.cia`;
keep `$R/build/tssm.elf` for crash reports. Before sharing them, look for your own folder
and user names in both files, and in the .cia's program, which makerom compresses: unpack
it with ctrtool (Project_CTR, tested v1.3.0). `x/exefs/icon.bin` is the SMDH (names,
publisher, icon), and the RomFS holds the `licenses/` texts only (and, with the updater,
`update/cacert.pem` and `update/art.txt`):

    cd $R/build && mkdir -p x
    ctrtool --contents=x/c tssm.cia
    ctrtool -t ncch --exefsdir=x/exefs --romfsdir=x/romfs x/c.0000.*
    arm-none-eabi-strings -a tssm.3dsx x/exefs/code.bin | grep -i -e <your user name> -e Users
    find x/romfs -type f

`-DTSSM_UPDATE=ON` builds in the updater (*Updates*, above); the configure step prints
`Updates: on, ...` with the repository and the version the updater compares. A new release
raises `TSSM_3DS_VERSION` and publishes the files as `TSSM-Dehydrated-<that
version>-3DS.cia` and `-3DS.3dsx`, each with its line in the release's SHA256SUMS.

| Option | Default | What |
|---|---|---|
| `TSSM_UPDATE` | `OFF` | the Updates section in the settings menu; `ON` in the TSSM Dehydrated release |
| `TSSM_UPDATE_REPO` | this repository | the GitHub repository (owner/name) whose latest release it reads; named nowhere else |
| `TSSM_3DS_UNIQUE_ID` | `0xF7553` | the .cia's unique ID; another one makes a title of its own (test builds) |
| `TSSM_UPDATE_TEST_BUILD` | `OFF` | test builds only, never a release: the updater's test hooks, and `config.ini` and the saves in `TSSM_UPDATE_TEST_DATA`; refused with the game's unique ID |
| `TSSM_UPDATE_TEST_DATA` | `sdmc:/3ds/tssm-update-test/data` | a test build's folder for `config.ini` and the saves (never inside `sdmc:/3ds/tssm`) |
| `TSSM_UPDATE_TEST_SOURCE` | empty | test builds only: a folder on the SD card that stands in for GitHub (its `SHA256SUMS.sig` may be signed with the test key, which only a test build trusts) |

Leave `TSSM_UPDATE` off for a build of your own (another name, icon or set of files). With
it on and an icon or banner of your own (`TSSM_3DS_BANNER` a .bnr or a picture that is not
one of the port's two, `TSSM_3DS_ICON` not `dist/3ds/cia_icon.png`, or `TSSM_ICON_DIR`),
the configure step says `Updates: this build has an icon or banner of its own`: such a
build reports new versions and never replaces itself. The same happens when one of the
port's own pictures or its chime (`dist/3ds/cia_icon.png`, `cia_banner.png`,
`cia_banner_dehydrated.png`, `cia_chime.wav`) is not the committed one: `CMakeLists.txt`
keeps each one's SHA-256, and a warning names the file. With it on, the build needs
FFmpeg (libavutil's SHA-256, already linked for the movies), the settings menu, mbedtls
and, for the .cia, Python, and `TSSM_3DS_VERSION` must be up to three numbers (at most
63.63.15): it is the version the updater compares, against the version in the release
file's name, not the release's tag, and the updater installs a .cia only when its title
version is that one.

### An animated HOME Menu banner from your own game files

The `.cia` built above has a plain banner: the port's own sponge picture and a short chime,
because nothing from the game can be in this repository. If you want the HOME Menu to show
the game instead, `tools/3ds/banner_from_game_files.py` makes a banner from **your own copy**
of the game files: the Patty Wagon with SpongeBob and Patrick, moving in 3D on the top
screen, with the first clip of the Extras menu's Macho Sound Pack (trimmed to under 3
seconds; `--sound spongebob` takes SpongeBob's "We're meeen!" instead, as the game's Banner
sound choice does). It also makes a flat version, a still picture of the car with the same sound, to
use if the 3D one does not show. The icon is made separately (next section).

You need:

- **Python 3.8 or later** (`python3`; on Windows `python` or `py`) for the script.
- **pycgfx** (MIT licence, <https://github.com/skyfloogle/pycgfx>, tested at commit
  6c2e0cd), which turns the model into the HOME Menu's 3D banner format, with its two
  Python packages, gltflib (MIT) and Pillow (MIT-CMU), in a venv of **Python 3.10 or
  later** (pycgfx does not run on older ones). The script runs it through
  `tools/3ds/pycgfx_aligned.py`, which changes only where pycgfx puts the textures and
  lookup tables in the file: on 128-byte boundaries (pycgfx puts them on 16). A HOME Menu
  froze, each time the title was selected, on a banner whose textures were 32 bytes past
  such a boundary, and showed the same banner properly with them on it. pycgfx's own files
  are not changed.
- **bannertool** (1.2.0, the diasurgical fork; GPL) and **makerom** (Project_CTR; MIT), the
  same two tools the `.cia` already needs (step 6 above).

None of these are in this repository; you fetch them yourself. The script was made and
tested with the **US** Xbox game files (it reads `MN/mnui_US.hip`); with another
language's files it stops with "not found in the game files".

The steps, run from this repository's folder:

1. Get pycgfx and its packages (once):

       git clone https://github.com/skyfloogle/pycgfx <pycgfx>
       git -C <pycgfx> checkout 6c2e0cd
       python3 -m venv <pycgfx>/venv
       <pycgfx>/venv/bin/pip install gltflib pillow

   On Windows the venv's programs are `<pycgfx>\venv\Scripts\pip` and
   `<pycgfx>\venv\Scripts\python.exe`. Check that the venv's Python is 3.10 or later
   (`python3 --version`).
2. Make the banner from your game files (the folder with `BB/`, `MN/`, `PL/` ... that you
   copy to the SD card's `3ds/tssm/files`) into a folder **outside** this repository (the
   script refuses a folder inside one, so the game's files cannot end up in a commit):

       python3 tools/3ds/banner_from_game_files.py <game files> <banner folder> \
           --pycgfx <pycgfx> --pycgfx-python <pycgfx>/venv/bin/python \
           --bannertool <bannertool>

   `<bannertool>` is its path, or just `bannertool` if it is on the `PATH`; the same goes
   for the Python after `--pycgfx-python`. The script checks both before it starts.
   It takes under a minute. The folder then holds `banner.bnr` (the 3D banner),
   `banner_flat.bnr` (the flat one), `banner_preview_0.png` to `_3.png` (how the 3D banner
   will look, the HOME Menu's bars darkened), `banner_report.txt` and the pieces they were
   made from.
3. Build the `.cia` with it: add `-DTSSM_3DS_BANNER=<banner folder>/banner.bnr` when the
   build folder is first made,

       sh tools/3ds/build_port.sh <build dir> <prefix> -DTSSM_3DS_BANNER=<banner folder>/banner.bnr

   or, for a build folder that already exists,
   `cmake -DTSSM_3DS_BANNER=<banner folder>/banner.bnr <build dir>` and build again. The
   build says `3DS: tssm.cia's banner: ...` and puts that banner in `tssm.cia` instead of
   the plain one. Use `banner_flat.bnr` the same way for the flat banner, and
   `-DTSSM_3DS_BANNER=` (empty) to go back to the plain banner. Without the option nothing
   changes. If you run makerom yourself, give it `-banner <banner folder>/banner.bnr`.

   Keep `<build dir>` outside this repository's folder, or under its `build/` folder: the
   build copies the banner into it, and the `.cia` holds it. (`.gitignore` also ignores
   `.cia`, `.3dsx`, `.bnr`, `.cgfx`, `.icn` and `.smdh` files anywhere, but a build folder
   elsewhere in the clone would still hold the game's files.) On Windows, step 2 runs in a
   Windows Python with Windows paths (devkitPro's shell has no Python), while this step runs
   in devkitPro's shell, whose CMake wants MSYS paths (see *Building*): write the banner's
   path as `/c/...`, not `C:\...`.

**Keep it to yourself.** The banner folder, the `.bnr` files and any `.cia` built with them
contain the game's model, textures and voice from your copy: do not share or upload them.

Your banner build is the same title as the release's `.cia` (the unique ID `0xF7553`), so
installing the release's `.cia` on that 3DS (with FBI, or its QR code) replaces yours, with
its banner, icon and full name; the settings and saves stay. Install your own `.cia` again
to get it back.

The script keeps the 3D banner to what the HOME Menu loads: the model file at most 512 KB,
its textures and lookup tables on 128-byte boundaries (it checks the file pycgfx made and
stops before making the `.bnr` if one is not), the sound stereo and at most 3 seconds.

**Tried on a console:** the car driving (`--anim patty_wagon_drive.anm --fit`, below)
shows properly on a New 3DS XL's HOME Menu. **Not yet tried on a console:** the default 3D
banner (about 800 KB) is bigger than any banner a console has shown so far (about 700 KB).
If the HOME Menu shows no banner for the game, or its sound is garbled, build with
`banner_flat.bnr` instead.

Options:

- `--anim`: which of the car's animations it plays. The default is the boost
  (`patty_wagon_fast.anm`); `--anim patty_wagon_drive.anm` is the car driving and
  `--anim patty_wagon_idle.anm` the car standing. Add `--fit` with these two, because the
  default size and position are set for the boost.
- `--fit`: works out the size and position that keep the whole animation between the HOME
  Menu's top and bottom bars, centred, and prints them (`--top-margin` and
  `--bottom-margin` set how much room is left; `--scale` and `--offset` set them by hand).
- `--no-seam-fix` leaves out the small overlaps that hide the joins between the model's
  moving parts (smaller, but thin cracks can show as it moves); `--no-preview` skips the
  pictures; `--skinned` is for experiments only (that kind of banner has been reported to
  freeze the HOME Menu).
- `--two-sided-sheets off` leaves out the back sides the script gives the car's thin
  single-layer pieces: the propeller, the flag's cloth, the windshield and a small flat
  piece under the front. The game shows these from both sides, but the banner hides the
  back of every face, so without a back side of their own they vanish when they turn away
  (the flag seen from the car's right, the propeller from behind). With `off` the car is
  made as earlier versions of this script made it, without those back sides.

### An icon from your own game files

The `.cia`'s icon is the port's plain sponge block, and the `.3dsx` has libctru's default
icon, because nothing from the game can be in this repository.
`tools/3ds/icon_from_game_files.py` makes the icon from **your own copy** of the game
instead, from one of the two small pictures the Xbox dashboard showed for the game, which
its `DEFAULT.XBE` carries:

- the **title image** (the default): the movie's logo in a life ring. The script fits the
  icon to the ring and the logo, leaving out most of the dark green around them
  (`--whole` keeps the whole picture);
- the **save image** (`--image save`): a Krabby Patty.

It needs Python 3.8 or later and nothing else, and like the banner script it will not
write into a folder inside a git repository.

1. Make the icon. `<game files>` is the folder with `DEFAULT.XBE` in it, the file at the
   top of the Xbox disc next to `boot.HIP` (the SD card does not need it, so if your copy
   of the files lacks it, copy it from the disc, or give the path of `DEFAULT.XBE` itself):

       python3 tools/3ds/icon_from_game_files.py <game files> <icon folder>

   or, for the Krabby Patty,

       python3 tools/3ds/icon_from_game_files.py <game files> <icon folder> --image save

   The folder then holds `icon-48.png` (the icon), `icon-24.png` (the small icon the
   HOME Menu uses in some places) and `icon-full.png` (the picture as the game has it).
2. Build with it: add `-DTSSM_3DS_ICON=<icon folder>` when the build folder is first made,

       sh tools/3ds/build_port.sh <build dir> <prefix> -DTSSM_3DS_ICON=<icon folder>

   or, for a build folder that already exists,
   `cmake -DTSSM_3DS_ICON=<icon folder> <build dir>` and build again (on Windows, an MSYS
   path: `/c/...`). Both the `.3dsx` and the `.cia` get the icon; the build checks the
   pictures' sizes and says `3DS: icon ...`. It works together with `-DTSSM_3DS_BANNER`.
   The option also takes a single 48x48 PNG picture instead of the folder.
   `-DTSSM_3DS_ICON=` (empty) goes back to the usual icons; without the option nothing
   changes.

**Keep it to yourself.** The icon folder and any `.3dsx` or `.cia` built with it contain
the game's art from your copy: do not share or upload them, and keep the build folder
outside this repository's folder (or under its `build/` folder).

## Developer tools

None of these are needed to play or to build the game; they are for working on the port.

### Test settings (`test-env.txt`)

The console has no environment variables, so the test switches the PC build reads from
its environment (`src/SB/Core/pc/README.md`) are read on the 3DS from
`/3ds/tssm/test-env.txt`, one `NAME=VALUE` a line, for **one launch only**: the game
renames the file `test-env.last.txt` as soon as it has read it, so the next launch starts
as the player set it up, and `config.ini` is never changed by a test. For example:

    TSSM_BOOT=BB02
    TSSM_INTRO_MOVIES=off
    TSSM_EXIT_AFTER=1800

| Switch | What |
|---|---|
| `TSSM_BOOT=<level>`, `TSSM_INTRO_MOVIES=on/off` | start in a level, skip the logo movies (`TSSM_BOOT=` empty starts at the menu) |
| `TSSM_EXIT_AFTER=<frames>`, `TSSM_TEST_CLOSE=<frame>` | quit after that many frames; close at a frame as HOME's Close does |
| `TSSM_TEST_CHAIN=<level>,<level>,...[@frames]` (with `TSSM_BOOT` the first one and `TSSM_INPUT` set) | play each level for that many frames (450 by default, at least 120), skipping cutscenes, then go on to the next by a portal and quit after the last (up to 40 entries; `MNUS` is the title screen, reached by the game's own quit to it); each load and each stretch of play is logged with its time, frames a second and the C heap: in use, and "obtained", which with the chain on is the most malloc has held at any moment, loads included (the chain has it keep the top of its heap; `src/SB/Core/pc/iTestEvents.h`) |
| `TSSM_INPUT`, `TSSM_CAPTURE_FRAMES`, `TSSM_CAPTURE_DIR`, `TSSM_FIXED_STEP=30` | the PC's scripted input, frame captures (the `captures/` folder must exist) and a fixed time step, so frame N of a 3DS run and a PC run show the same moment |
| `TSSM_3DS_LOG_SERVER=on` | serve `last_run.log` on TCP port 28772 while the game runs |
| `TSSM_SND_METER=1` | a line a second with the level of each sound source |
| `TSSM_TEST_AUDIO_RESTART=f<frame>*<count>/<gap ms>@home~<ms>` (also `@sleep`, `@cancel`, `@stuck`) | stand-ins for an emulator, which has no sleep and no HOME: HOME, a sleep, HOME ended by the system's cancel of the DSP, or a stuck sound channel, `ms` long, `count` times from that frame (for example `f400*34/3000@home~1200`; `src/SB/Core/pc/iAudioSDLTest.h`) |
| `TSSM_C3D_STATS=1` | a line a second of renderer counts (draws, memory, VRAM) and a `frame times` line (CPU, GPU and waits); `TSSM_C3D_STATS=<n>` writes them every n seconds |
| `TSSM_C3D_STEREO=off/auto/always/force[:<depth>]`, `TSSM_C3D_STEREO_GUARD=on/off` | 3D for one run, over `[video] stereo`: `force` takes the slider as at its top, with the speed guard off unless `TSSM_C3D_STEREO_GUARD=on` |
| `TSSM_C3D_PIPE=off`, `TSSM_C3D_FAST=off`, `TSSM_C3D_REFRESH=off`, `TSSM_C3D_SKINTRIM=off`, `TSSM_C3D_EYESKIP=off`, `TSSM_C3D_SAVEVRAM=off`, `TSSM_AUDIO_CORE=1` | the speed work left out, for measuring: frame pipelining, the per-draw caches, changed vertices rewritten in place, the shorter skinning path, the right eye's skipped shadow pass, the 3D starting picture's copy in VRAM (*The renderer*, below); SDL's audio thread left on core 1 |
| `TSSM_C3D_FOG`, `_RTT`, `_SHADOW`, `_GLOW`, `_WARP`, `_COPY`, `_ORTHOZ`, `_HUDZ`, `_SELFTEST` (`on`/`off`) | one effect on or off for a run, over `[3ds] effects` |
| `TSSM_C3D_SKIN=gpu/cpu/bind/off`, `TSSM_C3D_LIGHT=off`, `TSSM_C3D_ENV=off` | skinning on the GPU (default) or the CPU; lighting and environment maps off, for measuring |
| `TSSM_C3D_AB=<frame>:<settings>,...` | switch those modes at given frames of one run (settings joined by `+`, for example `400:skin=cpu+fog=off`); each switch logs the stretch that ended (frames, fps, frame times) |
| `TSSM_C3D_BENCH=1` | a draw micro-benchmark at the 30th frame (`=2` adds its variants: what each part of a draw costs) |
| `TSSM_3DS_GUI=off`, `TSSM_3DS_COMBO_MS=<ms>`, `TSSM_3DS_GUI_EVERY=2` | the settings menu off for a run; the START/SELECT hold-back; build the menu every other frame |

### The speed test (`tssm-spike.3dsx`)

`-DTSSM_3DS_SPIKE=ON`, in a build directory of its own, builds `tssm-spike.3dsx` instead
of the game: the same game with nothing drawn (librw's NULL renderer), which measures the
console and then plays four levels by itself with a scripted controller, timing the
game's own work in every frame (`src/SB/Core/pc/iSpike.cpp`, `iD0Stats.h`). It answers
whether the New 3DS is fast enough for the game logic (the rule it applies: more than
about 25-30 ms a frame rules out 30 fps). It needs `/3ds/tssm/files/` with the levels it
plays (BB02, TR01, GG02, JK01 by default, plus the boot, font, menu and player files;
copying the whole game folder works), runs for about ten minutes, shows GO, BORDERLINE or
NO-GO on the top screen and writes `/3ds/tssm/spike-report.txt`, which it also sends to
whoever connects to TCP port 28772 while its last screen is up. `/3ds/tssm/spike.ini`
(optional) changes the run: `levels = BB02,TR01`, `seconds = 60`, `sdmb = 64`,
`volume = 50`, `movie = Story1.bik`. Timings in an emulator mean nothing.

### The allocation trace (`TSSM_3DS_ALLOCTRACE`)

`-DTSSM_3DS_ALLOCTRACE=ON`, in a build directory of its own, records every block the game
takes from the C heap (malloc, operator new and the rest, wrapped at link time) with the
code that asked for it and the level it was asked in, in a table in the linear heap, so
the C heap's own figures stay the game's. With `TSSM_TEST_CHAIN`, each level's start logs
the heap by level and the callers still holding blocks from earlier levels
(`tssm: alloctrace: ...`); `arm-none-eabi-addr2line -f -C -e tssm.elf <address>` names
them. A level's blocks should be gone once the next level is up: what stays is what a
level leaves behind. Each level's start also logs the most in use since the level before
(its load included) and a map of the heap: the gaps between blocks, the blocks at the top
and who holds the top half; when "obtained" is well over the most in use, the heap's room
has fallen apart into gaps. An allocation that fails logs the whole map before the abort
(`src/SB/Core/pc/3ds/i3DSAllocTrace.h`). Never a release build.

### Console probes (`TSSM_3DS_PROBE`)

A probe is a build of the game that tests one thing on a console by itself and logs it:
`-DTSSM_3DS_PROBE=<n>` at configure time (1-11 or 14-16; 0, the default, is the game). Only
`3ds/i3DS.cpp` differs, so the probes share one build directory. A probe sets its own
effect switches (neither `config.ini` nor `test-env.txt` changes them), boots BB02 with no
intro movies, plays by itself and quits at frame 1500, logs to
`/3ds/tssm/probe-<n>-<name>.log`, saves into `/3ds/tssm/probe-saves`, and names itself on
the bottom screen.

| n | Name | Tests |
|---|---|---|
| 1 | `rtt` | render to texture and the start-up self-test's read-back |
| 2 | `overlay` | the settings menu, opened at frame 300 and drawn every frame |
| 3 | `fog` | BB02's fog |
| 4 | `shadow` | BB02's shadows |
| 5 | `copy` | screen copies (the self-test's copy steps) |
| 6 | `glow` | the HDR glow (the police car's siren, frames 150-250) |
| 7 | `warp` | a heat warp at frame 1000 |
| 8 | `orthoz` | the HUD's models under a parallel camera |
| 9 | `exitloop` | quits and starts itself again up to 20 times, checking each time that the console freed the run before |
| 10 | `fps` | BB02, then GG02, with every effect on, each measured over 900 frames |
| 11 | `leakladder` | like 9, one more layer of the program per run (from bare libctru up to the full game), to find the first layer whose quit is not freed |
| 14 | `speed` | the speed survey: ten runs (BB02's busy and calm spots, GG02, TR01, JK01, BB01, the opening fly-through, the title screen, the pause menu) with every effect on, each frame's time split part by part |
| 15 | `speed` | probe 14's ten runs again, then three that turn each speed change (*The renderer*, below) off and on |
| 16 | `speed` | probe 15's runs, then three in 3D (BB02, GG02, BB01) that turn each part of the 3D work off and on |

Probes 9-11 and 14-16 restart themselves through Luma3DS's loader and keep their files in
a folder of their own under `/3ds/tssm/` (`exitloop/`, `fps-effects/`, `leakladder/`,
`speed14/`, `speed15/`, `speed16/`) with a summary log beside it (`exitloop.log`,
`fps-effects.log`, `leakladder.log`, `speed14.log` ...). Each run quits through the game's
normal quit, and the next run's first line says whether the console freed it. Probes 14-16
take about 25, 35 and 50 minutes; in an emulator, which cannot restart them, a file
`only-run.txt` in their folder holding a run's number runs that one alone.
`tools/3ds/leakcontrol` builds `probe-11-control.3dsx`, a small plain-libctru program
(nothing of the port's) that makes the same start-up check, for comparison:

    sh tools/3ds/leakcontrol/build.sh <output folder>

## How it works

### Three compiler traps

- **`int32_t` is `long`.** devkitARM's newlib types `int32_t` and `uint32_t` as `long`,
  unlike every other target. The game's `S32`/`U32` (`include/types.h`) and librw's
  `int32`/`uint32` (`tools/librw/3ds_int32.patch`) are spelled out as `int` on the 3DS, as
  on the GameCube, so they stay the same types as RenderWare's `RwInt32`.
- **Short enums.** devkitARM sizes an enum to its values unless told otherwise; the
  GameCube build's enums are int-sized. The port, the game and librw are compiled with
  `-fno-short-enums`. libctru, SDL and FFmpeg keep devkitPro's short enums, so the files
  that include their headers (`3ds/i3DS.cpp`, the c3d backend, `iFMVDecoderFFmpeg.cpp`,
  `iModAudio.cpp`) are compiled their way. `3ds/iLayout3DS.cpp` and `3ds/c3d/c3dlayout.h`
  check at compile time and at start-up that both sides lay out the shared structs the
  same; the movie decoder also checks FFmpeg's struct layout and skips movies, with a log
  line, if it disagrees.
- **Dead stores before a constructor.** GCC treats whatever an object's storage held
  before its constructor ran as dead and deletes the stores (`-flifetime-dse`). The game
  zeroes memory and then constructs an object into it, counting on the zeros
  (`zLoadingScreen::Init`); the 3DS build compiles C++ with `-fno-lifetime-dse`.

### The platform layer

| File | What |
|---|---|
| `src/SB/Core/pc/iHost3DS.cpp` | the iHost seam (paths, files, time, diagnostics) |
| `src/SB/Core/pc/3ds/i3DS.cpp` | start-up (RomFS, 804 MHz, 3dslink, the log server, the New 3DS check), the memory report, HOME and sleep, the exception handler, the error screen, the quit, and the probes |
| `src/SB/Core/pc/iWindow3DS.cpp` | the window seam: SDL's video opened and pumped, frame pacing |
| `src/SB/Core/pc/3ds/iLayout3DS.cpp` | the compile-time layout checks |
| `src/SB/Core/pc/3ds/i3DSUpdate.cpp` | the updater's platform side: which file, the checks of this copy and of the download (`TSSM_UPDATE`) |
| `src/SB/Core/pc/3ds/i3DSUpdateSys.cpp` | the updater's libctru side: TLS with mbedtls, the install through AM, this title's own ExeFS |
| `src/SB/Core/pc/3ds/i3DSPackage.cpp` | a .cia's TMD and a .3dsx's header, read (also on the PC: `tssm_update3dstest`) |
| `src/SB/Core/pc/3ds/i3DSUpdateTest.cpp` | test builds only (`TSSM_UPDATE_TEST_SOURCE`): a folder on the SD card in GitHub's place |
| `src/SB/Core/pc/3ds/c3d/` | `rw::c3d`, librw's render device on citro3d (below) |

- **Memory.** 32-bit pointers, as in the Windows x86 build. The New 3DS mode gives about
  83 MB of heap and 32 MB of linear (GPU) memory, so the pools are smaller than on the PC:
  the game arena 28 MB (+2 MB pad; `TSSM_ARENA_MB`), the sound cache 6 MB
  (`TSSM_SNDCACHE`; emptied at each scene's end, as the console's sound memory is), the
  main thread's stack 1 MB.
- **Files.** Paths are `sdmc:/3ds/tssm/...`. The SD card's rename does not replace a file
  atomically, so saves are replaced through a `.bak` (put back at the next start if the
  power went in between). libctru's SD layer has no read cache, so every file the game
  reads gets a 128 KB buffer.
- **Sockets never wait.** libctru's socket calls share one session with the system, so a
  call that waits there holds up every other thread's; every socket is non-blocking.
- **HOME and sleep.** SDL's 3DS video driver sends no background or foreground events, so
  an APT hook stops the game clock while the HOME Menu is open or the console sleeps. Back
  from the HOME Menu the audio devices restart; after a sleep they stay open, as libctru
  stops and starts the DSP itself, and the mixer's one-second check restarts them if the
  sound does not come back. Sleep, wake, the DSP's own sleep and wake and each step of an
  audio restart are logged and synced to the SD card as they happen. A frame with a return
  or an audio restart in it, and the few after it, move the game by one ordinary frame each at
  most (`src/SB/Core/pc/iReturnFrame.h`): at 0.1 s, zGameLoop's cap, the hand that brings the
  player back could move past the spot where it stops, and the game stayed dark for good.
- **Sound.** SDL's 3DS audio (ndsp) with the port's own mixer. SDL asks for its audio
  thread on core 1 with a 30% time limit; the game makes it on core 2 of a New 3DS
  instead, which is the game's alone (on core 1 if core 2 is refused; `TSSM_AUDIO_CORE=1`
  keeps SDL's choice). The log's first audio line names the mixer's core. The game holds
  ndsp itself from start-up to the quit, so an audio restart closes and opens SDL's device
  only, never the DSP (ndsp's start and stop wait for the DSP with no time limit). If the
  system cancels the DSP's wake after HOME, the next audio restart lets go of ndsp and
  takes it again, so the DSP starts afresh. SDL's driver is patched (`tools/3ds/sdl/`):
  its waits wake every 50 ms, its close is bounded, and it resets its channel after such
  a cancel. `TSSM_3DS_NDSP_HOLD=off` leaves ndsp to SDL alone. Without
  `sdmc:/3ds/dspfirm.cdc` at start-up ndsp cannot start, so SDL's silent driver keeps the
  movies' time instead, and the game asks the system whether it runs in an emulator
  (`svcGetSystemInfo` type 0x20000, parameter 0: Citra and Azahar answer with their ID,
  Luma3DS with 0) to pick the no-sound note's text; the log says which it found
  (`tssm: 3ds: sound: no firmware file, on a console`, or `..., in an emulator`).
- **The updater** (`TSSM_UPDATE`). The core (`src/SB/Core/pc/iUpdate.cpp`, the same on
  every platform) reads the latest release's JSON, picks `TSSM-Dehydrated-<version>-3DS.cia`
  for the installed title or `-3DS.3dsx` for a .3dsx, fetches SHA256SUMS, then
  SHA256SUMS.sig (the signature is checked before any checksum is trusted), then the file,
  follows GitHub's redirects only to its four hosts, and hashes the download back from the
  card before anything is installed. The TLS is **mbedtls** (devkitPro's 3ds-mbedtls
  2.28.8) over the SOC service, not the system's HTTP service: the 3DS's ssl module cannot
  finish a handshake with GitHub's servers (they offer ECDSA certificates from roots the
  module does not have). mbedtls trusts Mozilla's CA list (`dist/3ds/cacert.pem`, curl's
  extract, MPL 2.0; in the RomFS as `update/cacert.pem`), checks the host name and the
  dates, and speaks TLS 1.2; the ssl service gives it random numbers. Every socket is
  non-blocking, so Cancel, a stalled server, a sleep and the quit are noticed at once. A
  connection is up when a second `connect()` says so (0 or `EISCONN`) after `poll` counts
  the socket writable, or once more when the 20 seconds run out (`i3DSConnectState` in
  `3ds/i3DS.h`; the 3dslink connection does the same, in polls of 100 ms at most).
  `SO_ERROR` cannot tell on a console: libctru passes the SOC service's own number
  through, and it stays -26 (`EINPROGRESS`) after the connection is up (an emulator
  answers 0), which is why 0.9.2's updater failed every connect on a console. Only
  `poll`'s count is used, as libctru's `POLL*` bits are not the console's. For
  the installed title, the download must be a .cia of this very title, by its own TMD and
  by AM's reading of it, with room for it on the card; AM installs it (any failure cancels
  the install and leaves the installed title as it was), with HOME and sleep held, and
  **Restart now** sets libctru's chainloader to this title. For a .3dsx: the path the
  Homebrew Launcher gave, the download's header checked, the RomFS unmounted, the file
  renamed over it, the RomFS mounted again. `romfs:/update/art.txt` holds the SHA-256 of
  the .3dsx's SMDH and the .cia's icon and banner as the build packed them; the updater
  compares the running copy's own and replaces nothing when they differ.
- **Closing.** Every `exit()` goes through one quit path (`-Wl,--wrap=exit`) that stops,
  one logged step at a time, everything that runs beside the main thread (the audio
  thread and ndsp, the log server, citro3d after a wait for the GPU, SDL, the sockets, the
  RomFS) before libctru frees the heaps, and gives no system service anything of the
  game's it could keep after the game has gone (the DSP and GPU cache flushes are made by
  the game itself). The log's start says how much memory earlier programs left held;
  with two or more held it asks for a restart.

### The renderer (citro3d)

librw draws through a device per platform; the 3DS's is `rw::c3d` in
`src/SB/Core/pc/3ds/c3d` (`rwc3d.h` is the part the rest of the port sees).
`tools/librw/c3d_platform.patch` adds only the hooks librw calls.

| File | What |
|---|---|
| `c3ddevice.cpp` | librw's `Device`: the camera (the screen is mounted sideways, so the picture is turned in the projection), clears, the present, render states, Im2D, Im3D, lights |
| `c3dsubmit.cpp` | citro3d itself: the frame, the top screen's target, the frame ring, deferred frees, programs, uniforms, draws, texture storage, read-backs, screen copies |
| `c3draster.cpp` | textures: the Xbox textures decoded, packed and tiled; movie frames |
| `c3drtt.cpp` | render to texture (the shadows, the glow), and the start-up self-test |
| `c3dpipe.cpp`, `c3dskin.cpp` | the object pipelines (default, UV transform, MatFX, skin) and skinning |
| `c3dstereo.cpp` | stereoscopic 3D: the slider, the eye shift (`rw/stereomath.h`), the point the eyes meet at, the speed guard (the right eye itself is sent in `c3dsubmit.cpp`) |
| `c3doverlay.cpp` | the settings menu on the bottom screen (Dear ImGui) |
| `c3dab.cpp`, `c3dbench.cpp` | the measuring switches and the micro-benchmark (*Test settings*) |
| `shaders/` | the vertex shaders (picasso) |

- **Textures.** The PICA has no DXT and no palettes, so each texture is decoded on the CPU
  as it loads, packed as RGB565, RGBA5551 or RGBA4, and kept at half size (the font atlases
  keep their size). Movie frames are kept at half size too.
- **Skinning** is in the vertex shader: four bones a vertex from a palette of 20; a model
  that uses more bones is split as it loads. `TSSM_C3D_SKIN=cpu` skins on the CPU instead,
  with the same result.
- **Fog** is computed per vertex, as in the PC's OpenGL renderer, and applied by a texture
  ramp and one combiner stage. **Shadows**, the **glow** and the **heat warp** are the
  game's and the PC port's own passes, drawn through camera textures and GX screen copies.
- **The HUD's models** (the treasure chest, the N2O icon) sit at nearly one depth under a
  parallel camera; on the console's 24-bit floats their faces would all get the same
  depth, so they get their depth from a narrow window near the camera (`TSSM_C3D_HUDZ`).
- **Limits** worth knowing when changing it: a vertex shader must write all four parts of
  every output it declares (a partial write locks the GPU up on a console, though not in
  an emulator), and picasso fails silently above 8 programs in one binary (there are 7).
  A frame that is never presented (while a level change is pending) is split into pieces
  sent to the GPU before the 2 MB command buffer fills.
- **Stereoscopic 3D.** The right eye is not recorded a second time: at the present, once
  the left eye's picture has gone to its framebuffer, the frame's command lists are sent
  to the GPU again with the other eye's shift (one uniform the vertex shaders add in clip
  space), into the same colour and depth buffers. So the CPU pays little for it and no
  second set of buffers is needed (a 3D frame that does not clear its colour keeps a 375
  KB copy of its starting picture for the right eye, in VRAM when there is room), while
  the GPU's work about doubles; the right eye leaves out the shadow texture's pass, which
  both eyes share. Only the game's main camera in play is shifted; the HUD, text, menus,
  movies and camera textures are the same in both eyes. A frame that cannot be sent again
  (a hard split or a read-back inside it, or no room left to send it again) is shown as
  one picture, and the log counts them. On the Windows build (OpenGL), `TSSM_TEST_EYE=L`
  or `R` with `TSSM_C3D_STEREO=force:<depth>:<distance>` draws one eye with the same
  shift, as a reference picture (`tools/librw/gl3_testeye.patch` adds the hook).
- **Speed.** Frame pipelining: when the GPU is still drawing the frame before, the next
  one is recorded into a second command buffer and frame ring, and its GPU work is queued
  as soon as the frame before is done, so a frame takes about the longer of the CPU's and
  the GPU's time instead of nearly their sum. Per-draw caches skip lighting and
  render-state work that did not change, and a model whose vertices change (face morphs,
  particles) has them rewritten in place instead of being made again. The skinned models'
  vertex shader takes a shorter path (the other three bones are skipped where a vertex has
  one). The sound mixer's loops work on a stretch of samples at a time, with the same
  output bit for bit. *Test settings* above has the switches that leave each out. In the
  code's comments and the logs, L2, L3 and L4 name three of these steps (flushing only
  what a frame wrote for the GPU, off by default and switched on only for measuring; the
  per-draw caches; frame pipelining), and speed2 and speed3 are the two rounds of this
  work that probes 15 and 16 measure (speed3: the right eye's shadow pass left out, the
  shorter skinning path, the starting picture's copy in VRAM).
- **Not drawn on the 3DS:** the PC's extras (MSAA, per-pixel lighting, shadow maps, toon
  shading, outlines, the Xbox glow and distortion, the Xbox water and light beams), point
  and spot lights, and Im3D's lighting. Each is named once in the log.

## Known gaps

- **PlayStation 2 files** are read on the 3DS since the 0.9.7 refusal was taken out. They are
  checked in Azahar only: the title, the save screens, the menu, fourteen levels and two runs
  of eight loads (*PlayStation 2 disc files*, above); no console has played them yet, and
  the sound was decoded but not heard (the emulator had no DSP firmware).
- **0.9.9** brings the 0.9.9 work of the other ports that fits the 3DS, each a setting that is
  off by default: the rings and challenge options, replaying finished tasks, the time trial
  ghost, the bash's momentum, SpongeBob's bash in midair, Patrick's smash cancel, *Skip all
  movies*, the player options, the new port cheats, the Codes tab with its code engine (64
  codes and 1,024 lines here), the Developer tab and the draw distance (*Original* and *1.5x*
  here); also the settings file's room for every setting (384 entries; past 128 the newer
  settings sprang back), the white and black buttons named as the console names them (L
  and R here), and two of the 3DS's own:
  *Two-Screen Comfort* (above) and the HOME Menu banner's sound choice. Not on the 3DS: co-op
  (online and local; the build has no Co-op tab), Vulkan, the PS2
  sea and the rest of the Xbox extras (the 3DS keeps the GameCube look). The ghost's drawing
  has not been looked at on the 3DS yet.
- **0.9.8** brings the 0.9.8 settings of the other ports (the race timer in 60ths, D-pad
  movement off, the boss cameras, the Manliness Point cap and sound, full sliding and driving
  health, Patrick's midair spin, the springboard bounce), the HOME Menu banner maker, the
  3D rows on the Enhancements tab, and the hashes of the standard icon (the sponge and
  sea star), so a release build updates itself again. A test copy of the banner maker was
  played on a New 3DS (making a banner, the restart, a long name, putting the standard
  look back). 0.9.7 cannot update itself to it: install 0.9.8 by hand once.
- **0.9.7** adds the GameCube files (with Mindy's shell drawn right and the converted
  level packages dropped when a level is left), the start-up update check's fix, the
  *Startup* options (skip the copyright screen and logo movies), *HUD when paused*, the
  *Update available* line, the Mods tab's *Disable all*, a square, sharp ZL/ZR prompt and
  a quit that no longer opens the port's threads to log them. It is checked in Azahar,
  and a test copy (without the About tab's file notes) was played on a New 3DS before
  release. The quit's change has had no console test of its own.
- **0.9.6** is 0.9.5 with the *HUD position* row in the settings menu. It is checked in
  Azahar.
- **0.9.5 has not been played on a console yet.** It brings the Windows 0.9.5 work that
  fits the 3DS: the loading screen (the life preserver, drawn between pieces of each load
  as on the PC; its frames have not been seen on a 3DS or captured in an emulator yet),
  the Cheats tab, and the import of Xbox, PlayStation 2 and PlayStation 3 saves. It is
  checked in Azahar: the title, BB02, the settings menu's six tabs, the updater of the
  .3dsx and of the installed .cia, and the .cia's title version 0.9.5 (149). Memory is no
  worse than 0.9.4's: the program is 124 KB smaller, so the heap is that much larger, and
  what the game takes at the title and in BB02 is the same. The shadow fix (shadows close
  together no longer break up or turn dotted up close) has run on a console.
- **0.9.4 has not been played on a console yet.** It brings the Windows 0.9.3 and 0.9.4
  work (*The GameCube look*, *Save screen text*, mod levels without a `.HOP`, the menu's
  shared tabs) and the updater's connect fix. It is checked on the PC and in Azahar: the
  title, three levels from the Xbox files, the settings menu's five tabs, the save
  screens' text, a level whose own `.HOP` is missing (the log names the file and the game
  stops at the error box) and a mod level that is one `.HIP` with no `.HOP` (it loads and
  plays); the installed `.cia` starts as the title and says 0.9.4. The program is 240 KB
  larger than 0.9.2's (the GameCube files' conversion, the extras' decisions and the PC's
  mouse code, which do nothing here), so the heap is that much smaller; what the game
  takes in a level is the same to within 8 KB. The water in Dennis Strikes Back has not
  been looked at on the 3DS.
- **The frame-rate cap is the 3DS's own.** With the cap at 60 (Settings), the levels the
  GameCube holds at 30 fps are not held there, as in 0.9.2.
- **Enemy clouds** (0.9.10, Settings > Display under the frame-rate cap, `[gameplay]
  enemy_clouds`). At 30 the original game's Fogger breath and Slammer dust go further than
  at 60. **Same size** (the default) keeps their size at 60; **Original** is 0.9.9's;
  **GameCube sizes** is Same size except in the six levels the GameCube runs at 30, which get
  the GameCube's own, bigger clouds although the 3DS does not hold them (`docs/PACING.md`).
- **GameCube disc files** (offered since 0.9.7). Each package is converted as it is
  opened, so loads take longer than with the Xbox files, and a level takes more memory
  (BB02 about 60 MB of the 84 MB heap, 46 MB with the Xbox files). The converted level
  packages are dropped when a level is left; the start-up, menu and player packages are
  kept, so they are not converted again. In 0.9.8 and before, a cutscene's file was never closed
  (the console's game leaves it open: there the handle holds nothing), and with it stayed
  its converted package: each boss level's intro kept about 12 MB of the heap until the
  game quit, so a run of eight levels (B101 among them) ran out of memory loading JK01
  after BB03. Now it is closed with the cutscene. Long sessions still ran short: a boss
  package's conversion asks for its cutscene in one piece (B101's is 6 MB, B402's 7), and
  by then the heap's free room had come apart into gaps. Each converted asset was copied
  once more into the package's list, leaving a gap its size behind the copy, and the sound
  cache's decoded effects (up to 6 MB) stayed from scene to scene, scattered among the next
  loads' blocks. What was in use stayed under 64 MB, but what malloc had taken rose with
  each boss visit until one did not fit (in Azahar, B101's third visit in 17 loads). Now
  the converted assets are moved into the list, not copied, and a scene's decoded sounds go
  at its end with its sound tables, as the console's go from its sound memory (one played
  again is decoded again). In Azahar (78 MB of heap; a console has about 84), counting the
  most malloc holds at any moment, loads included: 40 loads with 18 boss levels and the
  title three times hold at most 62 MB with the GameCube files (they ran out at the 17th
  before), 50 MB with the Xbox files and 52 MB with the PS2 files; with the GameCube files
  a new game with its save screens, movie and 11 loads holds 66 MB (it stalled at the 11th
  before), 11 lost chances in boss levels 66 MB, and the final boss six times in 12 loads
  65 MB (at least 75 before). A boss's cutscene can still raise that once by about its own
  size where no gap fits it (B402's third visit), and it stays there after. The cost is
  time on a level's second visit, which now decodes its sounds again as the first did: in
  Azahar (the same 40 loads, three runs each), B101 and B301 visited again play frames 60
  to 300 (about their first 10 seconds) at 23 fps, as on their first visit, where with the
  sounds kept they played at 26 and 29; the slow part is the update (sounds decoded as they
  are first played) and it ends 5 to 25 seconds in, when the level's sounds have all played
  once. Their load and first 150 frames take about 1.3 (B101) and 3.5 seconds (B301)
  longer; the drawing is the same. Kept, the sounds took 70 to 72 MB of the heap at the
  most instead of 61 to 62. Not yet measured on a console. Until 0.9.7 the font was drawn too widely spaced
  with them: the game measures each letter by reading the font's texture back
  (`xFont.cpp`), and librw's GameCube reader turns the disc's paletted fonts into 32-bit
  pixels, which the 3DS halves. Now the three font atlases are kept whole with a copy to
  read back (`iAssetHooks.cpp`, `rw::c3d::keepTexturesWhole`).
- **PlayStation 2 disc files.** They have the Xbox files' layout with the PS2's textures,
  world meshes and sound. Each texture is decoded from its palette and swizzle as it loads
  and kept at half size (the file's own second level when it has one), all but the three
  font atlases, which stay whole (`rw::c3d::convertPs2Raster`). The Xbox files keep every
  paletted texture whole, the HUD and menu art among them; with the PS2 files those are
  halved too, and side by side in Azahar the HUD, the pause menu and the dialogue boxes look
  the same with both (BB01). The textures the disc leaves
  unnamed get their names as each package opens. The sound is the PS2's ADPCM, decoded as
  it plays (music, speech) or into the sound cache (effects), and mixed the PS2's way.
  Measured in Azahar (a .3dsx, 78 MB of heap there; a console has about 84): with them a
  level holds 6 to 8 MB more of the heap than with the Xbox files and 3 to 7 MB less than
  with the GameCube files (BB03 48 MB, Xbox 41, GameCube 56; JK01 49, 41, 55), at most 59
  MB in a run of eight levels; loads take about a third to a half longer than with the Xbox
  files and less than with the GameCube files (BB02 15.4 s, 11.5, 20.1); the frame rate is
  the Xbox files' (27 to 30 fps, B301 and B101 23 to 25 with all three); the textures take
  less VRAM (BB02 2.3 MB, Xbox 3.1). The PS2 disc has no GameCube sea for Dennis Strikes
  Back: the GameCube water draws its sea as the PS2 files' own flat surface, lavender
  grey, as the PC does with these files and any water but `ps2`. The banner maker reads
  them too (*HOME Menu banner*, *The PlayStation 2 files in the banner maker*); the icon
  stays the standard one.
- **Played on a console mostly in scripted runs.** On a New 3DS XL the console probes
  14-16 (*Developer tools*) have played BB01, BB02, GG02, TR01 and JK01, the opening
  fly-through, the title screen and the pause menu with every effect on: 27 to 30 fps in 2D
  (the fly-through about 25). With 3D forced on at depth 50, BB02's busy street keeps about
  29 fps, GG02 about 21 and BB01 about 23; with the speed guard (Auto, in its earlier and
  quicker form), every place measured stayed at 27 to 30 fps, the guard playing stretches
  in 2D (most of the time in GG02 and BB01). Playing by hand, the settings menu, the crash
  handler and the error screen are still to be checked on a console.
- **The quit.** Earlier builds' quits could leave the game's process held by the system
  until the console restarted, and after three or four in one power-on the console could
  stop with a kernel panic at the next start. Since the quit was reworked (*The platform
  layer*, Closing), the probes 14-16 have made 39 launches on a console, each run quitting
  and starting the next, and none started with a program held. The game still reports
  held programs at start and asks for a restart when there are two or more.
- **The updater** (since 0.9.2; 0.9.2's cannot connect on a console, *Coming from 0.9.2*).
  0.9.4's connect fix has run on a New 3DS in two test copies: a .3dsx found the release on
  GitHub, downloaded its .3dsx and replaced itself with the right checksum, and a .cia
  installed as the game's title downloaded the release's .cia, which the system's
  installer put over the running game; its next start was the new version. **Restart
  now** has not run on a console yet. It is also checked on the PC (`tssm_updatetest`,
  `tssm_update3dstest`, against saved copies of the real releases) and in Azahar: a .3dsx
  found the release on GitHub, downloaded its .3dsx through GitHub's redirects with every
  certificate check on and put it in place with the right checksum; a cancel left the
  file as it was; a test .cia (its own title ID) installed a newer copy of itself through
  AM; a wrong checksum and a remade .cia with another banner were refused. The restart
  through the HOME Menu, the dates against the console's clock, and a sleep or HOME during
  a download wait for a console. Each step writes a `tssm: update:` line to
  `last_run.log`. mbedtls is devkitPro's 2.28.8, the last package of a branch Mbed TLS no
  longer fixes.
- **The animated banner** (made from your own game files, above) has not been tried on a
  console in its default form; `banner_flat.bnr` is the fallback.
- **The icon made from your own game files** has been checked in the built `.3dsx` and
  `.cia` only, not yet on a console's HOME Menu or Homebrew Launcher.
- **Input:** the real Circle Pad's and C-Stick's reach and dead zone have been checked only
  in the emulator and the input test.
- **Time zone and file times:** the clock is taken as local time (unchecked), and an
  imported memory-card save keeps today's date (libctru has no `utimes`).
- **This branch started from an early copy of the Switch port** and still carries that
  copy (`docs/SWITCH.md`, `src/SB/Core/pc/switch`, `tools/switch`). For the Switch, use
  the `switch` branch.
- **Licences when you share a build:** the RomFS carries libctru's and citro3d's licences
  (`dist/3ds/licenses`, with citro3d's copyright line; libctru names no holder), with the
  updater also mbedtls's (Apache 2.0) and the CA list's (MPL 2.0), and
  `libctru.txt` names newlib's and the GCC runtime's. newlib's notices are not in the
  RomFS: pass them on beside the files. FFmpeg is linked into the program statically; the
  LGPL allows that because anyone can rebuild the program from this source with a changed
  FFmpeg, so share the source of the FFmpeg you built with beside the files too. The
  releases do both (THIRD-PARTY-NOTICES.txt and FFmpeg's source tarball).
