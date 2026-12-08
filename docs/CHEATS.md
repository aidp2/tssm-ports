# Cheats

The overlay (F1, or Back+Start) and the launcher have a **Cheats** tab. It has two halves:

- **The game's own cheats.** Everything the original game has: its nine button codes and the
  costumes and functions of its Extras screen. A switch or button in the tab does what entering the
  code (or selecting the icon) does, through the game's own code. Nothing about them is stored by
  the port: they are saved, reset and forgotten exactly as on the console.
- **Port cheats.** A few that this port adds. Each is off by default, lives in `config.ini`'s
  `[cheats]` section and is never part of a save.

With every port cheat off and no code entered, the game plays exactly as it does without the tab.

## The game's own cheats

### Button codes

On the console: pause, hold L and R (LT and RT on an Xbox controller; R and E on the keyboard by
default), and press eight buttons, each X or Y (F or Q on the keyboard by default), within two
seconds of each other. A wrong button or a pause of two seconds starts over.
That still works in the port, unchanged (`zGameCheatsUpdate`, `zGameExtras.cpp`). The tab's
switches and **Enter** buttons do the same thing without the buttons. The four codes that are saved
with the game and cannot be undone (all health upgrades, all moves, all moves upgraded, all tasks)
show that in yellow and take two presses: the first turns the button into **Enter for good?**, the
second enters the code, and a click or press anywhere else takes the question back.

They work **while a level is running** (in the original: on the pause screen of a level). At the
title screen, and in the launcher, the tab lists them greyed.

| Code | Name in the tab | What it does | How long it lasts | Bit |
|---|---|---|---|---|
| X X Y Y X Y Y X | Double Manliness Points | every Manliness Point picked up counts twice | until you quit the game; entering it a second time clears its bit but not the doubling (the original does the same) | 0x40000 |
| X X X X Y X Y X | All health upgrades | SpongeBob's and Patrick's health goes up to six units, as if every upgrade was bought; it does not fill your health up | saved with the game | 0x100 |
| Y Y X Y X X Y Y | All moves | every move not learned yet is learned | saved with the game | 0x20000 |
| Y Y X Y X X Y X | All moves, upgraded | every move learned and at its Macho level | saved with the game | 0x400000 |
| X Y X X Y X Y Y | All tasks | every task not given yet is given, so the pause menu's task list can go to any of them (from the tab with the task list already showing: leave the pause menu and open it again to see them) | saved with the game | 0x800000 |
| Y Y Y Y X Y Y Y | SpongeBob: Caveman costume | the costume, from the next level load; takes off SpongeBob's other costumes | until the title screen | 0x2000000 |
| Y Y Y Y X Y Y X | SpongeBob: Ripped Shorts costume | as above | until the title screen | 0x4000000 |
| Y Y Y Y X Y X Y | Patrick: Goofy Goober costume | as above, for Patrick | until the title screen | 0x8000000 |
| Y Y Y Y X Y X X | Patrick: Caveman costume | as above, for Patrick | until the title screen | 0x10000000 |

X and Y are the GameCube's (and an Xbox controller's) X and Y; `docs/CONTROLS.md` has the other
controllers and the keyboard. The code reads the PlayStation 2 pad's Circle and Square for them
(`zGameExtras.cpp`, `XPAD_BUTTON_O` and `XPAD_BUTTON_SQUARE`); that is not checked on a PlayStation 2.

How the game stores them:

- **The cheat word** (`g_flg_chEnabled`, read with `zGameExtras_CheatFlags`). A matched code sets its
  bit, or flips it for the five that toggle (double points and the costumes), then runs its
  callback and plays the success sound.
- **In a save:** only the low 16 bits of the word are written (`zGameExtras_Save`, in the save's
  counters block after the task counters), and a load ORs them back in. Of the nine codes only
  *All health upgrades* (0x100) is in those bits. The effects of the other one-shot codes are saved
  as ordinary progress: moves and health upgrades with the player's upgrades, tasks with the task
  counters.
