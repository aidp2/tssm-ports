# Replaying finished tasks

`[replay] tasks` (Enhancements > Replay > **Start a finished task fresh**), off by default. With it
off the game plays exactly as the original. The code is `src/SB/Core/pc/iReplay.h`,
`iReplay.cpp` and `iReplayRules.cpp`; the hooks in the game's files are all `PLATFORM_PC`, so the
GameCube build is unchanged.

## What the player sees

In the original, the pause menu's task select only chooses a level and a start marker. Which task
then runs is decided by the level's saved state, so in Mindy's challenge levels every finished
token leads to the same task (Macho Time, or Best Time once Macho Time is done).

With the setting on, choosing a task you already have the token for (its counter is 3) starts that
task again from its own beginning:

- **Mindy's challenges** (the Patty Wagon levels BB01, GG02, PT02, TT02 and the sliding levels DE02,
  SC02, TR01, tasks 1 to 4): the level starts with Mindy's talk for the chosen task, skippable as
  usual, and the challenge runs as it did the first time. When it ends, the chain goes on to the
  next task, as it did then.
- **The bosses and the one-task side levels** (B101, B201, B301, B401, B402; the Patty Wagon chases
  FB01 to FB03; the bonus areas BL01 to BL04; the arenas AM01 to AM04): the level starts as on your
  first visit, its cutscenes included (skippable).
- **Story levels** (BB02, BB03, DE01, TT01, TR02/TR03, JK01/JK02, PT01): as the original for now
  (below).
- A task that is not finished (counter 2) is chosen as in the original.

A replay is a sandbox. After it the level is as you left it: its doors, buttons, pickups and
dispatchers come back as they were before the replay. Only progress is kept, and only upwards:

