#ifndef ITESTEVENTS_H
#define ITESTEVENTS_H

#include <types.h>

// PC-only debug events for unattended runs: things a test wants to happen at a
// given frame that no button press can ask for. Compiled with the game units
// (tssm_game), because it calls game code; iCapture.cpp's frame hook calls it.
//
//   TSSM_TEST_WARP=<list>   screen warps (xScreenWarp::emit) at the player, a
//                           comma-separated list of
//                           "frame:type[:radius[:seconds[:intensity]]]".
//                           type is warble, lens, ripple, shockwave, heat or
//                           static; radius in world units (4 by default, the
//                           player's shockwave), seconds 1 and intensity 1 by
//                           default. Each is logged ("tssm: test: ...").
//
//   TSSM_TEST_PLACE=<list>  puts the player down at a given frame, a
//                           comma-separated list of "frame:x:y:z[:yaw]" (world
//                           units; yaw in degrees, 0 faces +z, 90 faces +x), as
//                           the game's checkpoint restore does (frame, model
//                           matrix, camera). For reaching a spot no button
//                           script can walk to; logged with where the player
//                           was.
//
//   TSSM_TEST_SCENE=<frame>:<SCEN>
//                           goes to another level (four letters and digits,
//                           like DE01) at that frame, through a portal of its
//                           own as the game's soak test does, whatever the save
//                           has unlocked. For tools/coop_test.py's following
//                           test. Waits for plain play (no pause, task or save
//                           screen): asked for while the game is paused, the
//                           level change would never start.
//
//   TSSM_TEST_KILL=<frame>:<radius>
//                           defeats the nearest living enemy within radius of
//                           the player at that frame, through the game's own
//                           damage (an instant kill), so its death plays out.
//                           For tools/coop_test.py.
//
//   TSSM_TEST_PLACE_ON=<frame>:<id>[:<dy>[:<yaw>]]
//                           puts the player on top of the entity with that asset
//                           ID (hex) at that frame, wherever it is then: above
//                           the middle of its bound, dy units over its top (1 by
//                           default), as TSSM_TEST_PLACE does. For
//                           tools/coop_test.py's riding test.
//
//   TSSM_TEST_COOP_GO=<frame>
//                           at that frame, what the Co-op tab's "Go to the
//                           host's level" button does (iCoopGoToHost). For
//                           tools/coop_test.py, with following off.
//
//   TSSM_TEST_AUTOSAVE=<frame>[,<frame>...]
//                           at each frame (at most 4), the game's own autosave
//                           as a token pickup asks for it, into the first save
//                           slot when none was picked. Logged, with whether the
//                           slot was kept (saved). For tools/coop_test.py's
//                           check that a co-op guest's game does not save.
//
//   TSSM_TEST_STALL=<frame>:<seconds>[,<frame>:<seconds>...]
//                           at each frame (at most 4), the game thread sleeps
//                           that long (0.05 to 120 s), as when its window is
//                           held or dragged: nothing of the game runs, while
//                           co-op's I/O thread goes on. Logged before and
//                           after, with the clock co-op's logs use. For
//                           tools/coop_test.py's stall variants
//                           (docs/MULTIPLAYER.md 5.11).
//
//   TSSM_TEST_SAVE=<frame>  at that frame, the save screen as the pause menu
//                           opens it, saving straight into the first slot of
//                           the first folder (as if the player had picked
//                           them); the game's own prompts follow. Logged, and
//                           again when the game is back in play. For
//                           tools/coop_test.py's check that a co-op guest's
//                           save by hand is refused (docs/MULTIPLAYER.md 7.6).
//
//   TSSM_TEST_QUIT=<frame>  at that frame, the game is left for the title
//                           menu as the pause menu's quit leaves it (the
//                           game's own exit event). Logged. For
//                           tools/coop_test.py's title variant (co-op's
//                           review of M4: the title draws nothing of the
//                           last level's partner).
//
//   TSSM_TEST_EVENT=<frame>:<id>:<what>[,...]
//                           at that frame, the game's own event to the level's
//                           object with that asset ID (hex): teleport (a
//                           portal, as walking into it), cutscene (a cutscene
//                           manager's start, as a trigger sends it), run (a
//                           camera fly-through's) or scare (an enemy waiting
//                           to pop out does, as its trigger tells it: PT01's
//                           Mervyns for tools/gameplay_runs.py), or movieN
//                           (PlayMovie with movie N to a dispatcher, as a
//                           level's script sends it). For
//                           tools/coop_test.py's level change and cutscene
//                           tests (docs/MULTIPLAYER.md 7).
//                           A teleport waits for plain play, as TSSM_TEST_SCENE
//                           does (a portal can only be walked into then).
//
//   TSSM_TEST_PLACE_CAMERA=reset
//                           also puts the camera behind the placed player, as
//                           the game's same-level teleport does (zCamReset);
//                           without it a long move can leave the camera behind.
//
//   TSSM_TEST_HOLD=<a>-<b>[,<a>-<b>...]
//                           from frame a to b (up to four ranges), puts the player
//                           (and camera) back at the latest TSSM_TEST_PLACE spot
//                           every frame.
//
//   TSSM_TEST_POWERUP=<frame>:<level>
//                           sets every move's power-up to level at that frame.
//
//   TSSM_TEST_MP=<list>     adds manliness points at given frames, a
//                           comma-separated list of "frame:points", through
//                           the game's own zRewardsMgr::IncManlinessPoints
//                           (so upgrade points and the HUD follow). Logged.
//
//   TSSM_TEST_FACE=<first>-<last>/<every>:<id>:<dist>
//                           every `every` frames from first to last, puts the
//                           player dist units from the entity with that asset ID
//                           (hex; an enemy too), on the player's side of it and
//                           facing it, so a scripted attack reaches an enemy that
//                           moves (tools/coop_test.py's fight).
//
//   TSSM_TEST_HEALTH=<frame>:<n> or token+<ms>:<n>
//                           sets health at that frame or that many milliseconds
//                           after this player's first token gain. Zero defeats
//                           the player through the usual kill event.
//
//   TSSM_TEST_CAMLOG=<n>    every n frames, logs the camera's position and
//                           whether a level fly-through is playing ("tssm: test:
//                           frame 120: camera at (x, y, z), fly-through on"),
//                           for tools/regress.py's fly-through check.
//
//   TSSM_TEST_CARLOG=<a>-<b>
//                           from frame a to b, logs the Patty Wagon every frame
//                           ("tssm: test: frame 1500: car dt 0.008333 share
//                           0.5000 at (x, y, z) vel (x, y, z)"): the frame's
//                           measured time, its step share (zCar.cpp) and the
//                           car, for the car's frame-rate checks.
//
//   TSSM_TEST_PLAYERLOG=<a>-<b>
//                           from frame a to b, logs the player every frame
//                           ("tssm: test: frame 700: player at (x, y, z) vel y
//                           1.25 jump 2 anim Melee01"): for the checks of
//                           Enhancements > Gameplay changes (iPlayerMoves.h).
//
//   TSSM_TEST_BOWLLOG=<a>-<b>
//                           from frame a to b, logs the SpongeBowl's balls every
//                           frame ("tssm: test: frame 700: bowl rolling 2 older 1
//                           released 5 hits 3 farthest 21.40 power 1.425
//                           deflects 0 any 2"; once, the balls' asset flags): the balls
//                           rolling (the scene's and the older ones of "Multiple
//                           bowling balls"), the older ones not over yet (their
//                           zaps and explosion included), the bowls released and
//                           the things the balls hit so far, the farthest rolling
//                           ball from the player, the last bowl's power (1 to
//                           1.85 with the game's files) and the times Mervyn or a
//                           Spinner deflected an older ball and any ball (frames
//                           of Mervyn's push), and the times the button set the
//                           upgraded ball off ("setoff 4"), for the SpongeBowl
//                           options' checks.
//
//   TSSM_TEST_BOWL_GATE=<n> TSSM_TEST_SCENE and TSSM_TEST_HEALTH, when due, wait
//                           until n of the SpongeBowl's balls are rolling (10 s
//                           at most; logged when they go): the runs that change
//                           the level or defeat SpongeBob with balls out.
//
//   TSSM_TEST_BOWL_NOCOPY=1 "Multiple bowling balls" can make no copy of a ball,
//                           as with no memory left (zEntPlayer.cpp's
//                           PcBowlSpare): the check that a bowl then does not
//                           start while a ball is out.
//
//   TSSM_TEST_SPOTLOG=<n>   every n frames, logs the scene's spotlights ("tssm:
//                           test: frame 300: spotlights 12 on of 12, 9 drawn,
//                           1 flares, camera inside 1, nearest beam -0.80;
//                           715F7AAB+ ..."): how many are on, how many of those
//                           are in view, how many of those have a lamp flare
//                           that shows with spotlights = xbox (the lamp faces
//                           the camera), in how many beams the camera is
//                           (zSpotlight's light volume "inside"), how far the
//                           camera is outside the side of the nearest beam
//                           (below 0: inside), and the IDs of the lights that
//                           are on, "+" after one the camera is inside. For the
//                           spotlight checks of [extras] spotlights
//                           (docs/EXTRAS.md, tools/regress.py). Also, when it
//                           changes, how many cone colours the Xbox light
//                           volumes keep ("light volumes: 3 cone colours
//                           kept"), which a new level starts again.
//
//   TSSM_TEST_CROWDLOG=<n>  every n frames, logs the scene's crowd objects (the
//                           Xbox's skinned crowd models) and how many of them
//                           moved on in their idle cycle since the line before
//                           ("tssm: test: frame 2040: crowd 22 objects, speed
//                           1.00, 22 moved since frame 1980"): the crowd check
//                           of [extras] crowds where the camera is not still
//                           enough to compare frames (BB01).
//
//   TSSM_TEST_LOOKLOG=1     with each TSSM_TEST_CAMLOG line, a second one with the
//                           on-foot camera's angles and whether the mouse is
//                           steering it ("tssm: test: frame 2310: look orbit
//                           5.9350 yaw 2.7935 pitch 0.1745 at (...) right (...)
//                           mouse steering"), for the mouse look checks.
//
//   TSSM_TEST_MOUSE=<list>  a mouse of the test's own, in place of the real one
//                           for the whole run (iMouseLook.h): a comma-separated
//                           list of
//                             frame:move:dx:dy[/frames]  counts moved, in each of
//                                                        that many frames (1)
//                             frame:at:x:y               the menu pointer put at
//                                                        x, y of the menus' 640
//                                                        by 480
//                             frame:click, frame:rclick  a left or right press
//                             frame:wheel:n              a notch up (n above 0)
//                                                        or down
//                             frame:esc                  the Escape key going
//                                                        down, for the pointer
//                                                        (what it is bound to
//                                                        is TSSM_INPUT's)
//                           The log then says who has the pointer as the real
//                           mouse's does ("tssm: mouse: free (Escape)"); the
//                           real pointer is not touched.
//                           It works beside TSSM_INPUT's scripted controller.
//
//   TSSM_TEST_KEYS=<list>   a keyboard of the test's own, in place of the real
//                           one from the first frame (iPadKeyboard.h): entries
//                           "frame:key[+key...][/frames]", comma separated, e.g.
//                           "300:space/4,700:tab". Each holds its keys from that
//                           frame for the given number of frames (6 when not
//                           given), as TSSM_INPUT does. Key names are config.ini's
//                           [keyboard] names (tab, space, escape, c, w, mouse1,
//                           ...). The keys go through the [keyboard] bindings
//                           and everything after them, as real keys do, whether
//                           or not the window has the focus; the real keyboard
//                           and mouse are not read. Leave TSSM_INPUT unset: a
//                           scripted controller ignores the keyboard.
//
//   TSSM_TEST_UILOG=<n>     every n frames, logs the menu widgets a pointer could
//                           mean (iMenuMouse.h): each one's name, rectangle,
//                           state, text and pad links, which are items of a list
//                           or hints, and what the pointer is on.
//
//   TSSM_TEST_CHEAT=<list>  asks for cheats at given frames as the Cheats tab does, a
//                           comma-separated list of "frame:what" (iCheats.h,
//                           docs/CHEATS.md): code:<id>, extra:<word>, refill,
//                           port:<key>:on|off, port:alloff, hit:<n> (a hit of n
//                           health units), host:... (a co-op host's state) and
//                           release.
//
//   TSSM_TEST_CHALLENGE=<list>
//                           Enhancements > Challenges' checks (iChallenges.h,
//                           tools/challenge_runs.py), a comma-separated list of
//                           "frame:what": task:<n> (Mindy's tasks before n done, her
//                           talk for task n started), ring (the player put through
//                           the ring to pass, over two frames), goto:<name> (the
//                           player put at a scene object's place, facing the ring to
//                           pass), after:<name> (the ring right after a scene object
//                           made the one to pass, those before it passed), fail (the
//                           running ring challenge failed, as a ring running out does),
//                           spongebob (the player made SpongeBob) and
//                           slot:<folder>:<game> (that save slot in use, as the load
//                           screen leaves it: the records file goes beside it).
//
//   TSSM_TEST_CHALLENGELOG=<n>
//                           every n frames, logs the ring control, the ring to pass,
//                           the clock and checkpoint, the lap triggers and counter,
//                           Mindy's tasks, the race timers, the level's records and
//                           the token count.
//
//   TSSM_TEST_CHEATLOG=<n>  every n frames, logs the cheats' state: the game's cheat
//                           word, points multiplier, health, moves, the developers'
//                           switches, the Extras items that are on, the task
//                           counters and the port's cheats in force.
//
//   TSSM_TEST_REPLAY=<list> the pause menu's task select (iReplay.h), a comma-
//                           separated list of "frame:world:task" (1-based, as the
//                           menu sends them): Warp Set World, Warp Set Task and
//                           Warp Go to PAUSE STATE DISP, as the Transport screen
//                           does. Logged.
//
//   TSSM_TEST_REPLAYLOG=<n> logs what replay.tasks looks at even with it off: the
//                           world's task counters at each warp, and Mindy's task
//                           boxes (state, which box the chain reaches) and the
//                           level's start dispatchers after each scene load; with
//                           n above 1 also every n frames, with the token, point
//                           and chest counts.
//
//   TSSM_TEST_HUDLOG=<n>    every n frames, logs the HUD widgets drawn
//                           (iHudAnchor.h): each one's name, the rectangle it
//                           was authored at and is at now (640x480 units), the
//                           edges it belongs to and where its top left corner
//                           lands on the screen in pixels ("tssm: test: frame
//                           1900: hud 5A1D6F0E 'HUD_FONT_NITRO' authored 520 405
//                           30 36 now 520 405 30 36 right bottom at pixel 902.5
//                           607.5").
//
//   TSSM_TEST_CRASH=<frame> a write through a null pointer at that frame (a
//                           number above 1), for the crash handler, crash.log
//                           and the log. Any other value crashes at startup,
//                           before main (tssm_main.cpp).
//
//   TSSM_TEST_CLOSE=<frame> asks the window to close at that frame, as the
//                           window's close button, the overlay's Quit and
//                           the 3DS's HOME menu Close do (iWindowRequestClose).
//
//   TSSM_TEST_CHAIN=<id>,<id>,...[@frames]
//                           a run through the levels in turn, the first being
//                           TSSM_BOOT's: each is played for `frames` frames
//                           (450 by default) of play, a cutscene being
//                           skipped with Y and not counted, then left by a
//                           portal to the next, as the 3DS spike does, and
//                           the game exits after the last. Needs TSSM_INPUT
//                           (a script that presses nothing will do): while
//                           leaving, B and Y are tapped to end a cutscene or
//                           a menu. Logs each
//                           level's load ("tssm: test: chain 2/8: BB02 up at
//                           frame 900, 9.81 s after the switch; C heap ...")
//                           and play (frames a second; the C heap in use, what
//                           malloc holds from the system, and the most in use
//                           at the frames read since the switch, where the
//                           host says: iHostHeapStats). A load is one frame
//                           to those reads, so on the 3DS and the Switch the
//                           chain has malloc keep the top of its heap
//                           (M_TRIM_THRESHOLD): there "obtained" is the most
//                           it has held at any moment, loads included.
//                           MNUS in the list is the title screen: reached as
//                           the game's own quit to it, played as a level is,
//                           and left by a portal to the next, as its menu
//                           leaves. Up to 40 entries.
// A level load is one frame to all of the above, however many frames of the
// loading screen are shown in it, so the load has hooks of its own, read by
// iAsync.cpp:
//
//   TSSM_TEST_LOADLOG=1     one line per load ("tssm: load 1: 106.7 ms, 3 loading
//                           frames (0 skipped), 2.8 ms drawing them (longest 2.47
//                           ms), longest gap 66.2 ms ended by the load's end, 608
//                           pumps; frames by pump: start 1 file read 1 textures
//                           1"). 2 also logs every stretch of 5 ms or more in
//                           which the load gave the screen no chance of a frame.
//
//   TSSM_CAPTURE_LOAD=<n>   saves the first n loading frames of every load to
//                           TSSM_CAPTURE_DIR as load<load>_<frame>.png. The time
//                           the saving takes is not counted as the frame's, but
//                           it is part of the load's time and of the gaps
//                           TSSM_TEST_LOADLOG reports.
//
//   TSSM_TEST_LOADSLOW=<ms> a slow machine's load: every package step waits that
//                           long, asking for loading frames the way a long read
//                           does.
//
//   TSSM_TEST_LOADEVENT=<frame>:<what>
//                           at that loading frame of the first load, "mode"
//                           switches between windowed and borderless as Alt+Enter
//                           does, and "close" asks the window to close.
//
// Nothing happens unless a variable is set.

// Called once per presented frame by the capture hook (iCapture.cpp), with
// the frame's number (1 is the first frame presented).
void iTestEventsFrame(S32 frame);

#endif
