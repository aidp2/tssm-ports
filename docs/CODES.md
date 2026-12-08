# Codes: the Codes tab, the list of known codes and codes.ini

The overlay's **Codes** tab (after Cheats) brings the GameCube game's Gecko and Action Replay codes to
the port: the list of every known code, and the player's own codes. It works in the launcher too.

<!-- The Codes tab's sections (the list, My codes, codes.ini, the request file). The code engine's
     own sections (what it runs, address translation, timing, Dolphin differences) are under
     "The code engine" below. -->

## The master switch

**Use codes** (`[codes] enabled` in `config.ini`) is off by default. Off, no code file is read,
no code runs and the code engine is handed nothing: the game is exactly as without codes. The
settings the list points to stay in their own tabs either way.

`[codes] file` (default `codes.ini`) names the codes file. A name alone is beside `config.ini`; a
full path is used as it is.

## The list of known codes

All 158 codes the Heavy Iron Modding wiki ("AR & Gecko Codes/TSSM NTSC": 74 Action Replay, 25
Gecko) and Proboscis-2's Better Movie Engine V1.3 mod kit (59) have for the US GameCube game
(GGVE78). Each row has the code's id (WA = wiki Action Replay, WG = wiki Gecko, KM / KE / KW / KC =
the kit's main, emulator, widescreen and console files), its name, a short label for small screens,
what it does, where it came from and where it lives in the port. A filter box searches ids, names,
descriptions and places.

Rows are grouped by **route**, where the code's port version lives. Every id has exactly one:

| Heading | Route | Rows | What the tick does |
|---|---|---|---|
| In the port's settings | `setting` | 48 | turns on the setting the port already has (the same key its own tab changes); for WA-25/26 the game's own cheats, for WA-45 to 51 the Extras screen's items (while a level is running). A setting that is not on/off (the springboard boost, the Fogger size) is named, with no tick. |
| Made into port settings | `planned-setting` | 42 | turns on the hand-made 0.9.9 setting (most are the port cheats); a row whose setting is not in this build yet is greyed "planned for 0.9.9, not in this build yet" |
| Built-in codes | `engine`, `engine+` | 6 | adds the code to My codes and turns it on; the code engine runs it. WA-53, 63 and 64 are the list's own corrected versions with a value field. Greyed with the engine's reason while it cannot run them. |
| Planned | `planned` | 50 | none: "coming in 1.0.0" or "later", and why |
| Not needed in the port | `not-needed` | 3 | none: why |
| The kit's two-player patches | `co-op` | 9 | none: the port's co-op covers two players |

One route per id: a code the port has as a setting is ticked through that setting and never also
runs as a code, so nothing is in the game twice.

A tick that changes your save (the upgrades, the points, the points cap, the chest counts) asks a
second time before it turns on. The game's own cheats that are for good ("All moves, upgraded", "All health
upgrades") ask the same way, as in the Cheats tab.

Every button a row names follows the player's chosen button pictures (the Controls tab), as in the
Cheats tab: the GameCube's A, B, X, Y, L, R and Z are written as the game's buttons. A name kept in
`codes.ini` or a request file (a known code pasted without a name, a built-in code's tick) uses the
GameCube's own button names instead ("Super Jump (L+A)"), as the file is shared with Dolphin.

Unticking a row puts back what the player had before the tick (kept in `[TSSM_Codes]` as `earlier`
lines, so it lasts across a restart); with nothing kept, the row's own "off" value or the setting's
default. A setting that takes effect at the next start (the picture shape, the start-up movies) shows
"restart" beside its row, as in its own tab.

In co-op, a guest's list ticks, built-in codes and My codes are greyed: the host's settings and
cheats are in force (their own tabs show them), and the guest's codes are not run until the
session ends, so the two games stay alike.

### Corrected versions

The list runs its own version of three codes (the code as published is still recognised):

- **WA-53, chests per level:** one 8-bit write of the count per level, instead of a 32-bit write
  that also rewrites the three letters after it.
- **WA-63, enemy health:** one 8-bit write of the health per enemy, instead of a 32-bit write that
  also clears the first value after the health of 22 of the 32 enemies.
- **WA-64, attack damage:** 8-bit writes, with the Star Spin's address corrected (the wiki has
  `0436ADDB` for `04361DDB`).