| | in a replay |
|---|---|
| task counters | never go down (the levels' scripts set the next task's counter to 2, and first visits set task 1's) |
| tokens | a task finished before gives no second token; a task finished for the first time in the replay (in a Mindy level the chain can go on to one) gives its token |
| Mindy's task boxes | a box finished for the first time in the replay stays finished, so the level and the counters agree |
| best times | a better race-timer best time is kept (the timers' own field in the level's save block) |
| shinies (Manliness Points) | give nothing (no farming); a cost still applies. Owner's call, easy to change: `iReplayGiveManliness` |
| treasure chests | give nothing and stay in the real level, to be counted there |

## How it works

The save keeps one 400-byte serializer client per scene (`docs/SAVES.md`, section 1). `zSceneLoad`
skips a client whose first bit is 0, and the level is then built from its assets: a first visit.

1. **The choice** (`zDispatcher.cpp`, Warp Go): `iReplayOnWarpGo` gets the world and task the menu
   sent (never derived from the scene: TR03 and DE01 hold several tasks), reads the task's counter
   `COUNTER_ww_tt_<world>` and keeps a request when the setting is on, the counter is 3 and the
   level is one `iReplayKindOf` knows.
2. **The load** (`zGame.cpp`, `zGameSetup`): before `zSceneLoad`, `iReplayBeforeSceneLoad` copies
   the scene's block aside (the *real* block) and empties it. After it, `iReplayAfterSceneLoad`
   applies the level's recipe, then saves the fresh level once to learn where each race timer and
   task box sits in the block (`iReplayNoteSaved`, in `zSceneSave`'s object loop). The real block
   has the same layout (a scene's block is written object by object, each at a fixed size), so the
   real best times are read from it into the live timers.
3. **The Mindy recipe**: what a revisit after tasks 1..n-1 has. Boxes 1..n-1 are finished as
   `zSceneLoad`'s read of a finished box does (`set_state(STATE_INVALID)`, which moves the chain on);
   `MINDY_k_ON_DEATH_DISP` and `MINDY_k_ON_FORCERESET_DISP` for k < n are turned off (each talk box
   only turns off the one before it); the one-shot fly-through dispatcher (`FLYTHROUGH_DISP`, in
   GG02, PT02 and TT02 `FLYTHOUGH_DISP`) and `COUNTER_DISP` are turned off and `MINDY_CONVER_DISP`
   on, as on a revisit, so her talk for task n comes up at once.
4. **During the replay** the block in the serializer buffer is the replay's own, so a lost chance
   (`zSceneReset` saves and loads it) keeps the replay going. `xCounter.cpp` asks
   `iReplayCounterEvent` before any event to a task counter (the 114 in `TASK COUNTER GROUP`) and
   drops one that would lower it. Tokens go through a ledger (`iReplayLedger*`): a token pickup
   counts only together with a task counter rising to 3 in the same replay. The end scripts do the
   two a few seconds apart in either order (BB01: the pickup, then `Count3`, at the same moment;
   SC02: `Count3`, then the pickup 3 s later), so a rise waits for its pickup and a pickup held back
   waits 30 s for its rise.
5. **Saving** (`xserializer.cpp`, the slot write): the replayed scene's client is written as the real
   block with the progress merged in (`BuildMerged`: a better best time, a newly finished Mindy box
   whose counter is 3). Every other client is written as it is, so counters, tokens and the rest of
   the game carry over.
6. **Leaving** (`zScene.cpp`, `zSceneExit`, after its save): the merged real block goes back into
   the buffer and the replay ends.

A crash or quit in the middle of a replay loses only the replay: the slot is written only by the
game's own saves, through step 5.

## The levels

| Level | Kind | Tested (`tools/replay_runs.py` and the runs below) |
|---|---|---|
| BB01, GG02, PT02, TT02 | Mindy, Patty Wagon | see the report of the work |
| DE02, SC02, TR01 | Mindy, sliding | see the report of the work |
| B101, B201, B301, B401, B402 | first visit (bosses) | see the report of the work |
| FB01-03, BL01-04, AM01-04 | first visit (side levels) | see the report of the work |

### Story levels: what each needs before it can be replayed

They keep the original behaviour (the select spawns you at the task's marker in the level as you
left it). An empty block gives the level as on a first visit, intro cutscene and all, but a task's
real start is not a first visit: earlier tasks open the way. Each needs a recipe of its own and a
regress case per task, found by reading the level and playing each task:

| Level | Tasks (sb04.ini) | What a recipe has to rebuild |
|---|---|---|
| BB02 | 1 | the intro (`INTRO_DISP_01`) and `MAINTASK_DISP_01` one-shots; the truck and the wall-jump buttons (persistent platforms and buttons) |
| BB03 | 1-4 (+5 AM01) | `INTRO_DISP_01` (the story intro) and `JSP_ONOFF_DISP_01`; five task boxes (main, ability, secondary, wrong character, ring); task 4 is the Sonic Wave ring challenge, whose trigger is already repeatable (only its token is not) |
| DE01 | 1-3, 5 (+4 FB01, 6 BL01) | `TOKEN_COUNTER_DISP`; the tower and platform buttons (`TOWER1_BUTTON_01`, `PLAT_VISIBLE_BUTTON_01`, `MECH_VISIBLE_BUTTON_01`) that open the way to later tokens |
| TT01 | 1-4 (+5 BL02, 6 AM02) | `TOKEN_COUNTER_DISP` and the persistent intro dispatchers (`SPINNER_INTRO_PERSIST_DISP`, `TURRET_INTRO_PERSIST_DISP`, `BAR_SCARE_PERSIST_DISP_01`, `KEY_PERSIST_01`, the keys); the ring task |
| TR02 / TR03 | 1, 5 / 2, 3 (+4 FB02, 6 AM03) | `TOKEN_COUNTER_DISP`, `MONSTER_1_PERSIST_DISP`, `POPPER_INTRO_PERSIST_DISP`; TR03's `ENCOUNTER3_START_DISP_01`; tasks 2 and 3 share one marker in TR03 |
| JK01 / JK02 | 1, 2, 4 / 3 (+5 FB03, 6 BL03) | `TOKEN_COUNTER_DISP`, `MERV_INTRO_DISP`; the ring task; JK02 is reached from JK01 |
| PT01 | 1-3, 5 (+4 BL04, 6 AM04) | `MAINTASK_COUNTER_DISP_01`; `SPIKEWALL_BUTTON_01`; the safe and wall markers |

The alternative for a level whose recipe proves fragile is a recorded block per task start
(`plans/reports/replay-challenges.md`, 4.7).

### Best Time (task 5)

Not selectable: the Mindy worlds' Menu lines end in dummy entries (`05 06`), and showing it needs
task 5's counter raised to 2, which the save keeps; a console reading that save would then offer a
task whose scene ("WC05") does not exist. It needs its counter kept out of the save, so it is left
for later.

## Test aids

- `TSSM_TEST_REPLAY=<frame>:<world>:<task>[,...]` sends what the pause menu's Transport screen sends
  (Warp Set World, Warp Set Task, Warp Go to `PAUSE STATE DISP`); `<frame>:save` runs the game's
  autosave (`iTestEvents.h`).
- `TSSM_TEST_REPLAYLOG=<n>` logs what the module looks at, even with the setting off: the world's
  counters at each warp, Mindy's boxes and the start dispatchers after each load, the block bits of
  the race timers and task boxes; with n above 1 also every n frames, with the token, point and
  chest counts.
- `tools/replay_runs.py` runs the regress cases with a save folder of your own (the slot file is
  compared byte for byte with the one the run started from).
