# The time trial ghost

Enhancements > **Time trials** > **Time trial ghost** (`[ghost] time_trial`, off by default). In
Mindy's timed challenges the player's run is recorded; a finish faster than the best so far becomes
the new best, kept in a file beside the save; on the next attempts the best run is drawn as a
see-through copy of the same model (the Patty Wagon, SpongeBob or Patrick) to race against. The
ghost has no collision, makes no sound and changes nothing in the game. With the setting off
nothing is recorded, read, written or drawn, and every hook returns on its first line.

Code: `src/SB/Core/pc/iGhost.h` (game side), `iGhostData.h` (the run and its file form, pure),
`iGhostNet.h` (the co-op exchange, pure), `iGhostSettings.h` (settings and files). Tests:
`tssm_ghosttest` (`src/SB/Core/pc/tests/ghosttest.cpp`) and the ghost keys of `tssm_tweaktest`.

## Which challenges

The seven Mindy levels, each with five tasks (`plans/reports/replay-challenges.md`, 2.4, has the
whole chain):

| Level | Kind | Tasks |
|---|---|---|
| BB01, GG02, PT02, TT02 | Patty Wagon | 1 main race, 2 time race, 3 ring race, 4 Macho Time, 5 best time |
| DE02, SC02, TR01 | sliding | the same five |

All five tasks are races from a start to a finish line, so every one gets a ghost; tasks 2, 4 and 5
are the ones the game times on screen (`TIMERACE_TIMER`, `MANTIME_TIMER`, `BESTTIME_TIMER`). The
ring race has no timer of the game's (only the rings' own time-outs), so its ghost is timed by the
port's clock alone.

Not included: the FB01-FB03 timed chases (a countdown to collect things, no course to follow), the
Sonic Wave Guitar rings of BB03, JK01 and TT01 (the player stands still while the missile flies)
and the story levels' tasks.

### Start, finish and failure

The levels' own scripts say when a challenge starts and ends; the hook is `zScriptEventCB`'s
`eEventRun` (`src/SB/Game/zScript.cpp`), which hands the script's ID to `iGhostScriptRun`. IDs are
`xStrHash` of the names, computed once:

| Script | Means |
|---|---|
| `MINDY_n_START_SCRIPT` (run from its start) | task n starts: the clock is 0, recording begins, the best run (if any) is drawn. A death in a Patty Wagon level runs it again (`MINDY_n_ON_DEATH_DISP`): a fresh attempt. |
| `MINDY_n_CONTINUE_SCRIPT` | a sliding level's continue after a fall: the run goes on, the jump to the checkpoint is marked so the ghost does not slide across it |
| `RACE_n_END_SCRIPT`, `RACE_n_END_SCRIPT_W` (sliding), `RACE_n_END_SCRIPT_01` (GG02's time race) | the finish of task n (its win trigger ran it) |
| `RACE_n_END_SCRIPT_L` (sliding) | lost: the run is dropped |
| `CHALLENGE_FAIL_SCRIPT`, `PLAYERDEATH_FAIL_SCRIPT`, `GOOFY_CLOSE_FAIL_SCRIPT`, `MAINCHALLENGE_FAIL_SCRIPT_1/_2`, `MUSIC_FAIL_SCRIPT` | failed: the run is dropped |

Who runs them, read from the seven levels' Xbox files: every finish is a `RACE_n_WIN_TRIG` (`_W` on
the slides' tasks 2, 4 and 5) whose `EnterPlayer` runs that task's end script; tasks 1 and 3 on the
slides end with `RACE_n_END_SCRIPT`, GG02's task 2 with `RACE_2_END_SCRIPT_01`. `MUSIC_FAIL_SCRIPT`
is run only by failures: the fail scripts above, the slides' `_L` scripts and SC02's ring race
(`RING_CONTROL` `RingChallengeFailed`); it is the only fail script SC02 has. The slides' other ring
races fail by sending the player out of bounds, which loses a life (below).

**A life lost.** `zSceneReset` (the reset after losing a life) runs the level's
`MINDY_n_ON_DEATH_DISP`: `MINDY_n_START_SCRIPT` in the Patty Wagon levels and the slides' task 3 (a
fresh attempt), `MINDY_n_CONTINUE_SCRIPT` on the slides' other tasks (the run goes on). The port
marks the run at the start of the reset and drops it at the end unless one of the two ran, so a
reset that does neither (a challenge whose death dispatcher is off) does not leave a run recording
or a ghost drawn.