Each has one value field for all its lines (health of every enemy and boss phase, damage of every
move, chests in each level). Per-enemy and per-move values come with the hand-made sliders in
1.0.0.

## My codes

The player's own codes, kept in `codes.ini`. Each shows:

- its tick, name and format (Gecko or Action Replay), and the mod it came with, if any;
- its status: **Runs**, **Runs after a restart**, **Partly in the port: does not run** or **Does not
  run**, with the first reason; for a known code, which list row it is (or is close to, with the
  lines that differ);
- **What each line does**: the engine's report per line (runs, runs with a side effect, needs a port
  patch, not needed, unknown, not a code line);
- a value field when the code has X digits (`000000XX`): every run of X gets the value, in hex, as
  wide as the run;
- **Changes your save** where it does; turning such a code on asks a second time;
- **Remove** (asks again), and **Save a request file** for a code that does not run.

**Add a code** takes one code (`04xxxxxx yyyyyyyy` lines; comments after a line are ignored) or a
block of a Dolphin game settings file with `[Gecko]` or `[ActionReplay]` sections and `$names`.
The format is the section's, else the one chosen, else detected from line types only one format has
(Gecko `C0`, `C2`, `C6`, `CC`, `E0`, `E2`, `F0`-`F6`, `46`, `48`, `4E`; Action Replay's lead bytes
that are no Gecko type, such as `0A`, `52`, `89`, and its `00000000 40000000`). A code that fits both
asks which. Encrypted Action Replay codes (`XXXX-XXXX-XXXXX`) are refused: Dolphin can show them
decrypted. Added codes start off.

**A known code that is a port setting** (the `setting` and `planned-setting` routes) turns that
setting on instead of running as a code, with a value where it has one (WA-42's nitro count goes
into the nitro limit, kept inside 1 to 99). In My codes (from a file or an import) such a code's
tick is its setting's, and it never runs as a code. One whose setting is not in this build yet
does not run.

**Import from Dolphin** (Windows, Linux, macOS) reads a Dolphin `GGVE78.ini` (its `GameSettings`
folder) and adds its codes, all off. A code already in My codes is skipped; a name already used
gets " (2)".

The engine is handed every code that is on, its mod on, its X digits filled, and is not a setting
row, at start-up and after every change (`iGeckoSetActive`). With the switch off it is not called
at start-up at all, and turning the switch off hands it nothing. A co-op guest hands it nothing
while joined, and its codes again when the session ends.

## codes.ini

Dolphin's game settings format, so a file moves between Dolphin and the port:

```
[ActionReplay]
$Poppers Don't Evade You
043626B3 05000000
04362713 06000000
04362773 08000000
[ActionReplay_Enabled]
$Poppers Don't Evade You
[Gecko]
$My own code [me]
*A note, as Dolphin writes them.
...
[Gecko_Enabled]
$My own code
[TSSM_Codes]
value 3 A $Level Chest Count Modifier
xline 1 A 0036DBF3 000000XX $Level Chest Count Modifier
mod off A "somemod" $A mod's code
modvalue 5 A "somemod" $A mod's value code
earlier game.patrick_flop_button=r
```

- `$` starts a code, `*` lines are its notes, `[Gecko_Enabled]` / `[ActionReplay_Enabled]` list the
  ticked ones and `[Gecko_Disabled]` / `[ActionReplay_Disabled]` the ones turned off, which win. A
  Gecko name ends at its first `[` (the rest is the author), trimmed: `$Moon Jump [L+A] [Ralf]` is
  ticked by `$Moon Jump`, as Dolphin does (from Dolphin's behaviour as remembered: to be checked
  against Dolphin before release).