- **At the title screen** the word is set to 0 (`zMenuLoop`, on the way in and out), so the costume
  codes and the double points bit are forgotten there. The points multiplier itself
  (`globals.player.InvManlinessPointsMultiplier`) is only ever set to 1 when the game starts, so
  doubled points stay doubled until the game is quit.
- A switch in the tab shows the bit as the game holds it, read every frame, so a code entered with
  the buttons shows in the tab too.

The tab's table (`iCheats.cpp`) is checked against the game's own (`cheatList`) once per start, when
a level first runs; the log says `tssm: cheats: the tab's 9 button codes are the game's`.
`tssm_cheattest` checks it against the source.

**In the game's data but connected to nothing.** `zGameExtras.cpp` has sixteen more button sequences
that no row of `cheatList` uses (names as in the source): AddShiny, AddSpatulas, BubbleBowl,
CruiseBubble, MonsterGallery, ArtTheatre, TestCheats, Manliness, GoofyGoober, BubbleBash,
MachoBowl, SonicGuitar, BellyFlop, PickupThrow, TenSkillPoints and TenTreasureChests. Entering
one does nothing, so the tab does not list them. The PlayStation 2 demo has the same nine cheat
callbacks and no others. Two more leftovers: the Sonic Wave Guitar has a complete second, stronger
version behind a cheat bit (0x20000000) that no code sets, and the game works out a set of
"holiday" flags from the date that nothing reads. The stronger guitar is BfBB's "Cruise Control"
cheat carried over: its own settings (`load_cheat_tweak` in `zEntCruiseBubble.cpp`: faster, sharper
turns, a wider hit, a bigger blast) and two textures already in `boot.HIP`. The **Developer** tab
can switch it on (`[developer] super_guitar`; `docs/GUI.md`).

### Extras screen

The pause menu's Extras screen opens one item for every treasure chest collected (`Extra` lines in
`SB04.INI`). Four of the items are costumes and seven are "functions". Selecting one switches it on
or off. The tab has the same switches; a click is the Extras screen's own select
(`zUICustomExtrasManager::SelectCurrentIcon`).

| Item | Treasure chests | What it does |
|---|---|---|
| Mermaid Man SpongeBob | 2 | costume, from the next level load |
| Long Buckethead Antennas | 3 | the bucket-headed fish have antennas twice as long |
| New Targetting Hand | 7 | a different hand marks what you are aiming at |
| Buckethead Antenna Fountain | 12 | the antennas spray like fountains |
| Fish Hook Hand | 17 | a fish hook, not the hand, brings you back from the level's edge |
| Disco Patrick | 20 | costume, from the next level load |
| Tiny Foggers | 25 | the Fogger enemies are tiny |
| La Cucaracha Horn | 31 | the Patty Wagon's horn |
| Plain Patrick | 32 | costume, from the next level load |
| Magnetic Pickup | 39 | pickups fly to you from four times as far |
| Plain Sponge SpongeBob | 41 | costume, from the next level load |

- An item is locked until you have its treasure chests, in the tab as on the Extras screen (the tab
  says how many it needs). The port cheat *Extras without treasure chests* lifts that for the tab.
  An item that is on can always be switched off in the tab, so one switched on with that cheat is
  not left stuck on when the cheat is turned off again.
- The switches are not saved. They all go off whenever the game goes back to the title screen
  (`zUICustomExtrasManager::ResetExtrasStatus`); the treasure chests are saved.
- Putting a costume on takes other costumes off, including the code costumes, by the game's own
  rule (`ClearAllButThisCostume`), quirks included. It is not always the same character's: Plain
  Sponge SpongeBob takes Patrick's costumes off and leaves Mermaid Man SpongeBob on, and Plain
  Patrick takes SpongeBob's off. The tab does what the Extras screen does.
- The tab does not start or stop the icon's spin on the Extras screen; the screen sets it from the
  switch the next time it is entered.

## Port cheats

```
[cheats]
no_damage = off
fly = off
unlock_extras = off
enemy_health = off
```