Leaving the level (`zSceneExit`) drops a run too. Only scripts of the seven levels count.

The clock starts at the start script, not when the player gets control (4.5 s later in the Patty
Wagon levels, 1 s on the slides): the start script's countdown takes the same time in every attempt,
so both runs line up. The time kept is that clock at the finish, which is the game's race time plus
the countdown. The finish is the frame the win trigger fired: the clock at the script's run plus that
frame's time (`xglobals->update_dt`).

## The run

`iGhostFrame` runs right after the player's update in `zGameLoop` (`src/SB/Game/zGame.cpp`), only
while the game is not paused, so a pause stops the clock. Each frame it adds the frame's time to
the clock and reads the player as it is drawn: the root matrix (`rendermat`, zEntPlayer.cpp),
the model (`xModelInstance::modelID` and which of SpongeBob, Patrick, SpongePat or the car it is),
the animation state (`xAnimState::ID`) and its time, and the state it is blending from, with the
weight. Whether the player is drawn at all is kept too.

**A fixed clock.** Samples are taken at 20 a second of the challenge's clock, not per frame: each
sample is the frame before and the frame after it, blended at the sample's time (position linearly,
rotation along the shorter arc, animation time within one state). So 30, 60, 120 or 144 frames a
second record the same samples (`tssm_ghosttest` records one path at four rates: they agree to
under 0.05 units). Playback blends the two samples around the clock in the same way. A move of more
than 25 units between frames (a checkpoint, a reset) is marked as a cut, and playback does not blend
across it.

## The file

One file per challenge, beside the save the game autosaves to:
`<folder>/SpongeBobMovie01-BB01-2.ghost` is BB01's task 2 for slot A1 (`docs/SAVES.md`). Before
the game has saved or loaded a save there is no slot: ghosts are then kept for the session, and at
the first save they are written beside it unless that slot's own files are better. The save itself
never changes.

A new best is not written on the finish frame: it is written 1.5 s later (when the ghost has faded),
or earlier when the next challenge starts, the level is left, the save in use changes or the setting
is turned off. A slow memory card's write then falls in the finish's results, not in the race. An
empty or unreadable file is ignored like a damaged one.