- A tick for a code the file does not have (Dolphin's own list of the game's codes has them) is
  kept, until a code of that name is in the file: then that code's own tick decides, so a code
  added or imported off stays off. A `_Disabled` line is kept, except for a code that is on.
- A code with X digits (a value the player chooses) is written to `[Gecko]` / `[ActionReplay]` with
  its value filled in (0 while it has none), so Dolphin reads it; its X lines are kept in
  `[TSSM_Codes]` (`xline`). It is ticked in `_Enabled` only once it has a value. A filled line
  changed in Dolphin stays as it was changed.
- The port writes only these sections and `[TSSM_Codes]`, its own: each code's value and X lines,
  the player's choices about mods' codes (on or off, and a value), and what a setting was before a
  list tick changed it. Every other section and line (Dolphin's `[Core]`, `[OnFrame]`, comments) is
  kept as it was, in place.
- A UTF-8 mark at the start of the file (Notepad can save one) is skipped, as Dolphin does.
- The file is written through a `.new` file and a rename.
- **Limits:** 512 codes and 8,192 code lines (64 and 1,024 on the 3DS). A paste or an import past
  them is refused. A file past them is read up to them, said so in the tab, and never written back,
  so nothing in it is lost.
- **A broken file never stops the game:** what can be read is used; lines that are not codes stay
  in their code and the engine reports them; problems are listed in the tab and in the log.

### Mods' codes

A mod can bring codes: its `mod.ini` names a file inside its folder,

```
[codes]
file = codes.ini
```

in the same format. Its codes show in My codes under the mod's name, ticked as its own
`_Enabled` lines say, greyed and not run while the mod is off. When the player changes one, the
choice is kept in their `codes.ini` (`[TSSM_Codes]`, `mod on|off`, and `modvalue` for a value) and
wins from then on. A mod's
codes cannot be removed (switch the mod off), and a file outside the mod's folder is refused. A mod
code that is a setting row shows its setting, which the player turns on: mods do not change
settings.

## The request file

For a code that does not run, **Save a request file** writes
`requests/code-request-<8 hex>.txt` in the user folder (`%APPDATA%\tssm`, `~/.local/share/tssm`,
`~/Library/Application Support/TSSM Dehydrated`; under RecompLauncher, the game's data folder
there, `docs/RECOMPLAUNCHER.md`; the hex is from the code's text, so the same code gives the same
file). To ask for the code, attach the file to a new issue at
https://github.com/aidp2/tssm-ports/issues. The game never sends anything.

```
TSSM Dehydrated code request
Port version: 0.9.9 (build 3f2a9c01de), platform: Windows x64
Code name: Patrick Lasso Tongue Length Modifier
Format: Action Replay
--- code ---
04141A7C C0228AA4
044B2EE4 3F000000
--- what each line touches ---
1  needs a port patch: PlayerBoundUpdate+0x18 (zEntPlayer.cpp:12173) ...
2  unknown: ...
--- known code ---
Matches WA-07 (Patrick Lasso Tongue Length Modifier). Route: Planned, Enhancements > Gameplay changes.
--- note from the player ---
(an optional note typed in the tab)
```

It holds the port's version, build and platform, the code and the engine's report, and the
player's note. Never a path, a user name, `config.ini`, a save or the player's other codes.

## 3DS, Switch, Android

- The list shows the short labels (18 characters at most), as the other tabs do.
- The 3DS has no code box: codes go in `codes.ini` on the SD card, and show in My codes to turn on
  and off. The Switch and Android have the code box (paste where the system allows it). A hex
  keypad for values is not there yet; the value field takes numbers.
- Import from Dolphin is for the PC.

## For developers

| File | What |
|---|---|
| `src/SB/Core/pc/iCodes.h`, `iCodes.cpp` | the list, the recogniser, `codes.ini` reading and writing, value filling, the format guess, the request file's text; no game, GUI or files (`tests/codestest.cpp` links it alone) |
| `src/SB/Core/pc/iCodesState.h`, `iCodesState.cpp` | the running state: the switch, My codes, mods' codes, the engine fed (`iGeckoSetActive`), the request file written; `iCodesStartup` from `iSystemInit` after the mods are found |
| `src/SB/Core/pc/gui/iGuiCodes.cpp` | the tab |
| `src/SB/Core/pc/gecko/list.inc` | the list, generated: do not edit |
| `tools/gecko/list.py` | writes `list.inc` from the three files below, after its checks (every id once with one route, every setting a row ticks in `iConfigTable.cpp` with a value it admits, every game cheat in `iCheats.cpp`, short labels within 18 characters, value rows with X digits); `--check` fails when `list.inc` is stale (ctest `tssm_codelist`) |
| `tools/gecko/list-rows.csv` | the 158 rows as researched: id, name, source, short label, description, release, route, twins, save |
| `tools/gecko/list-codes.txt` | each row's code text (X = a value digit) and the three corrected versions |
| `tools/gecko/list-map.ini` | the hand-kept mapping: each row's settings, game cheats, place in the overlay, value, overrides and reasons |
| `src/SB/Core/pc/iCodesEngineStub.cpp` | the code engine's stand-in while the engine is not in the build (CMake `TSSM_GECKO_STUB`, on by default only while no `iGecko*.cpp` is in `src/SB/Core/pc`, and left out beside them): every code "does not run" with the line "the code engine is not in this build yet", nothing runs |

`iGecko.h` is the contract with the engine. The tab calls `iGeckoCheck` (per code, when added,
changed, and at start-up) and `iGeckoSetActive`; it never calls the engine's ticks.

Tests: `tssm_codestest` (the list, the recogniser, `codes.ini`, limits, the request file, the
running state over a scratch `config.ini`, `codes.ini` and mods, a co-op guest, the stand-in while
it is in the tree), `tssm_codelist`,
and `tssm_tweaktest` for the two `[codes]` settings.

To change the list: edit `list-map.ini` (or the CSV), run `python tools/gecko/list.py`, and check
`list.inc` in.

## The code engine

The engine accepts one Gecko or decrypted Action Replay code at a time for
checking. A Dolphin INI section header supplies the format. Choose the format
when the same words can mean different things. Replace value placeholders
before enabling a code.

The port translates retail GameCube addresses to fields in named game objects.
It models those fields in GameCube byte order, even with Xbox assets or on a
64-bit build. An unaligned Action Replay write can affect adjacent fields. The
line report names the fields it touches and shows the bit patterns that change.
Assembly inserts, executable addresses, unregistered objects, and raw heap
addresses are refused. A refused line prevents the rest of its code from
running, with one exception. The two redundant instruction lines in the
recognised flythrough skip sequence are treated as unnecessary.

The port runs active codes at 59.94 Hz during menus and gameplay, after the
port's cheats and settings, so a code wins a field they share. A slow frame runs
every tick it owes; a frame longer than a quarter second (a hitch) runs at most
four. It also runs the active list once after reading SB04.INI, with an empty
controller image. The loading, FMV, and save screens have no Gecko tick.
Controller conditions use the port's current input translated into the GameCube
button word; the sticks are scaled to a GameCube pad's range after the SDK's
clamp (up to 72 on the main stick, 59 on the C stick, up positive). Codes can
use the top 4 KiB of retail MEM1 as private scratch, shared between active
codes. A code keeps its scratch bytes and its tick timing while its text is
unchanged, so turning other codes on or off does not reset it.

At most 512 codes and 8192 lines run at once (64 and 1024 on the 3DS), counting
codes that pass their check. The codes that fit run in list order; the rest are
skipped and the log says how many.

Turning codes off restores the original contents of modified tables. It also
restores these globals, which the game sets only at start-up:
`MAX_NITROS`, `sFullScreenGlareEnabled`, `gSkipTimeFlythrough` and
`globals.player.g.FriendlySelectMode`. `globals.player.g.CheatAlwaysPortal` and
`globals.player.g.CheatFlyToggle` are restored only while they still hold the
value the code left, because port cheats and developer extras set them too: a
cheat that changed one since keeps its value. Turning one code off restores a
field only when no code still on changed it. The game keeps live changes such
as points, upgrades, health, and timers. Fields copied when a level starts take
effect from the next load. A code that changes a serialized field is identified
by the checker. Saves use the same layout.

The release set includes pickup scaling, Popper avoidance, chest counts, enemy
health, and player attack damage. The list's enemy-health version writes only
the health byte. The list's attack-damage version uses the Star Spin entry in
the damage table. The pickup-scale and chest-table end markers are protected.

Gecko direct halfword and word writes use aligned targets in this engine.
The 16-bit conditionals (`28`-`2E`) compare the masked value with the code's
unmasked value, and `E0` leaves a register whose half is zero unchanged, as in
Dolphin's `codehandler.s`. Its other conditional details are the handler's too:

- The 32-bit conditionals (`20`-`26`, `30`-`36`) read the word at the address
  rounded down to a multiple of 4, the 16-bit ones at a multiple of 2.
- A line that addresses through `ba` uses only `ba`'s top seven bits
  (`ba & FE000000`): writes, byte runs, serial writes, conditionals, and the `Y`
  flag of the `40`-`4E` lines, `48` and `4A` included (they add that, not `po`).
  So after `42000000 80400000`, `044AF834` writes to `804AF834`, not `808AF834`. The `T` flag
  adds the whole register being set, and `44`/`4C` store the whole register.
- `44` and `4C` store at the kept `ba` plus the address whether or not `Y` is
  set: the handler's store (`codehandler.s` lines 456-459, `stwx r6/r16,r12,r4`)
  never tests `Y`. So after `42000000 80400000`, `44000000 004AF834` stores
  `80400000` at `804AF834`, as `44010000 004AF834` does.
- `E2T000VV` ends `VV` ifs (the low five bits), then with `T` = 1 inverts the if
  that is now innermost, unless the one around it is skipping. So the usual else
  is `E2100000`; `E2100001` ends the innermost if and then inverts the level
  outside it (with one if open, everything after it is skipped until an `E0` or
  another `E2`). The line report notes an `E2` that ends or inverts ifs its own
  code did not open.
- The active Gecko codes are one list, as Dolphin installs them: each run (each
  59.94 Hz tick) starts with `ba` and `po` at `80000000` and nothing skipped, and
  a code starts with the registers and the open ifs the code before it left.
  End a code with `E0000000 80008000` to start the next one clean. `F0000000`
  ends the whole Gecko list for that run, even inside an if that is skipping,
  so while it is reached the Gecko codes after it do not run.
  Each code is still checked on its own when it is turned on. Action Replay
  codes have no registers and are unaffected, `F0` included. Where the engine
  cannot do what Dolphin does:
  - A code refused when it is turned on is left out of the list, so it does not
    change the registers for the codes after it (in Dolphin it would).
  - A code refused partway while it runs (a line it cannot do with the
    registers it was given) stops there and its writes are dropped; the next
    code then starts clean, as at the start of a run (Dolphin would have run
    the rest of it).

Assembly lines (`C0`, `C2`, `F2`, `F4`, `F6`) are
refused together with their instruction or search lines. The supported Gecko set
covers direct writes and fills, byte runs, serial writes, memory conditionals,
basic base/pointer operations, and terminators. Encrypted Action Replay,
register operations, PowerPC hooks, and general heap traversal are outside
this release.