| Key | In the tab | What it does | Applies |
|---|---|---|---|
| `no_damage` | No damage | Hits knock you about but take no health. It is the developers' own switch (`zGlobalSettings::TakeDamage`, read by `zEntPlayer_Damage`). Falling off the level, and the few things that end a try at once, still do. | at once |
| `fly` | Flight | The developers' flight (`CheatFlyToggle`). Hold white and press black (LB and RB on an Xbox controller, Z and C on the keyboard by default; the tab names them by the chosen glyphs) to start and stop. While flying you pass through walls, nothing hurts you, Y rises, the Karate Spin button sinks, and holding a trigger flies faster. While it is on, Select and Z in menus are ignored while white is held, as the original does with its flight switch on; turned off outside a level, that lasts until the next level frame. | at once; turned off in mid-air, the buttons keep working until you have landed with them |
| `unlock_extras` | Extras without treasure chests | The tab switches every Extras item whatever the treasure chest count. The Extras screen itself still asks for the chests, and the count is not changed. | at once; items already on stay on until you switch them off (the tab still can) or go back to the title screen |
| `enemy_health` | Enemy health | Shows each standard enemy's and barrel turret's health, such as 3/5, over its head. Display only; the bosses keep their own bars. Not shared in co-op: each player chooses. | at once |

- **Refill health** (a button, not a setting): once, the character you are playing gets full health.
- **Turn all port cheats off** sets these keys to `off`.
- None of them is written into a save, so saves stay the original's. What you do with them is still
  your progress: a task finished while flying is saved as finished.
- **Flight can break a level.** You can fly past what a level expects you to do and into places it
  never meant you to reach: tasks may not start or finish, and you can get stuck. Save first.
- With all three off the port writes nothing into the game: the two developers' switches keep the
  values the game gives them (1 and 0) and are only put back to those when a cheat is turned off.

## More port cheats (0.9.9)