The format is in `iGhostData.h`: a 48-byte header ("TGST", version 1, the scene, task, samples a
second, counts, finish time, the model's scale, the game files it was recorded with, a CRC-32), a
model table (model IDs and what each is), a table of animation state IDs, then 30 bytes a sample
(position, a 16-bit quaternion, state and blend indices with their times and weight, the model,
flags). A 5.5-minute run, the longest time limit, is about 200 KB; the cap is 7 minutes (8400
samples, 253 KB). A longer run is not kept.

Everything is checked when a file is read: the size against the counts, the CRC, floats finite and
inside the world, every index inside its table, the rotations of unit length, reserved bytes zero.
A blob that passes encodes back to the same bytes. A file that fails is not used (the log says
why) and is replaced at the next better finish.

**Other game files, other settings.** A ghost names its models and animation states by their IDs,
so a ghost recorded with the Xbox files plays with the GameCube files and the other way round: a
model of the same ID is used, else the same character (another costume, other files), else the
player's own model; a state the model does not have leaves the model's own pose and only the root
moves. The frame rate, the frame lock, draw distance and the other settings do not change a run.

## Drawing

`iGhostRender` runs in `zSceneRender` (`src/SB/Game/zScene.cpp`) as the last thing of the 3D
scene: after the see-through model layers, the model blur, the light-weight effects, the player's
own effects and alpha layer 36, just before `xModelBucket_RenderAlphaEnd`. Its depth pass (below)
therefore hides nothing drawn after it; nothing after it reads the depth buffer (the screen effects
are drawn with the depth test off, and the port's lens flare does not measure occlusion). An effect
in front of the ghost is drawn before it, so the ghost is blended over it; it is half see-through.
It borrows the player's own model of
that kind (no new model or animation is loaded): it puts aside everything it will touch (each part's
matrices, flags, light kit, colour, bounds; the animation's singles and their blends and the two
matrix callbacks), sets the run's root and animation state, evaluates the model (`xModelEval`),
draws each visible part, and puts everything back. The player's own drawing that frame is already
done, and nothing after it sees a difference. A model whose state the run names is not in its
table and that has no animation of its own (a loaded player model never used) is not drawn: its
bones were never evaluated.

The look: 50% opaque, tinted blue (red 0.70, green 0.85), fainter (down to 30% of that) when it is
right on the player, and fading out over half a second a second after its own finish or the
player's. It is drawn in two passes where the backend has the colour write mask: depth only, then
the colour with depth writes off and the depth test on, so only the ghost's nearest surfaces show
(no wheels through the body); alpha (the glow's channel, `docs/RENDERING.md`) is never written.
The port tells whether the mask works by setting it and reading it back.

| Backend / platform | Ghost |
|---|---|
| Direct3D 9 (shader and fixed path), Direct3D 11, OpenGL 3 on Windows | see-through, nearest surfaces only (two passes); checked in BB01, the same picture on all four |
| OpenGL 3 / GLES (Linux, macOS, Android), Vulkan (Switch) | the same code and librw's colour write mask, which these backends keep; not checked on Vulkan yet (the Windows build offers Vulkan as a choice from 0.9.9) |
| A backend without the colour write mask | see-through in one pass, depth writes off: its own back parts can show through |
| 3DS (citro3d) | one pass, depth writes off, as the row above; the 3DS renderer is not on this branch, so this is the code path, not a console result. Its material alpha is the one the game's own fading models use. |

No shadow is drawn for the ghost, and the Xbox water's refraction pass (which draws the player a
second time) does not draw it.

**Cost.** One extra evaluation of the player's skeleton and two draws of one model per frame, only
while a challenge with a ghost runs; nothing at all otherwise. Measured in BB01 at 1920x1080, 4x
MSAA, 120 frames a second (RTX 5070 Ti, OpenGL 3, the backend with a GPU timer), on the same drive
with the setting on and off, over the frames where the ghost is drawn only (frames 2800-4700, 16 s;
the rest of the run is the same in both and is left out):

| | ghost drawn | setting off |
|---|---|---|
| GPU per frame (median / p95 / mean) | 0.317 / 0.455 / 0.320 ms | 0.304 / 0.335 / 0.296 ms |
| GPU, mean of each 5-second window (the last 1 s) | 0.322, 0.312, 0.317, 0.390 ms | 0.313, 0.304, 0.276, 0.274 ms |
| render CPU per frame (median) | 0.298 ms | 0.328 ms |
| draws per frame (median) | 454 | 450 |
| frames missed at 120 | 0 | 0 |

Before the ghost appears the two runs' windows differ by up to 0.012 ms, so the ghost's share is
about 0.01 to 0.12 ms of GPU a frame: at most about 1.5% of a 120 Hz frame. Its own drawing (pose and both passes) takes 12 to 25 us of CPU a frame on the shader
backends and about 0.2 ms on Direct3D 9's fixed path.
These figures (2026-12-04) replace the first measurement's.

## Settings

| Key | Default | |
|---|---|---|
| `[ghost] time_trial` | `off` | **Time trial ghost**: record and draw. On the 3DS, Switch and Android the row is **Ghost**, **Race my best**. |
| `[ghost] coop` | `fastest` | **Co-op ghost**: `fastest` (Fastest player) or `mine` (My own), below. The row is shown only in a build with co-op (`IGHOST_COOP`, `iGhost.h`): not on the 3DS or any `TSSM_COOP=OFF` build; a guest's shows the host's, greyed. |

The row **Saved ghosts** (**Saved** on the small screens) shows how many ghosts the save in use
has, and deletes them after a second press (**Yes, delete**). In the launcher it says they are shown
in the game. Turning the ghost off in play hides a ghost at once; turning it on counts from the next
start of a challenge.

## Co-op

**What players see.** In a session both players race the ghost of whichever of them has the faster
best for that challenge (**Co-op ghost: Fastest player**, the default). With **My own** each races
their own best. The host's choice is the session's: a guest follows the host's, whatever its own
setting says. A partner's ghost is held in memory for the session and never saved; each player's
own files stay on their own computer, and each records and keeps their own runs as in single
player.

This works when only one player starts the challenge (the usual case: each player talks to Mindy on
their own): the player who starts it sends their best, and the other answers with theirs for that
challenge (read from their files then), so both know both times. The faster ghost is asked for at
once. The ghost drawn is decided during the start's countdown and is then kept until the run ends
(`iGhost::PickGhost`): it changes up to the moment the player gets control (4.5 s in the Patty
Wagon levels, 1 s on the slides) and never after, so it cannot swap mid-race. If the partner's
faster ghost has not come whole by then, this player's own is drawn for that run (the partner's is
used from the next attempt); a run with no ghost of its own may still get the partner's later, where
it is on the clock.

**How co-op carries it** (co-op protocol 14, `docs/MULTIPLAYER.md` 19). The exchange is
`iGhostNet.h`'s `Exchange` (pure; `tssm_ghosttest` runs a host and a guest through a loopback and
feeds it random messages). The game side (`iGhost.cpp`) uses co-op only where `IGHOST_COOP` is
defined (`iGhost.h`): `iCoop.h` exists and the build is not one without co-op (`TSSM_NO_COOP`,
which `TSSM_COOP=OFF` defines and which links `iCoopNull.cpp`, where `iCoopGetStatus` does not
exist). Then it asks `iCoopGetStatus` every frame, and again as each message comes in, whether a
session is up, who hosts and which session it is (`iCoopStatus::session`, which changes with every
session, so a rejoin between two frames starts the exchange over too), and pumps the exchange.
Co-op carries the messages:

