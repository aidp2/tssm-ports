# Challenge options

Enhancements > **Challenges** (`[rings]` and `[time]` in `config.ini`): five options for Mindy's
challenges and the ring challenges. Each is off by default, and with all of them off the challenges
are exactly the original's. Code: `src/SB/Core/pc/iChallenges.cpp` (the game side) and
`iChallengeConfig.cpp` (settings, time text, records file); the game files call it under
`PLATFORM_PC` only, so the GameCube build is unchanged. Every platform gets them (the 3DS with short
labels). In co-op the host decides all five for both games (co-op protocol 13): they ride in the
`challenges` word of the host's `iCheatsShared` record, and a joiner reads the host's through the
same five readers (`iChallengeNextRings` and the rest) while it follows the host. Its own rows show
the host's, greyed, under a line saying so, and its own settings are back when the session ends.
A joiner never writes the records file beside its own save slot and never hands out a held Macho
Time token: the host's game keeps the best times and gives the tokens.

## The ring challenges

Ten levels have a ring controller (`zRingControl`): Mindy's ring challenge (task 3) in the Patty Wagon
levels (BB01, GG02, PT02, TT02) and the sliding levels (DE02, SC02, TR01), and the Sonic Wave Guitar's
ring challenges in BB03, JK01 and TT01. Each ring has its own time from the moment it becomes the one
to pass; when it runs out the challenge fails (`zRing::Update`, `zRingControl::Update`).

### Rings shown at once (`rings.next_rings`, a slider from 1 to 5)

The controller could always show up to five rings (`numNextRingsToShow`), but every level's asset
says 1. The setting raises it when a ring challenge starts (`zRingControl::Reset` and the
`RingChallengeStart` event).

**Why 5 is the most.** `zRingControl` has five ring model instances (`modelInstances[5]`): ring
`activeRing + i` is drawn with instance `i` (`ShowNextRings`, `Render`), so a sixth ring would read
past the array. The game clamps the asset's own count to 5 for the same reason
(`zRingControl::Reset`). Nothing else caps it: the ring list holds 200 rings (the largest level, GG02,
has 113); the rings go into the model buckets as linked lists with no fixed size (`xModelBucket_Add`);
and the particle tank's bubbles are shared out by `CalculateBubbleOffsets`, which asks how many are
free (`zParPTankBubblesAvailable`) before it fills a ring's bubbles, so more rings shown at once only
means fewer bubbles each, never too many. A hand-typed `next_rings` above 5 in `config.ini` is used
as 5.

**The bubble arrays.** All rings share one pair of bubble arrays (`zRing::bubblePos[300]`/`bubbleVel`),
filled in world space when a ring is first shown. With more than one ring shown the last one shown
fills them, so the active ring's warning bubbles and the burst when it is passed would come out at the
last ring ahead. The fix (`iRingsAfterShow`): when the active ring changes, its offsets are worked out
again, and its model instance gets the normal colour back (the instance may still carry the red of the
ring before). The rings after it are drawn darker, a little more each (colour times 0.6, 0.5, 0.42,
0.36; the ring model is drawn opaque, so a lower alpha does not show) so the one to pass stands out.
With the setting at 1 none of this runs.

### Rings never run out (`rings.no_time_limit`)