The community's Gecko and Action Replay codes (plans: `PLAN-gecko-codes.md` groups B and B2),
written again in C++ as port cheats. Proboscis-2 suggested many of them and wrote some of the
codes; the port's versions are ours. Each is a `[cheats]` key, off by default; off, the game runs
exactly as the original. They sit in the Cheats tab under **More port cheats**, under seven
headings that fold away, as rows with a short (?) note (shorter labels on the 3DS, the Switch and
Android). Every button the tab names (in the labels, the (?) notes, the button choices and the
game's own button codes) follows the player's chosen glyphs (Settings, `input.button_icons`): the
Xbox's X reads Square with PlayStation glyphs, and a key's name with the keyboard's. The table
below uses the Xbox's names.

```
[cheats]
infinite_health = off
moon_jump = off
super_jump = off
quick_death = off
quick_death_button = lrz
no_hans = off
upgrade_points = off
points_button = off
infinite_nitros = off
nitro_far = off
always_boost = off
nitro_limit = 0
infinite_guitar = off
pause_timer = off
bowl_aim = off
flythrough_skip = off
cruise_boost = off
player_speed = off
slippery = off
spin_stall = off
goo_frozen = off
fruit_no_decay = off
talk_control = off
teleport_box = off
character_switch = off
character_switch_button = lb
```

| Key | In the tab | What it does | Differs from the code |
|---|---|---|---|
| `infinite_health` | Infinite health | Health fills up to the maximum after every hit. Hits still knock you about; a player at 0 is never revived, so a fall or an instant kill still ends the try. Not the Patty Wagon's damage. (WA-28) | fills to the maximum, not 6; never revives at 0 |
| `moon_jump` | Moon jump (A+B) | While A and B are held, the player rises at 8 units a second (a speed, so the same at any frame rate). (WA-24) | sets the whole float 8.0 (the code writes its high half) |
| `super_jump` | Super jump (LT+A) | While LT and A are held, a jump's gravity is 1.0, so it goes far higher. (WA-30) | drops the code's 30.0 written when the buttons are not held, so normal jumps keep their own gravity |
| `quick_death` | Quick death | LT+RT+Back pressed together (the GameCube's L+R+Z; black also carries Z), or D-pad down with `quick_death_button = dpad_down` while `[input] dpad_move_off` is on: the game's own kill (`eEventKill`, even with No damage on), back to the last checkpoint for a chance; in the Patty Wagon, whose damage is its own, the car is wrecked at once and the game's own wreck brings the lost chance. While LT and RT are held for it, Back does not open the upgrade window. Covers Proboscis-2's "D-pad down quick reset". (WA-32) | a fresh press, not every frame held; the game's kill event instead of a plain 0 (the plain 0 is kept as a fallback, for a teleport box) |
| `no_hans` | No Hans | `world_edge`: Hans does not come when you leave the level's outer box (`zEntPlayer.cpp`'s bounding box test, the Infinite World Bounding Box code); `all`: nor for a level's own out-of-bounds floors or the out-of-bounds event (Disable Hans). (WA-66, WA-72) | gates the tests instead of writing infinities into the box (which the light partition also reads) or clearing the state's flags, so a grab already started finishes |
| `upgrade_points` | Infinite upgrade points | At least 30 unspent upgrade points, always. **Upgrades bought with them are saved.** (WA-27) | only raises the count, never lowers it |
| `points_button` | Points button (hold Y) | While Y is held, 120 Manliness Points a second through the game's own `IncManlinessPoints` (the cap, double points, the upgrade ranges and the HUD all work). Y also bashes, as with the code. Next to the switch, **Give points** (**+1,000** on the small screens) gives 1,000 at once the same way, while the cheat is on and a level is running. In co-op the host decides whether the cheat is on, and a guest's Give points gives the guest's own points. **The points are saved.** (WA-29) | per second, not per frame; through the game's bookkeeping; the Give points button is the port's |
| `infinite_nitros` | Infinite nitros | A boost uses no nitro; it still needs one to start. (WA-43) | - |
| `nitro_far` | Nitros send you far | A boost pushes at full strength at every speed (`boostAccelFactor` 1). (WA-44) | - |
| `always_boost` | Always boosting | The Patty Wagon boosts all the time, no nitro and no RT needed; a wrecked car still stops. Includes Infinite nitros. (WA-14) | - |
| `nitro_limit` | Nitro limit | 1 to 99: the most nitros the car holds (`zCar::CanPickupNitros`); 0 is off (10). (WA-42, KM-36; WG-23's -1 stops every pickup and is not offered) | top at 99, not 65535 |
| `infinite_guitar` | Infinite guitar time | The Sonic Wave's flight time stands still; RT or a hit still ends it. (WA-39) | the HUD timer stays where it was instead of showing 4.2 |
| `pause_timer` | Pause challenge timers | Every `zRaceTimer` stands still. (WA-35) | all four phases stop (the code misses Warning2); no "hold L at level start" |
| `bowl_aim` | Infinite bowling aim | The SpongeBowl's wind-up lasts while the button is held. (WA-33) | the timer still runs, so the power and the aim lane grow as normal (the code holds it at 0) |
| `flythrough_skip` | Instant fly-through skips | A level fly-through can be skipped at once, not after its first second (`gSkipTimeFlythrough`). (WG-22, KM-29) | - |
| `cruise_boost` | Cruise boost | A bowl started from a run keeps the whole speed (`BbowlCB`'s `speed2` without its 0.2), and the guitar fires while bowling. The code's other changes are gated too: a bowl is not refused while the last bowl's button is held or the guitar is up, and it starts on a fresh press. (WA-37; WA-34 and WA-36 map to it) | no L toggle (WA-34), no one-time 5.0 (WA-36) |
| `player_speed` | Player speed | `double`: the player's update runs on twice the time step (moves, jumps, animations; the world does not). The Speed Shoes (run faster while a button is held) are Enhancements > Player options' **Hold to dash** (`[gameplay] hold_dash`, `docs/GUI.md`), the one "hold to run faster" feature the owner chose; the old `hold` word reads as `off`. (WG-03; KE-14 maps to hold to dash) | - |
| `slippery` | Everything is slippery | Every floor gets the slickest ratio (1.0). (WA-60) | - |
| `spin_stall` | Spin stalling | `infinite`: every Karate Spin in a jump stalls the fall, not only the first; `floaty`: a spin stops the fall too. (WA-70, KM-11, WA-04) | the counter still counts (Patrick's air spin reads it); the stall test is gated instead |
| `goo_frozen` | Goo stays frozen | Frozen goo's clock stands still. (WA-13) | only frozen goo (the code also stops freezing and melting goo) |
| `fruit_no_decay` | No fruit decay | Thrown fruit's timers stand still. (WA-58) | at once, not from the next level load; a fruit the game breaks (a hit while carried, a throw at an enemy) still breaks |
| `talk_control` | Move while talking | A talk box with `trap` takes no control, nor does a `trap` tag partway through a text (`trigger_trap`; the game's own texts have none, so this is for mods' texts). A and RT may answer the box and also act. (WA-57) | also the mid-text `trap` tag, which the code leaves |
| `teleport_box` | Teleport box mode | `zEntTeleportBox_playerIn()` is true: no hits, enemies do not see you, no Bash, Karate Spin, bowl or cartwheel. (WA-41) | - |
| `character_switch` | Character switch | A tap of LB (white; under 0.6 s, with none of black, Back, Y, LT or RT down meanwhile, so flight's white+black is not a tap), or D-pad up with `character_switch_button = dpad_up` while `[input] dpad_move_off` is on, switches SpongeBob and Patrick in levels with both. Co-op's switch, moved into the normal build: a switch waits up to 3 s for a moment the game allows one (not mid-move, cutscene, pause, flight, carry, Hans or at 0 health), at most one per 0.7 s; nothing is saved. Each player's own, never shared; in co-op, co-op's own switch is used (it follows the same rule: an LB press with one of those buttons down is neither a switch nor a costume change). While it is on LB, hold to dash cannot use LB (greyed in Enhancements). Covers Proboscis-2's "D-pad up changes the character". (B2; WA-22 maps to it) | the game's own switch event, not a write of `gCurrentPlayer` |

**SpongeBall swap** (`spongeball_swap`) is off by default. While playing as SpongeBob, press
the right stick (V on the default keyboard bindings) to start or stop rolling. In a level that
starts as Patrick and has both characters, use the character switch first. The ball is available
in ordinary SpongeBob levels and the four SpongeBall challenges. Vehicle and slide-sled levels
keep their required player forms. Some routes require the level's original form.

- **Buttons** are each player's own and never shared. Choose `quick_death_button` (`lrz` or
  `dpad_down`), `character_switch_button` (`lb` or `dpad_up`), or
  `spongeball_swap_button` (`rs` or `dpad_right`). The D-pad choice
  is greyed in the tab while D-pad movement is on, and read as the default then.
- **Saves:** none of the keys is in a save. Two cheats give things that are: the upgrades bought
  with Infinite upgrade points and the Points button's points.
- **Turn all port cheats off** sets every key above off (`nitro_limit` to 0); the button choices
  stay.
- **Owner's questions** (`plans/reports/port-cheats-099.md`, "Owner to decide"). Answered by the
  owner (2026-12-04): 2 (the GameCube combos kept; the Points button is Y alone, plus Give points
  in the tab), 6 (one "hold to run faster" feature: hold to dash; player speed is `off|double`), 8
  (the intent, differences listed above), 9 (talk control also skips the mid-text `trap` tag) and
  11 (the SpongeBall swap on its own button). Until the others are answered,
  each recommendation there is used and each is one value to change: 1 (Infinite health separate
  from No damage), 3 (quick death one cheat with a button choice), 4 (No world edge as a choice
  inside No Hans), 5 (nitro limit top 99: `ICHEATS_SHARED_VAL_NITRO_MAX`), 7 (Cruise boost = WA-37
  only), 10 (LB, D-pad up as a choice; no on-screen notice, the log says why a switch did not
  happen), 12 (the All Upgrades codes stay the game's own codes) and 13 (one route per id, for the
  code list).
- **Co-op:** all but the character switch and the buttons are the host's (the record's version 4
  words, below and `docs/MULTIPLAYER.md` 19.1). Button cheats share only on/off: each game reads its
  own player's buttons and acts on its own character. The guest's own are back when it leaves.

### What the port does not add

The BfBB PC port's cheats were the starting point. Of those that fit this game:

- **Infinite health** was *No damage* here (the same developers' switch); 0.9.9 adds the community
  code's own *Infinite health* (refilled after each hit, knock-back kept) under More port cheats.
- **All moves and upgrades** are the game's own codes (*All moves*, *All moves, upgraded*, *All
  health upgrades*), so the port adds none of its own.
- **All tokens** is left out: the Goofy Goober tokens only buy moves and health upgrades, which the
  codes above already give, and the count is saved with the game.
- **A warp or level select** is left out: the game's own warp is the pause menu's task list, and
  *All tasks* opens every task there. The BfBB port's warp cheat sets a developers' switch,
  `CheatAlwaysPortal`. This game reads it too, as the level variable "Always Portal"
  (`zVarEntryCB_AlwaysPortal`, `zVar.cpp`), and the pause menu's task warp is the only thing that
  tests it: with it on, the warp is always allowed, even where the level would refuse it. It is
  not a port cheat: it is in the **Developer** tab
  (`[developer] always_portal`; `docs/GUI.md`). `[game] boot` in `config.ini` still starts the game
  in any level, for testing.

## For developers

| File | What |
|---|---|
| `src/SB/Core/pc/iCheats.h` | the interface |
| `src/SB/Core/pc/iCheats.cpp` | the tables, the port cheats' state, the tab's request queue and the co-op state; no game code |
| `src/SB/Core/pc/iCheatsGame.cpp` | the game side (a game unit): `iCheatsGameFrame`, the status the tab shows, the test hooks |
| `src/SB/Core/pc/gui/iGuiCheats.cpp` | the tab |
| `src/SB/Game/zGame.cpp` | under `PLATFORM_PC`: `iCheatsGameFrame()` in `zGameLoop`, right after `zGameExtras_SceneUpdate` (where the original takes its codes) |
| `src/SB/Game/zGameExtras.cpp` | under `PLATFORM_PC`: `zGameExtras_PCCheat`, `zGameExtras_PCEnterCheat` (what `zGameCheatsUpdate` does on a match), `zGameExtras_PCSetCheatFlags` |
| `src/SB/Game/zMenuSB.cpp` | under `PLATFORM_PC`: `zMenuSB_PCExtraCount`, `zMenuSB_PCExtra`, `zMenuSB_PCToggleExtra` (what the Extras screen's select does), `zMenuSB_PCSetExtraStatus` |
| 0.9.9's game files, each a `PLATFORM_PC` gate | `zEntPlayer.cpp` (super jump, the world's edge, bowl aim, cruise boost, slippery, spin stall; the run speed's `PcRunScale` is hold to dash's), `zEntPlayerOOBState.cpp` (No Hans), `zCar.cpp` and `zEntPlayerCar.cpp` (nitros), `zEntCruiseBubble.cpp` (guitar, cruise boost), `zRaceTimer.cpp`, `zCamera.cpp`, `zFX.cpp` (goo), `zThrown.cpp` (fruit; and `zThrown_PcLowestKillTimer` for the log), `zTalkBox.cpp`, `zEntTeleportBox.cpp`, `zGame.cpp` (player speed's time step) |
| `src/SB/Core/pc/iCheatsGame.cpp` | also the 0.9.9 cheats that act each frame (infinite health, moon jump, quick death, upgrade points, points button and its Give points request) and the character switch (`CharSwitchFrame`, taken from `iCoopLook.cpp`; `iCheatsWhiteWith`, the buttons that spoil a white tap, shared with co-op's) |

The tab never changes the game from the drawing code. A click queues a request (`iCheatsRequest`);
`iCheatsGameFrame` takes it on the next frame of `zGameLoop`. The tab knows a level is running from
those frames (`iCheatsStatus::inGame`, also false once the last such frame is a second old); a
request left over when the game leaves the level is dropped.

### Co-op

The cheats change how the game plays, so in a co-op game the host decides. `iCheatsShared` is all
of it in one struct: the port cheats in force, the game's cheat word, which Extras items are on,
and the points multiplier (24 bytes on the wire in version 1, `iCheatsSharedPack`/`Unpack`; 28 in
version 2 with Enhancements > Challenges; 36 in versions 3 and 4, whose `switches` and `values`
words carry the 0.9.9 cheats, including the SpongeBall swap in version 4. See
`docs/MULTIPLAYER.md` 19.2). It carries the
Developer tab's Always Portal and character switch too, as bits 16 and 17 of the port cheats' word
(`ICHEATS_SHARED_DEV_*`, `iDevExtras.h`; `ICHEATS_SHARED_PORT_BITS` is every bit that word may
have), and its Super Sonic Wave Guitar is bit 0x20000000 of the cheat word, so the host decides
those three as well.

- The host calls `iCheatsSharedGet` and sends the result when a guest joins and when it changes
  (it checks four times a second).
- The guest calls `iCheatsSharedSet` with what arrives. From then on `iCheatsGameFrame` holds the
  guest's game to it every frame: the cheat word, the Extras items and the multiplier are the
  host's. A code is not entered again on the guest, so receiving a setting does not spend points,
  award unlocks or rerun a code's one-time effect. The guest's own `[cheats]` keys wait, its
  requests are refused, its button codes are not read and the tab's switches are greyed with a
  line saying so.
- The Developer tab's Always Portal and character switch follow the same way
  (`iDevExtraInForce`, held every frame by `iDevExtrasGameFrame`); the guest's own `[developer]`
  keys wait and its three boxes there are greyed.
- Enhancements > Gameplay changes ride in the same word from bit 18 (`ICHEATS_SHARED_GP_*`:
  the Manliness cap, the sliding and driving health, Patrick's air spin and belly flop on R, the
  bash momentum (bit 22), Patrick's smash cancel (bit 23), the springboard percent in bits 24 to
  29 and the bash in midair (bit 30)), and below 16 the SpongeBowl's instant bowling (bit 13)
  and multiple balls (bit 14), in the room the port's three cheats (bits 0 to 2) leave free
  (bit 31 is kept free), read through `iGameplayShared.h`; the guest's own
  wait and its rows are greyed. The Manliness sound is only heard, so each player's own
  (`docs/MULTIPLAYER.md` 17).
- When the session ends, `iCheatsGameReleaseHost` (through `iCheatsSharedRelease`) gives the
  guest its own `[cheats]` and `[developer]` settings back, and the cheat word, the Extras items
  and the points multiplier it had before it joined (the guitar's bit is put right for the guest's
  own setting on the next frame). The player's own `config.ini` is never written.
- Not in the struct: *Refill health*. It is a one-off change to a player's health, refused on a
  guest; the co-op merge treats it like any other change to the host's player.

### Tests

- `tssm_cheattest` (ctest): the tables against `zGameExtras.cpp`'s source, the `[cheats]` keys
  through the real config layer (each 0.9.9 key's kind, words, range, heading and short label),
  the request queue and the co-op state (the version 3 record both ways, bad words refused, a
  joiner following the 0.9.9 cheats but keeping its own character switch, the button choices).
  `tssm_tweaktest` checks the two D-pad buttons against `input.dpad_move_off`.
- `tools/cheat_runs.py --exe build-pc/tssm.exe --assets DIR --out DIR`: scripted runs in PT03 that
  enter every code, switch Extras items, take real hits with and without `no_damage`, fly, enter a
  code with the buttons on the pause screen, follow a host's state, and check that nothing is
  touched when nothing is on. It reads the game's state from the log. The 0.9.9 cheats each have a
  run and an "off" twin with the same buttons (`health_*`, `move_*`, `speed_120`/`speed_30`,
  `guitar_*`, `bowl_*`, `ball_*`, `timer_*`, `fly_*`, `talk_*`, `char_*`, `hans_*`, `car_*`, `goo_*`,
  `fruit_*`, `fruitkill_*`).
- `TSSM_TEST_CHEAT=<frame>:<what>,...` asks for things at given frames, the way the tab does:
  `code:<id>` (`max_health`, `all_moves`, `all_macho_moves`, `all_tasks`, `double_points`,
  `spongebob_caveman`, `spongebob_ripped_shorts`, `patrick_goofy_goober`, `patrick_caveman`),
  `extra:<word>` (`mermaid_spongebob`, `plain_spongebob`, `disco_patrick`, `plain_patrick`,
  `targeting_hand`, `fish_hook_hand`, `cucaracha_horn`, `long_antennas`, `antenna_fountain`,
  `tiny_foggers`, `magnetic_pickup`), `refill`, `port:<key>:on|off` (a choice's word or a number
  for the 0.9.9 choices and the nitro limit: `port:no_hans:all`, `port:nitro_limit:20`),
  `port:alloff`, `hit:<n>` (a hit of n health units through `zEntPlayer_Damage`),
  `host:<port>:<word>:<extras low>:<extras high>:<multiplier>[:<challenges>[:<switches>:<values>]]`
  (hexadecimal; a host's state arriving), `release`, `nitro:<n>` (n nitros given to the Patty Wagon
  one at a time, through the pickup check), `givebutton` (the Points button's Give points, as a click asks for it), `goofreeze` (a freezy
  fruit's hit on the level's first goo, through `zFXGooFreeze`) and `upgrade:<slot>` (an upgrade bought, as the upgrade
  window's event; it plays the upgrade's movie). For the Enhancements
  tab's Gameplay changes (`tools/gameplay_runs.py`) also: `points:<n>` (the Manliness Points set
  to n, as a save's are loaded), `give:<n>` (n points added, as a pickup adds them), `shiny:<n>`
  (the GiveShinyObject event, n signed), `carhit` (a hit on the Patty Wagon), `losechance` (a
  lost chance) and `gameplay:<key>:on|off` (a `[gameplay]` setting switched, not saved).
- `TSSM_TEST_CHEATLOG=<n>` logs the state every n frames (`tssm: test: frame 210: cheats word
  0x00000100 multiplier 1 health 3/6 ...`), and on a second line the Manliness Points, the
  upgrade range, the unspent upgrades, the number the HUD shows, the Patty Wagon's damage model
  and how many sounds the HUD's points counter has played (`tssm: test: frame 210: points
  4294967295 range 14 skill 14 hud '4294967295' car -1 sounds 3`; -1 off the car). The first
  such line comes after one naming the counter's four sound groups and the sounds in each (`tssm:
  test: points counter sounds: 008653c9 (b30d6c2c) ...`, the names `TSSM_SND` gives a play). A
  third line has what the 0.9.9 cheats change (`tssm: test: frame 210: more char 0 ball 0 oob 0
  guitar 0.00 nitros -1 ctl 0 timers -1.00/-1.00 goo 0/0/0 fruit -1.00 vy 0.00 switches 0x0 values
  0x0`): `gCurrentPlayer`, the SpongeBall, Hans (`oob_state::enabled`), the flying Sonic Wave's life,
  the Patty Wagon's nitros (-1 off the car), `ControlOff`, the Time and Macho Time clocks (-1 without),
  goo freezing/frozen/melting, the lowest fruit timer (-1 without), the player's vertical speed and
  the record's two version 3 words.

### Other platforms

Nothing here is Windows-only: the state and the game side are plain C++ over the config layer, and
the tab is ImGui like the others. For Android, the Switch and the 3DS:

- The tab is a row of `gui/iGuiTabs.cpp`'s list, so a platform that builds the overlay gets it.
- Flight's buttons are white and black. A platform whose controller has no such buttons needs them
  bound (`docs/CONTROLS.md`), or an on-screen pair. The tab's text names LB and RB and the PC
  keyboard's keys (for flight and for entering a code); a port should name its own buttons there
  (`iCheats.cpp`'s table and `gui/iGuiCheats.cpp`).
- Co-op builds: the merge wires `iCheatsShared` into the session as described under "Co-op" above.
- A build without the overlay (`TSSM_GUI=OFF`) still reads `[cheats]` from `config.ini`.