- `iCoopPuppet.cpp`'s `iCoopFrame` gives the ghost its sender once (`iGhostCoopSetTransport`) and
  hands it every message that came, in order (`iCoopGhostTake`, then `iGhostCoopReceive`);
  `iCoopMenuFrame` does the same at the title, so a player who stays there does not leave the
  partner's messages unacknowledged. Both then call `iGhostCoopIdle`, which sends the host's MODE
  when it is due.
- The sender queues one message for the I/O thread (`iCoopGhostSend`): FALSE with no session or a
  full window, and the exchange tries again next frame.
- On the wire each message is a `GHOST` (type 17, either side) of its own: its number, how far the
  partner's came, then the message. The I/O thread sends it in a datagram of its own, again after
  250 ms, then 500 ms, 1 s and every 2 s (the wait goes back to 250 ms whenever an acknowledgement
  moves on) until the partner's acknowledgement covers it, at most 16 on their way and 120
  datagrams a second; the receiver takes only the next number (later ones come again) and keeps at most 32 for
  the game thread. An acknowledgement alone goes out within 20 ms. So messages arrive whole, in
  order and once, as the exchange needs.
- The parser takes a `GHOST` only when its body is one the exchange's own decoders take (BEST,
  WANT, PART or MODE at its exact size, every field in range: `iNetGhost.cpp`); anything else is a
  protocol violation, counted like any other. A 0.9.9 co-op build of protocol 13 and this one
  refuse each other at the handshake.
- A guest's **Co-op ghost** row is greyed from the moment it joins: "The host's" until the host's
  MODE has come, then the host's choice (`iGhostCoopHostChoice`); it is the guest's own again once
  it leaves. The host sends MODE at the start of every session and whenever its choice changes,
  whether or not either player races with a ghost (a game with the ghost off takes MODE and nothing
  else).
- The exchange's clock (its send rate, the 5 s between WANTs, the 30 s a stopped transfer waits)
  is the port's monotonic clock (`iTimeGet`), not a sum of each frame's rounded milliseconds, so a
  transfer takes the same time at 30, 60 or 120 frames a second. The race itself is on game
  time.

Without a session nothing is sent and each player sees their own ghost.