`zRing::Update` returns at once, so the active ring stays in its running state: it never turns red
and never runs out. In a Sonic Wave ring challenge the wave's own life (6 seconds, renewed at each
ring) is renewed every frame, since that is the time limit there; the wave can still crash. A clock
counts the challenge's time from the run event to the last ring; it is drawn in a copy of the level's
own race timer box (the Mindy levels' `RACE_VICTORYTIME_TEXTBOX`), with the best time below it in a
copy of `RACE_YOURTIME_TEXTBOX`, and as plain text where a level has no such boxes (the Sonic Wave
levels). At the last ring the time stays on screen for 8 seconds with the best, or "New best!".

### Ring checkpoints (`rings.checkpoints`)

The owner's rule: the checkpoints are where the game already puts them in that level's other
challenges. The sliding levels follow it exactly. The Patty Wagon levels' other challenges have no
checkpoints, so there the lap triggers stand in (below); whether the owner wants that or no
checkpoints at all in those levels is an open question.

- **Sliding levels.** The time challenges and the main race use the checkpoint triggers of
  `CHECKPOINT_TRIG_GRP` (`Set Check Point` to a `CHECKPOINT_PTR_nn`, with the flag's fireworks). The
  ring challenge's own start script switches that group off and puts the checkpoint back at
  `START_POINTER`, and a death (a missed ring sends `OutOfBounds`) reruns that script from the start.
  With the option on, the group is switched back on when the rings run (less the triggers already
  passed), each trigger passed records the ring to pass, and the start script's
  `Set Check Point START_POINTER` (the store back to where the level's checkpoint was before the
  first ring checkpoint) is skipped while a checkpoint is held (`zDispatcher.cpp`); any other store
  goes ahead, and a trigger is only looked at while the rings run. The death then puts SpongeBob
  and Patrick at the flag as in the other challenges, and the restart begins at the recorded ring.
- **Patty Wagon levels.** Their other challenges have no checkpoints: a failure always restarts the
  level. The only points of the course are the six lap triggers (`LAPCOUNTER_TRIG_01..06`), which
  count the laps of every challenge, so those are the checkpoints. When the car goes through one, its
  place and heading become the level's checkpoint (`zSceneStoreCheckPoint`, as a sliding trigger
  does), with the ring to pass, which lap trigger it was and the ring challenge's lap counter. A failed ring or a wreck restarts the level as before (the fail script, the 3-2-1), but
  the car is at the lap trigger, the next lap trigger is on, and the lap counter is counted down to
  where it was (by its own decrement events, so what the levels hang on counts happens again: GG02's
  gate at 11, TT02's propeller at 6).
- A checkpoint is only taken while the ring to pass is still ahead of it, so a restart never leaves a
  ring behind.
- **The clock is not put back.** A restart goes on with the time taken so far (the clock stops from
  the failure to the restart's run event), so a time with restarts is the time really spent on the
  rings and a best time cannot be stitched together from checkpoint restarts.
- **The end.** When the challenge is won, or left unfinished for another of Mindy's challenges (her
  talk starts, or a race timer runs, while the rings are not running), the level's checkpoint is put
  back to what it was, so the next challenge restarts where it always did, and in the sliding levels
  the checkpoint triggers are switched off again, as the ring challenge's start script left them.
- **Extra time for the first ring after a restart.** Each ring's time runs from the moment it becomes
  the one to pass, and the level sets it for arriving at speed from the ring before. After a restart
  that moment is the challenge's run event, with the player standing at the checkpoint, so that ring
  gets extra time on top of its own; once it is passed (or the run fails) it has its own time again.
  The amounts were measured with the `rs_*` runs of `tools/challenge_runs.py` (below): the time from
  the run event until the player moves, plus the time lost getting up to speed, against going through
  the checkpoint at speed.
  - **Patty Wagon: 2 seconds.** The car moves at the run event (the 3-2-1 comes before it) and, with
    accelerate held, closes on its top speed of 25 units/s exponentially (`zCar::CarUpdate`: a push of
    0.6 × (1 − speed/25) a step), with a time constant of 0.7 s, which is the whole time lost: 0.69 s
    measured in BB01, 0.75 s in TT02. Half a second more for a player who presses accelerate at the
    "Go" rather than before it, and the rest to spare.
  - **Sliding: 4 seconds.** After the respawn at the flag the slide does not move for 1.5 s after the
    run event, then takes about 4 s to reach its 13 to 14 units/s: 2.52 s lost in DE02, 2.56 s in SC02,
    2.36 s in TR01. Rounded up with more than a second to spare.

  For example BB01's ring 8 has 7 s, 9 s after a restart; DE02's ring 4 has 5 s, 9 s after a
  restart. The amounts are seconds of the game's own clock, so they are the same at 30, 60 or 120
  frames a second.
- **Sonic Wave rings: none.** BB03, JK01 and TT01 have checkpoints only for walking through the level;
  in the ring challenge SpongeBob stands on the pad and steers the wave, and a wave can only start
  from him. The retry is already the pad.

The checkpoint lives only while the level is loaded; leaving the level starts the ring challenge from
the start again.

## The time challenges

### Show both times (`time.show_both`)

Tasks 2 (Time Challenge) and 4 (Macho Time Challenge) show two boxes: the time to beat
(`{racetimer:TIMERACE_TIMER.VictoryTime}` or `MANTIME_TIMER`'s) and the clock. With the option on a
third box below them shows the other challenge's time, "Macho 3:00" in the Time Challenge and "Regular
4:00" in Macho Time (BB01's). Which challenge is on is read from the text in the first box.

### Both tokens from one run (`time.both_tokens`)

In all seven levels tasks 2 and 4 use one course and one finish line (Patty Wagon: `RACE_2_WIN_TRIG`
and `RACE_4_WIN_TRIG` are at the same place; sliding: `RACE_2_WIN_TRIG_W` and `RACE_4_WIN_TRIG_W` within
a unit of each other, and the timers go on through deaths in both), so the option works in the Patty
Wagon and the sliding levels alike. When the Time Challenge's timer stops at a win (`zRaceTimer` Stop;
a win is a time under its own victory time) under `MANTIME_TIMER`'s victory time, Macho Time is marked
won in the slot's records file and a line says so.

The owner's default for a Ring Challenge not yet done (decision 6): Macho Time's token is held, keeping
Mindy's order of tasks (2, 3, 4). When Macho Time would start (`ztaskbox::start_talk` on
`MINDY_4_MANTIME_TASKBOX`, whether after the ring challenge or on coming back to the level), the box is
set to success first, so Mindy says "You did it!" and her success signal runs the task's own end
script: the token, the counters, the autosave. Nothing else is given early.

The mark stays until a level starts with Macho Time's task done (the game's progress then has the
token): the box completes a few seconds before the token's pickup and the autosave, so a quit in
between gives the token again next time. A first Time Challenge win that does not earn Macho Time
(or is won with the option off) clears a mark left from an earlier game in the same slot; a replay
of a Time Challenge already done leaves it. Deleting the slot, restoring a backup into it or
importing a save into it removes the records file (`iSaveStore.cpp`), so a mark never passes to
another game.

## The records file

`SpongeBobMovieNN.challenges` beside the save slot in use (`docs/SAVES.md`): text, one `[SCENE]` block
per level with `ring_best = seconds` and `macho_held = 1`. Not part of the save and never exported.
The game's own saves keep it; deleting the slot, restoring a backup or importing a save into it
removes it, and a copy held in memory is read again then and at each level load. It is written to
a temporary file and renamed over the old one in one step (`iHostRenameReplace`). Without a slot
(a level started from `boot`) the records stay in memory.

## Testing

`tools/challenge_runs.py` boots the levels and drives the options with `TSSM_TEST_CHALLENGE`
(`task:<n>`, `ring`, `goto:<name>`, `after:<name>`, `fail`, `spongebob`, `slot:<folder>:<game>`) and checks the state
`TSSM_TEST_CHALLENGELOG` logs (`src/SB/Core/pc/iTestEvents.h`), which includes the player's speed
along the ground, the ring's time and the Sonic Wave's own time. `tssm_tweaktest` checks the settings,
the time text and the records file; `save_selftest` that the game's own saves keep a slot's
records file and that an import over the slot, a restore and a delete remove it.

The `slot_*` runs use a real slot: `--fixture-save` is copied into slot A1 and `slot:0:0` puts it
in use as the load screen does. `slot_win` wins the Time Challenge under Macho Time's time, which
writes `SpongeBobMovie01.challenges` beside it; `slot_token` starts the game again on that save
folder, reads the mark back from the file, gets Macho Time's token from Mindy, and then the game's
own `--delete-save A1` removes the file with the save.

The `rs_*` runs are the restart measurement: in BB01, TT02, DE02, SC02 and TR01 the ring right after
the level's first checkpoint becomes the one to pass (`after:`), the player is put through the
checkpoint (`goto:`), the ring fails (`fail`), and after the restart the Patty Wagon is driven with A
held (the slides need no input). `measure()` reads the time lost from the logged speeds; the run
passes when the extra time covers it. GG02 is left out (its first lap trigger is at the start line,
by ring 1, and the car put there drops off the road), and PT02 too: there the scripted jump to
Mindy's ring challenge talk (`task:3`) stops the game in her talk.