**The messages** (`iGhostNet.h`; little-endian, first byte the type):

| Message | From | Body | When |
|---|---|---|---|
| BEST (1) | both | scene u32, task u8, flags u8 (has a ghost; from the host; the host's "My own"; an answer), time f32, size u32, crc u32: 19 bytes | at each challenge start, after a new best, after the saved ghosts are deleted ("none"), and when the host's choice changes; and once as the answer to each BEST from the partner (an answer is not answered) |
| WANT (2) | both | scene, task, crc: 10 bytes | the partner is faster (or this side has no best) and Fastest player is the session's choice; again at most every 5 s while nothing comes |
| PART (3) | both | scene, task, crc, offset u32 (a multiple of 960), length u16, then the bytes: at most 976 bytes | answering a WANT for a ghost this side announced (the last 8 challenges are held), one transfer at a time |
| MODE (4) | host | flags u8 (bit 0: the host's "My own"; no other bit): 2 bytes | at the start of every session and whenever the host's Co-op ghost changes, the ghost on or off; a host drops one |

**Limits.** Every message is decoded strictly (exact size, reserved flags zero, the task 1-5, the
time finite and 0-3600 s, the size 48 bytes to the 253 KB cap; whatever decodes encodes back to the
same bytes). A WANT is answered only for a ghost this side announced and still holds (its last 8
challenges), one transfer at a time (the others wait their turn), at most three times per ghost per
session. Parts are sent at most 64 KB a second (16 KB
bursts), eight a frame. A part is taken only for a ghost that was asked for, at its exact offset
and length, once; parts that stop for 30 s are thrown away and asked for again (only a new part
counts: copies of one already here do not keep a transfer alive). The finished ghost
must decode (`iGhost::Decode`) and match the scene, task and CRC announced; one that does not is
dropped and not asked for again. The partner's bests are kept for at most 40 challenges, and only
for the seven levels with a ghost (a BEST for any other level is dropped, so the partner cannot fill
the 40 places). Bad input
is counted and dropped, never a crash.

**Tests of the co-op side:** `tssm_nettest` (the `GHOST` message: every kind of body, each
malformed one refused by the body check and the parser, 100,000 random bodies taken only when
canonical, the link's window, acknowledgement and resend, and 600 messages each way in order over a
loopback that loses 30% and reorders; the fuzz target reaches it), and `tools/coop_test.py
--variant ghost` (two copies in BB01, each with its own best of the time race beside slot A1;
`--ghost-faster`, `--ghost-start`, `--ghost-mode`): with Fastest player the slower side draws "the
partner's best" and the faster "this player's", each settled before the player has control and
never changed after; with the host's My own each draws its own, the guest's own setting aside.

Two-copy runs on v099-dev fa8f2162 (2026-12-04, x64, co-op version d1b84ed1), each copy with a
best of BB01's time race of its own (15.002 s and 15.020 s, both driven; and once 9.001 s against
15.020 s): the joiner faster, both starting, 12/12 (the host draws "the partner's best (15.002 s)"
0.267 s into the countdown, the joiner its own); the host faster 12/12 (the joiner draws the host's
from the start); the host's My own 12/12 (each its own, though the joiner's own setting says
Fastest player); only the host starting 11/11 and only the joiner starting 11/11 (the one that
started draws the other's faster ghost, the other draws nothing); the GameCube files 12/12; the
9.001 s pair 12/12. No message was dropped in any run. The captures 7 s into the race show the
see-through Patty Wagon about 25 units ahead of the car on the side that draws the partner's.

Both players' levels must be the same challenge for the ghost to make sense; a partner's ghost for
another challenge is kept (for 40) but only drawn in its own.

## Tests

- `tssm_ghosttest`: rotations; the recorder at 30, 60, 120 and 144 frames a second; the blob's round
  trip; every cut-short length and every flipped byte refused; 20,000 mutations with the CRC made
  good (refused, or decoded and canonical); 5,000 random blobs refused; the pose between samples and
  across a cut; the co-op choice; the messages (strict, 100,000 random ones canonical); a host and a
  guest exchanging bests and a ghost through a loopback within the rate limit; a ghost that does
  not decode; 200,000 random messages into an exchange.
- `tssm_tweaktest`: `[ghost] time_trial` and `coop` in the table, written, read, changed, saved.
- Scripted runs (`TSSM_TEST_SEND`, `TSSM_TEST_KEYS`), with two test switches of the ghost's own:
  - `TSSM_TEST_GHOSTLOG=<n>`: every n frames while a challenge runs or its ghost is shown, a log
    line: the clock, whether it is racing, the samples so far, the player's position, the ghost's
    position, whose ghost, whether it was drawn that frame, how many parts, its alpha and whether
    the depth pass ran. The start, the finish and the files read and written are always logged.
  - `TSSM_TEST_GHOSTSLOT=A1`: a run that boots straight into a level (no save loaded) keeps its
    ghosts beside that slot, so the next run reads them.

### What the scripted runs showed (2026-12-03, x64)

Each run boots the level (BOOT), starts the challenge with `TSSM_TEST_SEND` (or, in DE02, by
accepting Mindy's talk with the space key), drives with `TSSM_TEST_KEYS` and finishes it by sending
the level's own end script; runs sharing a save folder share `TSSM_TEST_GHOSTSLOT=A1`.

| Run | Result |
|---|---|
| BB01 task 2, Xbox files, 60 fps, first finish | 16.668 s on the clock, 335 samples, a 10,122-byte file beside A1 |
| the same, a second later on the gas, finished sooner | the first run drawn a second ahead; at every logged clock its position is the first run's, within 0.014 units; 15.001 s, the new best |
| 120 fps, two seconds later on the gas | the 15.001 s ghost drawn ahead, within 0.096 units of the recorded path; 16.762 s, the best stays |
| GameCube files, the Xbox files' ghost | drawn ahead, within 0.98 units; the best stays |
| the setting off | no ghost line in the log, no file read or written, nothing drawn |
| DE02 task 1 (SpongePat sliding), accepted in Mindy's talk, twice | 23.755 s, then 22.087 s with steering: the first run drawn (three parts, the tube included), its fall and respawn kept as a cut |
| Direct3D 11, OpenGL 3, Direct3D 9 fixed | the same see-through car as Direct3D 9's shader path |

The same runs on the final build (554685ea): 16.835 s then 15.002 s at 60 fps (the ghost within
0.16 units of the recorded path), 120 fps within 0.32 units, GameCube files within 0.59 units;
DE02's time race (task 2) 15.086 s then 13.486 s, every logged position on the path except the one
logged across the fall's respawn (a cut, which the ghost does not blend across); DE02 task 1
23.837 s then 22.110 s; the setting off left no ghost line and no file. Two more:

| Run | Result |
|---|---|
| BB01 task 2 finished by the level's own `RACE_2_WIN_TRIG`: the car put through the course's gates into it (`TSSM_TEST_PLACE`), nothing sent at the end | 9.112 s, the new best; the second run, a second later, drew it and finished in 10.103 s (the best stays) |
| SC02 task 3 started after SpongeBob had slid off the course | a life lost within a second (the death scene); the reset ran neither the start nor the continue script, so the run was dropped and nothing was written |

Again on the build after the review's fix pass (17b021dc, 2026-12-04; the finish injected except
where the table says otherwise):

| Run | Result |
|---|---|
| BB01 task 2, Xbox files, 60 fps | 16.668 s, then 15.020 s drawing the first run (within 0.20 units of its path) |
| the same at 120 fps | the 15.020 s ghost drawn ahead within 0.13 units; 16.757 s, the best stays |
| GameCube files, 60 fps and 120 fps, the Xbox files' ghost | within 0.69 and 0.68 units; the best stays |
| the setting off | no ghost line, no file |
| DE02 task 2 (sliding) | 15.002 s, then 13.335 s drawing the first run within 0.03 units |
| BB01 task 2 finished by its own `RACE_2_WIN_TRIG` (nothing sent at the end), twice | 9.001 s, the new best; then 10.001 s drawing it, the best stays |
| SC02 task 3 (the ring race), no key pressed | a life lost; the run dropped, nothing written |
