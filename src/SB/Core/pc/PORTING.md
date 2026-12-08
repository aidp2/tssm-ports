# `src/SB/Core/pc`: the PC platform layer, and where each file came from

This is the host counterpart of `src/SB/Core/gc`: the same `i*` interfaces the
game code calls, implemented for Windows (first), then Android arm64, Linux and
macOS. It lives only on the port branches, which are never merged into the
decompilation (`main`); the port branches take the decompilation in.

It is built from three sources:

- **treedome**, the BfBB PC port (CC0; its source is linked in the README's
  credits), branch `treedome`, commit `ae391db`. Its game-independent layer is taken as it stands, with the BfBB
  names renamed (`BFBB_` to `TSSM_` in environment switches and macros, `bfbb:`
  to `tssm:` in the log, the window title). `tools/pcimport.py` holds the rename
  table and the file list, and `tools/pcimport.py --check` re-derives every such
  file from a treedome checkout and names any that differ.
- **TSSM's own `src/SB/Core/gc`**, wherever a module has nothing GameCube in
  it. Those copies are byte-identical and their hashes are in `VERBATIM.txt`.
- **new code** for what is TSSM-only.

Reading the GameCube release's files follows the BfBB PC port (CC0), branch
`treedome` at `b74e3f3`, and its librw fork (MIT, librw's licence, in
`third_party/librw/LICENSE`): per-type byte swaps generated from
the struct layouts and checked against the Xbox twins over a whole disc,
GameCube native geometry and every texture level read in librw, a DSP-ADPCM
decoder, GameCube packages in mod folders and a game run from an extracted
GameCube disc. The approach and the librw readers are taken; TSSM's swap
tables and walkers, its file-level conversion, its FSB3 sound tables and the
rest are its own (`iGCSwap.h`, `iGCPackage.h`, `iSndGC.h`, `iSndDsp.h`).

The rules are treedome's (its `docs/PCPORT.md`), and the one that matters most:
**the GameCube build stays byte-identical.** Nothing in this directory is on
the GameCube include path, and an edit to shared source (`include/`,
`src/SB/Core/x`, `src/SB/Game`) goes in only once the GameCube build
(`configure.py`, `ninja`) still makes the DOL with the retail sha1.
Port-specific behaviour stays here wherever it can.

## How the build finds this layer

`CMakeLists.txt` puts these first on the include path, in this order:

    src/SB/Core/pc/compat   shadows: types.h, MSL and Dolphin paths, C library extras
    src/SB/Core/pc          the platform layer
    src/SB/Core/pc/rwsdk    the RenderWare headers with the PC layouts
    include, include/bink, include/inline, src/SB/Core/x, src/SB/Game

`include/rwsdk`, `src/SB/Core/gc`, MSL and the Dolphin SDK are never on it. A
game file's `#include "iTime.h"` therefore finds `pc/iTime.h`, and xWad1.cpp's
`#include "iCamera.cpp"` finds `pc/iCamera.cpp`.

The game code is compiled as the same 35 units the GameCube build compiles
(the wads and the standalone units, read out of `configure.py`), with
`SBPrefix.h` forced in first as the console's precompiled prefix is. The five
`SB/Core/gc` units of `configure.py` are replaced: `gc/iWad.cpp` by
`pc/iWad.cpp` (the same unity build, over the modules copied from gc), and
`iTRC`, `iException`, `iScrFX` and `iARAMTmp` by their files here.

### Bringing the mouse work into a console branch

The Android, Switch and 3DS branches carry their own source lists and their own
`iPadTouch.cpp`, so a merge of the mouse work conflicts there. What the
resolved branch must have:

- `CMakeLists.txt`: `iMouseLook.cpp` among the input sources (beside
  `iPadTouch.cpp`), and `iCameraOrbit.cpp` and `iMenuMouse.cpp` in `tssm_game`
  (beside `iTestEvents.cpp`). Without them the link fails.
- `iPadTouch.cpp`: the calls name their source, `iCameraLookSet(iCAMERALOOK_TOUCH,
  yaw, pitch)` and `iCameraLookSetActive(iCAMERALOOK_TOUCH, on)`; a drag right is
  a positive yaw (the sign flipped: the view turns right); and the finger has
  the camera from its first drag (`sCameraDragged`), not while the controls
  are only showing.
- A build with no SDL input uses `iPadHostNull.cpp`, whose mouse stand-ins are
  complete.

### Bringing the matrix particle tanks into a console branch

`rw/ptank.cpp` draws the tanks that carry a matrix per particle
(`instancePTankMatrices`: the Goofy Goober Token's coloured patches, sparks,
fire, explosions, decals, splash rings). The file is the same on every
platform and already in every source list, so a merge brings it with nothing
to resolve and no setting. What each branch should check afterwards:

- The patches show: collect a token (`tools/regress.py`'s `bb03_token` run
  does it on the PC with `TSSM_TEST_PLACE`).
- Frame cost where many such tanks are alive at once (a fight with sparks and
  explosions), on the 3DS above all: each live particle is four vertices
  written on the CPU every frame, and each tank is one more draw that used to
  be empty.
- With `[extras] glow = xbox` a tank that brightens also writes the glow
  mask, so the bloom round these particles grows; the 3DS keeps the GameCube
  look and is not affected.

### Bringing the steady frame time into a console branch

`zGameLoop` (`zGame.cpp`, under `PLATFORM_PC`) passes each frame's measured
time through `iWindowGameFrameTime` (`iWindow.h`), which gives a frame that
came on time the steady time of `iSteadyFrame.h` (`docs/PACING.md`). The
arithmetic is header-only, so no source list needs a new file. What the
resolved branch must have:

- A definition of `iWindowGameFrameTime` in its window file. Android and the
  Switch build `iWindowSDL.cpp`, which has it; the 3DS's `iWindow3DS.cpp` needs
  one, or the link fails: `iSteadyFrameTime` with the period its pacer slept
  to (0 when it did not pace the frame), or the measured time unchanged.
- On the 3DS citro3d paces the frame (`C3D_FrameBegin`) and
  `iWindowPaceFrame` returns before its own pacer, so by that rule it passes 0
  and the game keeps the measured time. That is right while the 3DS runs under
  30 fps. Do not pass 1/30 s for it: the 3DS screen refreshes at about
  59.83 Hz, so two refreshes are 33.4 ms. Should citro3d ever hold a steady
  rate, the period is that many refreshes of the screen's own rate.
- Where the pacer holds the 30 fps hold, a late frame passes 0, as
  `PaceSleep` does, since the hold never makes it up.
- `tssm_steadyframetest` (`tests/steadyframetest.cpp`) needs nothing but the
  header.

## Origins

### treedome, renamed only (checked by `pcimport.py --check`)

| Area | Files |
|---|---|
| compat | `compat/_stdfloatmath.h`, `compat/cmath`, `compat/intrin.h`, `compat/math.h`, `compat/mem.h`, `intrin.cpp` |
| host seam | `iStub.h` (`iHost.h` and its backends: adapted, below) |
| window, render size | `iWindow.h`, `iWindowNull.cpp`, `iScreen.h`, `iScreen.cpp` (`iWindowSDL.cpp`: adapted, below) |
| config.ini | `iConfig.h`, `iConfigEdit.h`, `iConfigEdit.cpp`, `iConfigTable.h` |
| input devices | `iPadStick.h`, `iPadStick.cpp`, `iTouchOverlay.h`, `iTouchOverlay.cpp` (the rest of treedome's input layer is adapted, below) |
| audio device | `iSndReverb.h`, `iSndReverb.cpp` (the seam and its backends are adapted, below) |
| movies | `iFMVAudio.h`, `iFMVAudioNull.cpp`, `iFMVDecoder.h`, `iFMVDecoderFFmpeg.cpp`, `iFMVDecoderNull.cpp`, `iRasterFill.h` |
| screen passes, frame capture | `iGlow.h`, `iDistort.h`, `iSnapshot.h`, `iFrameGrab.h`, `iSaveThumb.h` (implementations in `rw/`) |
| misc | `iBoot.h`, `iBoot.cpp` (config.ini's `game.boot`), `iFX.cpp` (the animated-UV pipeline; TSSM's `gc/iFX.cpp` is the same two functions on GX) |
| RenderWare C API on librw | everything in `rw/` (shim, `layout*.cpp` asserts, screen passes `glow.cpp`/`distort.cpp`/`snapshot.cpp`/`framegrab.cpp`/`savethumb.cpp`, compiled shaders, `rw/tests`, `rw/README.md`, `rw/TODO.md`) except the three below |

### treedome, adapted for TSSM

| File | What changed |
|---|---|
| `rw/engine_start.cpp`, `rw/stream.cpp`, `rw/ptank.cpp` | TSSM's RenderWare is 3.7: `RwMemoryFunctions` and `RwMalloc`/`RwRealloc` take a memory hint. Marked `TSSM-ADAPTED`. |
| `rw/engine_start.cpp` | also fills `RwGlobals::dOpenDevice` with the shim's render-state and Im2D/Im3D primitive functions: `xRenderStateSetAlphaDiscard` calls `fpRenderStateGet` through the table; installs `iDeviceReset.h`'s guard once the D3D9 device is up and removes it in `RwEngineStop`; OpenGL: `TSSM_GL_NO_S3TC=1` takes the no-S3TC (phone) texture path, `TSSM_GL_DEBUG=1` prints the driver's KHR_debug errors (`docs/RENDERING.md`) |
| `rw/renderstate.cpp` | `RwRenderStateGet` answers the alpha-test function and reference (read back from librw) |
| `rw/engine.cpp` | `RwGameCubeSetAlphaCompare` collapses a test written the same on both sides, which is how TSSM's alpha discard writes it |
| `rw/texture.cpp` | mods: `gRwTextureReplaceHook`, called for each texture `RwTexDictionaryStreamRead` reads (after the raster conversion), which `iModTexture.cpp` sets so a mod's image can replace the raster. Marked `TSSM-ADAPTED`. OpenGL: a converted texture keeps the alpha kind (opaque, keyed, graded) of its top level, which librw's per-level `rasterFromImage` otherwise takes from the last level (`docs/RENDERING.md`) |
| `iWindowSDL.cpp` | Android only (`__ANDROID__`): the frame-rate cap is requested as the surface's rate (`ANativeWindow_setFrameRate`, Android 11 and later), again for each new surface; `SDL_EVENT_RENDER_DEVICE_RESET` for the game's window (a lost GL context) is logged, shown in a dialog and closes the game (docs/ANDROID.md) |
| `rw/touch_overlay.cpp` | a button's letter fades with the button when `input.touch_opacity` makes it faint, so a label never floats over a button that is hardly there |
| `rw/atomic.cpp`, `rw/clump.cpp`, `rw/world.cpp` | `RpAtomicStreamRead`, `RpClumpStreamRead` and `RpWorldStreamRead` end with `iLoadFramePump`, a chance for the loading screen's next frame (`iLoadFrame.h`); `rw/texture.cpp`'s `RwTexDictionaryStreamRead` does too |
| `iConfig.cpp` | the first line of a written config.ini names TSSM |
| `iConfigTable.cpp` | the settings of BfBB features not imported are removed (toon, hipoly, world lighting, day/night, fonts, cheats, fixes, Xbox screen-pass switches, menus, soundtrack, load-screen and shadow tuning, button glyphs, `video.profile`, BfBB's on/off `video.draw_distance` (TSSM's own, a multiplier, is in `iDrawDist.h`), `video.per_pixel_lighting`); help texts name TSSM's folders; TSSM's `[input]` settings: `preset`, `layout`, `button_icons`, `keyboard`, `stick_curve`, `deadzone`, `trigger_threshold`, `camera_sensitivity`, `camera_invert_x/y`, `mouse_look`, `mouse_sensitivity_x/y`, `mouse_invert_x/y`, `mouse_raw`, `mouse_smoothing`, `mouse_release_key`, `mouse_menus`, `rumble`, `touch_controls`, `touch_drag_look`, `touch_scale`, `touch_opacity`, `test`; `[assets] mods` and `mods_folder` (the mods folder) are added |
| `iPadBind.h`, `iPadBind.cpp`, `iPadBindTable.cpp` | TSSM's rows, named after the Xbox controller (`a b x y lt rt white black back start`, the d-pad, and the keyboard's `move_*`/`camera_*`/`walk` rows), each setting the bits the Xbox release sets; presets `xbox`, `playstation`, `switch`, `gamecube` (Z chords as on the console); a quiet parser and a formatter for a settings screen. docs/CONTROLS.md |
| `iPadLayout.h`, `iPadLayout.cpp` | TSSM's move layout: `input.layout` xbox (the Xbox release's move buttons) or gamecube, as `XPAD_MOVE` in `xPad.h` reads it |
| `iPadHost.h`, `iPadHostSDL.cpp`, `iPadHostNull.cpp` | raw sticks (the curve is `iPad.cpp`'s), analog triggers kept and clicking at `input.trigger_threshold`, the keyboard alongside a pad (`input.keyboard`), kinds `xbox`/`playstation`/`switch`/`gamecube`, rumble strength, the bindings and their generation for the prompts; the `TSSM_PAD` probe became `TSSM_INPUT_TEST` (`iPadTest.cpp`); the null backend also stands in for the SDL-only prompts and input test; while another copy of the game is the window in front, the pads read as connected and idle (`iHostOtherCopyInFront`), since SDL hands pad input to a window that is not in front |
| `iPadKeyboard.h`, `iPadKeyboardSDL.cpp` | stick rows instead of fixed WASD/IJKL, mouse buttons and wheel as keys, the mouse read off an event watch (motion, presses, wheel) for `iMouseLook`, a test source |
| `iCameraLook.h`, `iCameraLook.cpp` | treedome's two sources (touch, mouse); the turn is given as view-right and look-down, taken in one call (`iCameraLookTake`), and `iCameraLookTaken` says whether the on-foot camera asked for it, so the cameras that read only the C-stick can be given a stick push instead |
| `iMouseLook.h`, `iMouseLook.cpp` | treedome's mouse look and the capture and pointer halves of its `iPadMouseSDL.cpp`: `[input] mouse_*` settings (speed per axis, inversion per axis, raw, smoothing, the release key), the mouse yields the camera to a controller or the camera keys in use and takes it back when it moves, the pointer is held only for a keyboard-and-mouse player and never in a menu, the stick push for the other cameras, a test's own mouse (`TSSM_TEST_MOUSE`) |
| `iCameraOrbit.h`, `iCameraOrbit.cpp` | treedome's free orbit, which it keeps inside `zCamera.cpp`: a file of the port's here (compiled with the game units), so TSSM's `zCamera.cpp` carries three calls under `PLATFORM_PC`; the orbit also stands aside while the game has camera input off, a follow-camera turn is being played, or LT's centering runs |
| `iMenuMouse.h`, `iMenuMouse.cpp` | treedome's menu pointer for TSSM's UI system (`zUI` widgets and their links instead of `_zUI`/`zUIFont`): the highlight is walked with the presses the widgets' links answer, a click is A, a right click B, hints (`{i:button_picture_0N}`) and the arrows a press lights up are buttons, a row that left and right adjust is clicked toward; no art of its own (the system's arrow and hand), and no hook in the game's UI code |
| `iPadTokens.h`, `iPadTokens.cpp` | share/capture, paddles, touchpad and the GameCube trigger clicks; `mouse1`-`mouse5`, `wheelup`, `wheeldown`; labels per controller family |
| `iPadTouch.h`, `iPadTouch.cpp` | TSSM's small buttons (Back, black); a right on-screen stick for the camera, fed in as the controller's right stick, with the face buttons raised to make room; each finger owned by the control it landed on until it lifts, read in order from SDL's touch events by a watch; the safe area; the drag kept behind `input.touch_drag_look`, turning the on-foot camera through `iCameraLook` (the finger has the camera from the first drag, not while the controls are only showing; either right stick gives it back), and becoming a C-stick push only while a camera that reads only the C-stick has the view; a tap (one finger down and up where it landed, not on a button) handed to `iMenuMouse.cpp` as a click at that spot (`input.touch_menus`); size and opacity settings |
| `iConfig.cpp` | also: the `[pad]`/`[keyboard]` comments and row descriptions are TSSM's (`iPadBindDescribe`) |
| `iFile.h`, `iFile.cpp` | TSSM's interface: `const` names in `iFileLoad`/`iFileSetPath`, `iFileFind`'s flags argument, `iFileExists`, `iFileGetSectorSize`, `xFileDriveType`; backslashes become slashes in `iFileFullPath` (gc does it); the PLAT check accepts TSSM's Xbox id `BX` and the GameCube's `GC` (each package on its own, `iFilePackagePlatform`, `iFilePackagePlatformOf`); a Dolphin extraction's `files/` folder is used when the asset folder is the one above it (`iFileAssetRoot`); the asset-override hook (BfBB's code menus) is gone. Mods (`iMod.h`): `iFileInit` starts the mod manager; a loose file from the mods folder is asked for after the single mod folder (same platform check; a file with a package's name that is not one, or a package whose table of contents does not hold together, `iModPkgCheck`, is refused); a package a mod replaces assets in is opened as a view (`tag_iFile::view`, read through `iModPkgRead`); `iFileLoad` applies INI overlays to the `.ini` files it loads |
| `iTime.h`, `iTime.cpp` | TSSM's `iTimeGetGame`, `iFuncProfileFuncs`; the tick rate is also `OS_TIMER_CLOCK`, which `xFont.cpp` and `zGame.cpp` use inline |
| `iPad.cpp` | TSSM's interface; TSSM's pulse-train rumble (`iPadStartRumble(pad, intensity)`, `iPadUpdateRumble`) on `iPadHostRumble`; the B+X+Start in-hand reset is not carried; `input.stick_curve` (the Xbox release's curve by default, treedome's GameCube octagon, or linear), camera sensitivity and inversion, the mouse's camera turn; Back as the GameCube's Z alone when the menus are the GameCube release's (their upgrade window opens on PadPressE; `docs/CONTROLS.md`); calls the input test and the prompts once a frame for port 0 |
| `iDraw.cpp` | TSSM's `iDrawSetFBMSK(abgr, setMask, plusFrame2)` with `lastSetFBMSK`; `iDrawSetDisplayOffset` (PAL VI origin) a no-op; `iXFBreset`/`iXFBalloc` lend a heap block instead of the console's spare frame buffer |
| `iFMV.cpp` | TSSM's `iFMVPlay` signature (subtitle asset id, not drawn yet); the Xbox movies are `FMV/*.bik`, decoded by FFmpeg (treedome's `.xmv` rename is gone); a movie with no file reports finished (5 table entries have none on the Xbox disc); the GameCube's 512-wide movies are placed as the console places them in its 512x480 frame (`fitRect`); `game.intro_movies = off` skips the four boot logos; `game.skip_all_movies = on` takes the normal skip exit before playback, including for the logos; a mod's movie (`iModFindMovie`) is tried first; the game's sounds are paused while a movie plays (`xFMVPauseSound`, and the ostrich set to `PlayingMovie`), as gc/iFMV.cpp does: the end-of-level story movies are started by a level script with the level's sounds still live, and the mixer runs on its own thread; as gc/iFMV.cpp's static `iFMVPlay`, player 1's rumble is stopped as a movie starts, a skippable movie also takes X and Select, a skip is a fresh press (`xPadUpdate` and `pressed`, so a button held from before the movie does nothing; `time` is not read, as there), and a soak run cuts every movie at 2 seconds; `iFMVOpen` and the rest are stubs (below) |
| `isavegame.h`, `isavegame.cpp` | TSSM's interface (`iSGCheckForCorruptFiles` returns `U8`, `iSGIsGameCorrupt` added); save files are `SpongeBobMovie01..03` as on the console, and hold the console's payload byte for byte: the game's buffer is converted to the console's byte order on the way out and back on the way in (`iSavePayloadConvert`), written through the save store (atomic, with backups); the save folder is `iSaveStoreRoot`'s; `iSGIsGameCorrupt` checks the payload header; at startup every slot is checked and one a crash left unusable is put back from the whole temporary or the newest good backup (`iSaveStoreRecover`), and `iSGCheckForCorruptFiles` reports nothing (the boot screen it led to was black); `iSGOnlyTargetWithGames` lets the load screen skip the card choice when one folder holds saves, and `iSGSelectGameDir` calls the no-saves hook (`iSGSetNoGamesHook`) for an empty folder (docs/SAVES.md) |
| `iHost.h`, `iHostWin32.cpp`, `iHostPosix.cpp` | `iHostSetFileTime` and `iHostCommandLine` added, for the save tools; `iHostFlushFile` and `iHostFlushDir`, for crash-safe saves; `iHostClaimInstance`, `iHostRaiseProcessWindow` and `iHostOtherCopyInFront`, for one copy of the game per save folder and its log; `TSSM_GAME_TITLE` for message boxes and `iHostDisplayTitle` (iHostTitle.cpp) for the windows, the long name once the game files are accepted |
| `iSndHost.h`, `iSndHostSDL.cpp`, `iSndHostNull.cpp` | the audio seam gains a reverb send per voice (the reverb runs on a send bus, as FMOD applied it per channel, instead of on the whole mix), a grouped pause (a stereo pair starts on one frame) and fed voices (a ring the game thread fills: cutscene tracks and streams); the SDL backend's no-device clock is per voice, so a voice started after a gap between updates is not advanced by time from before it; the SDL device closes and opens again through `iAudioSDL.h` (background, device removed, a device that stops asking for audio for a second). Marked `TSSM-ADAPTED` |
| `iFMVAudioSDL.cpp` | the movie device closes and opens again with the game's (`iAudioSDL.h`); while it is closed the movie keeps time on a stand-in queue drained at its rate; a queue that stops moving for a second asks for a restart. The device is closed before its stream is destroyed: destroying a stream that is still bound makes SDL unbind it in `SDL_UnbindAudioStreams`, which unlocks the wrong device if SDL moves the device to a new default meanwhile, and the game froze in a movie that way. Marked `TSSM-ADAPTED` |
| `tests/fmvtest.cpp` | `tssm_fmvtest <scratch folder> <FMV folder>...`: the movie decoder (`iFMVDecoderFFmpeg.cpp`) on every movie of the discs, played to the end as `iFMV.cpp` pulls it (the sound first, 8192 samples at a time and up to the 160 ms audio queue ahead, then a picture; picture times in order, sound and pictures ending within 50 ms, nothing after the end); missing, empty, garbage, scrambled and cut-short files; a skip, the next movie, and two open at once |
| `iSndData.h`, `iSndData.cpp` | treedome's sample cache (lazy, LRU, pinned while playing), keyed by asset id and package; the bytes come from a package range iSnd.cpp names (from the package's own table of contents), decoded by `iSndXbox.cpp`, or by `iSndGC.cpp` for a GameCube table's sound; no soundtrack override; `TSSM_SND_DUMP` |
| `tssm_main.cpp` | `bfbb_main.cpp` renamed: crash handler, watchdog, unbuffered stdout, banner; starts the log's tee before anything prints (`iLog.h`), and the crash and abort reports are appended to `crash.log` as well (formatted on the stack) before the log is drained |
| `iLog.h`, `iLog.cpp` | the game's own log: stdout and stderr each go through a pipe whose thread writes to where they went before and to `last_run.log` (the run before kept as `last_run.prev.log`) in `%APPDATA%\tssm`, or beside `TSSM_SAVE_DIR`'s folder, or at `TSSM_LOG` (`off` for none); held in memory until `iSystemInit` knows the run is the game and not a save tool; one process per log file; `crash.log` beside it. On Android no tee: the platform's log is the log, and `iLogUsePlatformLog` puts `crash.log` beside it |
| `compat/string.h` | also defines `strupr` on POSIX hosts (Android, Linux, macOS): `zMain.cpp` calls it with only `<string.h>` included, which the Microsoft CRT covers and POSIX does not. Marked `TSSM-ADAPTED`; `compat/extras.h` now defines it only for MinGW |
| `android/iAndroid.h`, `android/iAndroid.cpp`, `android/iAndroidGameMain.h`, `android/iAndroidMain.cpp` | the Android glue (docs/ANDROID.md): `BFBB_` to `TSSM_` (`TSSM_ANDROID_INTERNAL`/`_CACHE`/`_EXTERNAL`, `TSSM_ASSETS`), `bfbbGameMain` to `tssmGameMain`, the log is `tssm-log.txt` under the logcat tag `tssm`, the run before kept as `tssm-log.prev.txt`; `iAndroidLogDrain` for the crash handler, and `iLogUsePlatformLog` for `crash.log`; no `BFBB_PROFILE` (TSSM has no video profile) |
| `iBuildInfo.h`, `tools/build_info.cmake` | what the build is: its time, version (`TSSM_PC_VERSION`) and git commit (`-dirty` when tracked files differ), written into the build directory's `iBuildInfo.cpp` on every build by a CMake target, so the banner (the first line of `last_run.log`), `crash.log`'s report lines and the About tab name the build they are in, not the day one file last recompiled |
| `iRecompLauncher.h`, `iRecompLauncher.cpp` | under RecompLauncher only (`RECOMPLAUNCHER` set): the one-time copy of a player's saves, `config.ini`, `codes.ini` and mods from before 0.9.9 into the launcher's data folder; temporary (`docs/RECOMPLAUNCHER.md`) |

### TSSM `src/SB/Core/gc`, verbatim (`VERBATIM.txt`)

`iAnim.h`, `iAnim.cpp`, `iAnimSKB.cpp`, `iCollide.h`,
`iCollideFast.h`, `iColor.h`, `iCutscene.h`, `iDebug.h`, `iEnv.h`, `iEnv.cpp`,
`iFX.h`, `iLight.h`, `iLight.cpp`, `iMath.h`, `iMath.cpp`, `iMath3.h`,
`iMath3.cpp`, `iModel.h`, `iMorph.h`, `iMorph.cpp`, `iParMgr.h`, `iParMgr.cpp`,
`iScrFX.h`, `iAsync.h`, `iARAMTmp.h`, `iPad.h`, `ngcrad3d.h`. `iMemMgr.h` was one; it
now also declares `iMemCheckLow` (below) and is checked against gc's through
`SHADOWED.txt` instead.

The `.cpp` copies are compiled inside `pc/iWad.cpp`, as on the console, because
they lean on `iWad.h` for their includes.

### TSSM `src/SB/Core/gc`, adapted

| File | What changed |
|---|---|
| `iWad.h`, `iWad.cpp` | the MSL, Dolphin and AX includes gone; the unity build holds only the modules copied from gc |
| `iCamera.cpp` | `iCameraPerformRenderWareHack` does nothing: it enlarges the camera's RpWorld extension, which librw does not register (the plugin offset would be -1). Compiled inside xWad1.cpp, as on the console |
| `iModel.cpp` | the `interpolator` write (librw's atomic has none), the 10-bone skin split (librw has no palette limit, no `RtSkinSplit`) and the resource-arena purge (librw has no arena) are `#ifndef PLATFORM_PC`. A clump with no atomics reads as no model (retail hands back the previous model's atomic), and `iModelReportUnreadable` ends the run with the "could not be read" box for a model asset that does not read, which `zAssetTypes.cpp`'s `Model_Read` calls under `PLATFORM_PC` (retail reads through the NULL) |
| `iCutscene.cpp` | `DVDCancelAllAsync` becomes `iFileReadStop`; `iCSSoundPull` added at the end (the PC's form of `iCSSoundGetData`: the game thread takes each block of a cutscene track as soon as its chunk is read, and never re-reads the Play chunk for a late Stream chunk); a cutscene loaded frame by frame waits 0.63 s of game time before its first read, the console's disc seek, because the game relies on the scene updating that long (Neptune's last hit only stops his looped dizzy sound 0.1 s later; Ready sooner, the loop played through the credits). `zCutsceneMgrFinishLoad`'s blocking load runs through the wait |
| `iScrFX.cpp` | the lens-flare occlusion test (GX pixel metrics, draw tokens) is `#ifndef PLATFORM_PC`; on PC it reports the flare hidden |
| `iSnd.h` | `iSndGroupHandle` is a `U32` (an empty enum holding a pointer on the console; C++ forbids the cast). 32 bits because it shares a union with a `U32` in two asset structs. `iSndInfo` keeps only `channel` and `iSndFileInfo` keeps `uAssetID`, `uFlags`, `isStreamed()`/`isLooping()` (what shared code reads) over the PC's table indices; the FMOD/FSB/DSP-ADPCM structs are gone. Two PC-only declarations: `iSndEffectShutdown`, `iCSSoundPull` |
| `iFMV.h` | `MOVIE` keeps its Bink handle (xFMV.cpp reads it) and loses the DVD file |
| `iMemMgr.cpp` | TSSM's `MemoryManagerMulti` (fixed pools, resource arena, general heap) on treedome's low-4 GB arena from `iHostReserveLow`; the 4-byte pool is pointer-sized on 64-bit |
| `iSystem.h`, `iSystem.cpp` | includes `<dolphin.h>` (the PC subset, below) as gc's does; TSSM's two-step RenderWare start (`iSystemInit`, then `iSystemInitGraphics`) with treedome's host pieces: config.ini first, the asset check (Xbox `BX` or GameCube `GC` packs, a PS2 set refused; the release, region and Dolphin disc id logged), the window before the device, `iVSync` sleeping to 60 Hz; the log opened once the save tools are past (`iLogStart`); the save folder claimed for this process before the window opens (a second copy on the same folder brings the first forward and exits; not on Android, which runs one process per app) and the load screen's no-saves hook set; ARAM is host memory; `iSystemGetWidthHeight` answers the render size |
| `iTRC.h`, `iTRC.cpp` | TSSM's 40-function interface minus ROMFont and the OS thread bookkeeping; no disc, no error screen (treedome's answer) |
| `iException.h`, `iException.cpp` | the out-of-memory crash reports on the console and in a message box, then exits |
| `iARAMTmp.cpp` | retail's algorithm with ARAM as a malloc'd buffer and the ARQ DMA as `memcpy` |
| `iAsync.cpp` | the loading screen: `zAsync::RenderThread`'s loop drawn a frame at a time on the game thread, between pieces of the load (`iLoadFrame.h`); see "The loading screen" below |
| `iAnimSKB.h` | `iAnimSKBHeader::ExtractedData` is an `iPtr32` (`compat/types.h`): 4 bytes on every host, because cutscene time chunks carry SKB1 animations that are evaluated in the stream buffer and cannot be widened. A pointer above 4 GB stored there (zEntPlayer's ledge table, a static) is kept through iPtr32's handle table |

### compat (new)

| File | What |
|---|---|
| `compat/types.h` | `include/types.h` (which has host branches) taken with `include_next`, plus the port's helpers: `UPtr`/`SPtr`, `TSSM_PTR64`, `TSSM_STATIC_ASSERT`, `SHARED_INLINE` (treedome's), and `iPtr32<T>`, a pointer kept in a 4-byte slot of data the game reads in place (`iAnimSKBHeader`, `xCutsceneData`): below 4 GB stored as it is, above it through a handle table (`iAssetWiden.cpp`). Earlier it replaced the shared header outright |
| `compat/ctype.h` | MSL's `_isspace`/`_toupper`/`_tolower` with MSL's meaning (zMain.cpp, zRewardsMgr.cpp) |
| `compat/extras.h` | MSL's `stricmp`/`strnicmp`/`strupr` |
| `compat/PowerPC_EABI_Support/...` | the MSL headers game code names by path, forwarded to the host's (`<new>`, `<stdlib.h>`, `<cmath>`, ...) |
| `compat/PowerPC_EABI_Support/Runtime/MWCPlusPlusLib.h`, `mwcplusplus.cpp` | `__construct_new_array`, which zParticleLocator.cpp calls by name |
| `compat/dolphin.h`, `compat/dolphin/*.h` | **only the SDK calls shared code still makes**, with the SDK's signatures: GX (zAsync's GXDrawDone, xHudImage's constants, and the types xFXHighDynamicRange and xScreenWarp declare data with -- their GX calls are GameCube-only now; the enums forward to `src/dolphin/include/dolphin/gx/GXEnum.h`), MTX (types only), VI, OS and CARD. `pc/iSystem.h` and `pc/isavegame.h` include `<dolphin.h>` as their gc counterparts do. The definitions are in `stubs/`. Each call should still move behind an `i*` function through the gate; a new declaration here to make a shared file compile is the wrong direction |

### rwsdk (merged)

`rwsdk/` is `include/rwsdk` (TSSM's RenderWare 3.7 headers, GameCube macro
forms) three-way merged with treedome's PC arms: `git merge-file` with base
the BfBB decompilation's `include/rwsdk`, ours = TSSM's,
theirs = treedome's (`ae391db`). Headers treedome did not change are TSSM's
copies. Conflicts resolved by keeping both sides, except where treedome's PC
arm already defines the type (`RxVertexIndex`/`RwImVertexIndex`). One semantic
fix the textual merge could not see: TSSM writes `RwRenderStateSet`,
`RwRenderStateGet`, `RwIm2DRender*` and `RwIm2DGet*ScreenZ` as macros through
`RWSRCGLOBAL(dOpenDevice)`; on PC they are declared as functions (the shim
defines them) under `#ifndef PLATFORM_PC`. And `RwIm2DVertexSetRecipCameraZ` stores the
magnitude of the camera z: game code takes it from the near screen z, which is -1 on OpenGL, and a
negative w clipped every such quad (`docs/RENDERING.md`). Added from treedome:
`rpcollbsptree.h` (its `RpCollisionData` removed: TSSM's `rpcollis.h` defines
the RW 3.7 one), `driver/gcn/dlrendst.h`, `world/bageomet.h`. `SHADOWED.txt`
records the TSSM headers' hashes, so a change to `include/rwsdk` is reported.

On PC, `RwIm3DVertexSetRGBA` (`rwcore.h`) and `RwIm2DVertexSetRealRGBA` /
`RwIm2DVertexSetIntRGBA` (`rwplcore.h`) write the colour as one 32-bit word in
the PC's BGRA byte order instead of four byte stores. The bytes are the same;
the four stores, reversed against the order the game passes them, crash NDK
r28c's clang 19 when it compiles them for arm64 (`TSSM-ADAPTED`, docs/ANDROID.md).

### new

`iWad.cpp` (unity), `iAsync.cpp`, `iARAMTmp.cpp`, `iException.*`, `iSnd.cpp`,
`iTRC.*`, `mwcplusplus.cpp`, the compat files above, `PORTING.md`,
`SHADOWED.txt`, and from phase 1:

| File | What |
|---|---|
| `common.cpp` | the game's linker-COMMON globals, which no source file defines (`gSnd`, `mPad`, `g_I3`, `sActiveCutscene`, `xqc_def_ctrl`, `anim_coll_old_mt`, `gClimate`, `zcam_backupcam`, `zcam_backupconvers`, `zcam_quat`, `xTransient::space_tree`) |
| `stubs/dolphin_*.cpp`, `stubs/bink.cpp`, `stubs/fmod.cpp` | the definitions of the SDK and middleware calls shared code still makes, one file per module; `stubs/STUBS.md` (generated by `tools/pcstubs.py`) says which are stubs |
| `rw/tssm.cpp` | the RenderWare calls TSSM makes and BfBB does not (20 functions), kept apart so `pcimport.py --check` still compares the shim with treedome |
| `iCapture.h`, `iCapture.cpp` | debug capture for unattended runs: `TSSM_CAPTURE_FRAMES=1,5,100-400/50` writes those presented frames as PNGs into `TSSM_CAPTURE_DIR` (through `iFrameGrabWrite`, before the flip), `TSSM_EXIT_AFTER=n` exits with code 0 after n frames, `TSSM_INPUT=400:start,1000:a/10` holds port 0's buttons from a script (through `iPadHostScript`); a frame hook on `iSnapshotCapture`, installed only when asked for |
| `iTestEvents.h`, `iTestEvents.cpp` | debug events on that hook, compiled with the game units because they call game code: `TSSM_TEST_WARP=1600:shockwave[:radius[:seconds[:intensity]]]` emits a screen warp at the player; `TSSM_TEST_PLACE=2700:-28.6:-8:41.2:90` puts the player down at a spot, facing a yaw in degrees; `TSSM_TEST_HOLD=301-600` puts the player (and camera) back at the latest place every frame of that range, so frames differ only by what animates; `TSSM_TEST_POWERUP=1250:2` sets every move's power-up at that frame; `TSSM_TEST_CAMLOG=1` logs the camera's position every frame and whether a level fly-through is playing (`tools/regress.py`'s fly-through check); `TSSM_TEST_CARLOG=1500-1700` logs the Patty Wagon every frame of that range (the frame's time, its step share, position, velocity); `TSSM_TEST_SPOTLOG=10` logs the scene's spotlights every 10 frames (which are on, which drawn, whether the camera is in a beam; `tools/regress.py`'s TT01 disco check); `TSSM_TEST_CROWDLOG=60` logs the crowd objects and how many moved on in their cycle (`tools/regress.py`'s BB01 crowd check); `TSSM_TEST_KEYS=300:space/4,700:tab` plays a keyboard of the test's own through the [keyboard] bindings (`iPadKeyboardSetTestSource`; `tools/regress.py`'s BB03 upgrade-window check); `TSSM_TEST_CRASH=<frame>` writes through a null pointer at that frame, for the crash handler and the logs |
| `iTestSend.h`, `iTestSend.cpp` | `TSSM_TEST_SEND=1200:AUTOSAVE_DONE_SCRIPT[:event]`: at that frame, the game's own event (eEventRun when not given) to the scene object with that name, as a link sends it; in SC02, DE02 or GG02 that starts the level's end (its story movie, then the next level); compiled with the game units |
| `iReplay.h`, `iReplay.cpp`, `iReplayRules.cpp` | `[replay] tasks` (Enhancements > Replay, `docs/REPLAY.md`): a finished task chosen in the pause menu starts fresh in a sandbox. Hooks, all `PLATFORM_PC`: Warp Go (`zDispatcher.cpp`), around `zSceneLoad` in `zGameSetup` (`zGame.cpp`), `zSceneSave`'s object loop and `zSceneExit` (`zScene.cpp`), the slot write and a client accessor (`xserializer.cpp`), task counters (`xCounter.cpp`), tokens and chests (`zEntPickup.cpp`), the player's current-level chest and pickup events (`zEntPlayer.cpp`), points (`zRewardsMgr.cpp`); the scene exit also sets a chosen replay's block aside before the next load (co-op's barrier). In a build with `iCoop.h` a joined game starts no replay and Mindy's are not replayed in co-op. `iReplay.cpp` is a game unit; `iReplayRules.cpp` (settings, level table, token ledger) has no game code and is in `tssm_tweaktest`. Test aids: `TSSM_TEST_REPLAY`, `TSSM_TEST_REPLAYLOG` (`iTestEvents.h`), `tools/replay_runs.py` |
| `iEnemyTest.h`, `iEnemyTest.cpp` | `TSSM_TEST_NMELOG=30`: on that hook, every 30 frames and whenever one changes goal, the scene's Poppers and Spinners (goal, position, facing, how far the player is and on which side, and the detect and attack the level forces) after the player's animation, its flags and whether that is the sneak, with the game's clock; for the checks of the enemy options (`iEnemyTweaks.h`, `docs/GUI.md`) |
| `iGhost.h`, `iGhost.cpp` | the time trial ghost's game side, compiled with the game units (`docs/GHOST.md`): `iGhostScriptRun` from `zScriptEventCB`'s run (the Mindy challenges' start, finish and failure scripts), `iGhostFrame` after the player's update in `zGameLoop` (the fixed-clock recording), `iGhostRender` in `zSceneRender` after the see-through model layers, `iGhostSceneExit` in `zSceneExit`; `TSSM_TEST_GHOSTLOG=30` logs the run and the ghost every 30 frames, `TSSM_TEST_GHOSTSLOT=A1` keeps a boot run's ghosts beside that slot. The pure parts (`iGhostData.h`, `iGhostNet.h`) and the settings and files (`iGhostSettings.h`) are in `tssm_platform`; `tssm_ghosttest` tests the pure parts |
| `iHangDump.h`, `iHangDump.cpp` | `TSSM_TEST_HANG_DUMP=<seconds>`: when the game thread has made no progress (a window pump or a file read) for that long, every thread's stack, named and symbolised (dbghelp `StackWalk64`, `tssm_main.cpp`), goes to the log and the process ends with code 3; while it is set an SDL assertion is logged the same way and ignored, as a release build of SDL does, instead of SDL's message box. Windows only; the heartbeat is in `tssm_rw` |
| `iLoadFrame.h`, `iLoadFrame.cpp` | the seam between a level load and the loading screen's frames: `iLoadFramePump` for the file layer and the RenderWare readers to call as a piece of the load ends, answered by `iAsync.cpp` through a pointer, and the flag that tells the present a frame is a loading frame; in `tssm_rw` |
| `iDecalFilter.h` | `iDecalFilterBegin`/`End` (in `rw/renderstate.cpp`): a projected decal draws from its top texture level with linear filtering, as on the GameCube, whose art has only that level; called under `PLATFORM_PC` from `xShadow.cpp` and `zEntPlayer.cpp` (`docs/RENDERING.md`, "Decals: the top level only") |
| `iModelOrder.h`, `rw/atomic_order.cpp` | the order RenderWare's atomics were created in, a librw plugin number on every atomic (`iModelOrderPluginAttach` in `RWAttachPlugins`): `xModelBucket.cpp`'s opaque sort compares it under `PLATFORM_PC` where the console compares the atomics' addresses, which its top-down RenderWare heap hands out latest first (`docs/RENDERING.md`, "Opaque models: the console's order"); `tests/ordertest.cpp` (`tssm_ordertest`) |
| `iHDRGlow.h`, `rw/hdrglow.cpp` | TSSM's HDR glow (xFXHighDynamicRange's GX passes) with camera textures and librw's 2D pipeline; `video.hdr_glow`; `TSSM_HDR_VIEW=mask\|glow` (`docs/RENDERING.md`) |
| `iXboxGlow.h`, `rw/xboxglow.cpp` | the Xbox release's glow chain (DEFAULT.XBE 0x1b0510) on the same helpers, its four taps through the BfBB glow's `glow_blur_PS` (four draws on D3D9's fixed path); the scene's and the menus' chains; `[extras] glow = xbox` (`docs/EXTRAS.md`) |
| `iXboxDistort.h`, `iXboxDistort.cpp`, `rw/xboxdistort.cpp` | the Xbox release's screen distortion while the Sonic Wave Guitar's wave is steered (DEFAULT.XBE 0x1afcb0; `[extras] guitar_distortion`, `docs/EXTRAS.md`): the amount from `cruise_bubble`'s `distort_screen` and `deinit` under `PLATFORM_PC` (empty on the GameCube), the swirl map `BXCruiseBubbleDistort` of the Xbox's `plat.HIP`, and the pass `zSceneRenderPostFX` draws under `PLATFORM_PC` after the lens flare, with the guitar's HUD after it as on the Xbox; one copy of the frame (`iScreenPassCapture`) drawn back through a pixel shader of its own (`rw/shaders/xboxdistort_PS.hlsl`, `rw/shadersgl/xboxdistort.frag`) on Direct3D 9's shader path, Direct3D 11, OpenGL 3 and Vulkan (Android's and the Switch's OpenGL use the GameCube setting); `iXboxDistort.cpp` is a game unit, the pass is in `tssm_rw`; `TSSM_TEST_DISTORT` |
| `iLightVolume.h`, `rw/lightvolume.cpp` | the Xbox release's spotlight light volumes (0x17ece0): the closed cone drawn three times through the stencil buffer, B401's plain adding; `xLightVolume.cpp`'s bodies under `PLATFORM_PC`, `[extras] spotlights = xbox`; the Xbox's lamp flares (0x60110) are `zSpotlight.cpp`'s, under `PLATFORM_PC` |
| `iFloatByte.h` | `iFloatToByte`: a float stored into a byte as the console does it (fctiwz saturates, stb keeps the low byte), for game code under `PLATFORM_PC` whose value can leave the S32 range (the glare in `xScrFx.cpp`, the spotlight flare) |
| `iScreenWarp.h`, `rw/screenwarp.cpp` | xScreenWarp's draw: the frame copied and drawn back through the warp grid; `video.screen_warp` |
| `rw/screenpass.h`, `rw/screenpass.cpp` | what those two share: the frame copy, camera-texture targets, render-state save and restore, a quad, GX blend factors as RenderWare's; not ready while a D3D9 device is lost |
| `iXboxWater.h`, `iXboxWater.cpp` | the Xbox release's water as an option (`[extras] water`, xbox by default; the level's decision from `iExtrasInForce`), written from the Xbox executable's behaviour: the `effect:water_body` object (the PS2 symbols' `zWaterBody`), its hooks under `PLATFORM_PC` in `zScene.cpp` and `zGame.cpp`, the per-level decision in two steps (`iXboxWaterWillRun()` from the files, before the pipe tables are read; `iXboxWaterActive()` once the objects exist: which steps of the GameCube look run, `iWaterBody.h`), the hiding of the body and its refraction and reflection models, the tiles, the bump clock and the culling, the bump frames read from `plat.HIP` as textures, when the refraction and reflection targets are drawn (before the scene by default, under the render state the Xbox's place had the frame before; `TSSM_WATER_EARLY=0` for the Xbox's place; a body with no tile in view into a 16x16 stand-in), and the surface's draw at the Xbox's place, tile by tile; compiled with the game units. `iXboxWaterSetPartnerDraw` is the co-op branches' hook for drawing the partner into the refraction target. The `TSSM_WATER_*` test switches are described in the header and `docs/RENDERING.md` |
| `iXboxWaterPass.h`, `iXboxWaterPass.cpp` | its refraction and reflection targets (`xFXCameraTexture` pairs sized with the render size) and the two passes that draw them, as the Xbox's 0x1AD570 does: a copy of the scene's camera, the lists' sky domes (`xSkyDome_RenderSingle`, under `SDRS_WaterSkyDome`) and models, the player (and the co-op partner) into the refraction, the reflection's models mirrored about the water's height; the 16x16 stand-in pair for a body out of view; the debug view of the targets and their read-back compare; a game unit |
| `iXboxWaterDraw.h`, `rw/xboxwater.cpp` | the renderer's half of the water's surface (in `tssm_rw`): the shaders, the two grids' vertex and index buffers, and the per-tile draw, one arm for Direct3D 9's shader path, Direct3D 11 and Vulkan (`rw::d3d`) and one for OpenGL 3 and OpenGL ES 3 (`rw::gl3`); why the water cannot run on a renderer (Direct3D 9's fixed path); the current level's water status, which the Xbox extras' water row and the level's `tssm: extras:` line give when the water fell back (`iExtrasStatus`) |
| `rw/shaders/water_VS.hlsl`, `water_PS.hlsl`, `rw/shadersgl/water.vert`, `water.frag` | the surface's shaders, rewritten by hand from the decoded Xbox shaders: vs/ps 2.0 blobs for Direct3D 9 (`shaders/water_*.h`) and 4.0 for Direct3D 11 (`shaders11/`), built by `shaders/make_shaders.cmd`; the GL sources as headers (`water_*_gl.inc`) by `shadersgl/gen.py` |
| `iXboxWaterGrid.h`, `iXboxWaterGrid.cpp` | its arithmetic, with no game headers: the tile grid over a mesh's bounds, SC02's vertex mask, the patch strips (574 and 2174 indices), the bump clock, the bump frames as RGBA8 and the targets' size for a render size |
| `iSteadyFrame.h` | the game's steady frame time (`iWindowGameFrameTime`, `docs/PACING.md`), header-only with no game or window headers; `tests/steadyframetest.cpp` (`tssm_steadyframetest`) |
| `tests/watertest.cpp` | `tssm_watertest`: that arithmetic on made-up meshes (CMake target, `ctest`) |
| `iWaterBody.h`, `iWaterBody.cpp` | the GameCube look for the Xbox files' water bodies (DYNA `effect:water_body`, B301 and SC02), for `[extras] water = gamecube` and wherever the Xbox water cannot run: `iWaterBodyScenePrepare` (from `zSceneInit` right after `xWaterScenePrepare`, when `!iXboxWaterWillRun()`, before the pipe tables are read and the objects are made) hides their reflection and refraction models in the assets and gives SC02's ponds the GameCube water's pipe settings and surface; `iWaterBodySceneBegin` (from the event handler of each `zWaterBody` the Xbox water does not take, at every SceneBegin: all of them when `!iXboxWaterActive()`) does what the GameCube files do there; both check the assets they touch, as the files may be modded; compiled with the game units (`docs/RENDERING.md`, "Water") |
| `iDeviceReset.h`, `rw/devicereset.cpp` | Direct3D 9 device resets kept to the moments they can succeed, by taking over librw's `beginUpdate`, `showRaster` and the D3D9 `rasterLock` (librw itself is unchanged): no reset to an empty or minimised client area or of a device that cannot be reset yet, the overlay's default-pool objects released first, librw's cache of the bound index buffer, vertex streams and declaration emptied at every camera update and present (a reset otherwise binds a destroyed geometry's freed buffer again), the camera-texture reference librw's `rasterLock` keeps given back, Im2D, Im3D, `RwRasterRenderFast`, the present and the screen passes held while the device is lost, and a device lost again right after a reset reset again later; `TSSM_TEST_DEVICE_LOST=present[:presents]` or `=reset[:presents]` simulates a loss (`docs/RENDERING.md`) |
| `iPadSettings.h`, `iPadSettings.cpp` | config.ini's `[input]` settings read once into plain values for the per-frame input code |
| `iExtras.h`, `iExtras.cpp` | the Xbox release's features beside the GameCube release's (`[extras]`, `docs/EXTRAS.md`): decided per level in `zSceneInit` under `PLATFORM_PC` (`iExtrasSceneEnter` after the level's package is read, `iExtrasSceneReady` at the end, one log line), from the setting, the renderer and whose files the level's HIP is (its `PLAT` chunk, `iFilePackagePlatformOf`); the water's decision, which `xWaterScenePrepare` reads (`iXboxWater.h`), and its own fallback in the row's reason; the GameCube's 30 fps hold (`RwGameCubeSetMinRetraceCount` in `rw/engine.cpp` gives the count to the pacer, `iWindowSetFrameLock`); the crowds held still (`zEntSimpleObj.cpp`); the spotlights the GameCube keeps off (`zSpotlight.cpp`); the Xbox glow's per-scene strength; a level's own fallback after the decision (`iExtrasFallBack`) and its note in the level's line; the tables `iExtrasGC.h` works from (`iExtrasCrowdSkinned`, `iExtrasSpotlightLinks`); `tests/extrastest.cpp` (`tssm_extrastest`) |
| `iCheats.h`, `iCheats.cpp`, `iCheatsGame.cpp`, `gui/iGuiCheats.cpp` | the Cheats tab (`docs/CHEATS.md`): the original's nine button codes and its Extras screen's costumes and functions, asked for by the tab and done by the game's own code on the next frame of `zGameLoop` (`iCheatsGameFrame`, under `PLATFORM_PC` after `zGameExtras_SceneUpdate`; `zGameExtras_PCEnterCheat` and `zMenuSB_PCToggleExtra`, under `PLATFORM_PC` at the end of `zGameExtras.cpp` and `zMenuSB.cpp`, are what a matched code and the Extras screen's select do); the port's own (`[cheats] no_damage, fly, unlock_extras`, the developers' `TakeDamage` and `CheatFlyToggle` held while on and put back when off); the co-op state a guest follows (`iCheatsShared`); `iCheats.cpp` has no game code, `iCheatsGame.cpp` is a game unit; `TSSM_TEST_CHEAT`, `TSSM_TEST_CHEATLOG`; `tests/cheattest.cpp` (`tssm_cheattest`), `tools/cheat_runs.py` |
| `iDevExtras.h`, `iDevExtras.cpp`, `iDevExtrasGame.cpp` | the Developer tab (`[developer]`, `docs/GUI.md`): the developers' own switches, left in the game and off in the release, turned on and nothing rebuilt. `super_guitar` holds the unused cheat bit 0x20000000 (`cruise_bubble::launch`; a save keeps only the low 16 bits), `always_portal` holds `CheatAlwaysPortal` (zVar's "Always Portal", the pause menu's task warp), `character_switch` holds `CheatPlayerSwitch` (the D-pad switch in `zEntPlayer.cpp`), each every frame of `zGameLoop` (`iDevExtrasGameFrame`, under `PLATFORM_PC` beside `iCheatsGameFrame`) and put back when off; `safe_area` sets `g_debugRenderSafeArea` in `xScrFxRender` (under `PLATFORM_PC`). in co-op a joiner follows the host's `super_guitar` (its cheat word), `always_portal` and `character_switch` (`iCheatsShared`'s `ICHEATS_SHARED_DEV_*` bits, `iDevExtraInForce`) and gets its own back when the session ends. `iDevExtras.cpp` has no game code (`tests/tweaktest.cpp`, with `iCheats.cpp`), `iDevExtrasGame.cpp` is a game unit |
| `iExtrasGC.h`, `iExtrasGC.cpp` | the Xbox extras in a level whose package is GameCube files, as far as the files allow (`docs/EXTRAS.md`, "With GameCube files"): from `zSceneInit` under `PLATFORM_PC`, `iExtrasGCScenePrepare` (before the objects are made) gives BB02's crowd objects the skinned models and animation lists the files carry, and checks the links below against the disc's; `iExtrasGCSceneObjects` (once the objects exist, before the first reset and SceneBegin) gives BB02's `SPOTLIGHT_DISP_GC_ONLY` and B401's intro and restart objects the Xbox files' links (a dispatcher a copy of its asset, which it re-reads at every reset); a file that is not the disc's keeps the GameCube version, said once (`iExtrasFallBack`); compiled with the game units |
| `iPadPrompts.h`, `iPadPrompts.cpp` | keeps the game's button prompts true: the six move prompts follow `input.layout` (TEXT rewritten in place), "Pull"/"Press" follows the device, and the `pad_button*` rasters are swapped for glyphs drawn for the device and binding in use (keyboard keycaps, PlayStation shapes, Switch and GameCube letters; the disc's own pictures, reshuffled, on its own pad: the Xbox font's on an Xbox pad, the GameCube font's on a GameCube pad, `kGameCubeInput`); `input.button_icons`; `iPadPromptsDiscRaster` gives a pad_button texture's other user its disc picture (TT01's spotlight flares are pad_button1, `zSpotlight.cpp`) |
| `iPadTest.h`, `iPadTest.cpp` | the input test: `TSSM_INPUT_TEST=1` or `=overlay` (`input.test`) logs what the game reads from port 0 whenever it changes, and draws a controller (GL3/Vulkan) |
| `iPadControls.h`, `iPadControls.cpp` | the binding API for a settings screen (rows, get/set/add/remove/reset, capture, labels, conflicts, `[input]` settings, live state, mouse capture) |
| `tests/input_test.cpp`, `tests/input_test_xpad.cpp` | `tssm_input_test`: SDL virtual controllers (Xbox, DualSense, Switch Pro, GameCube adapter) and a stand-in keyboard and mouse through the game's own `xPadUpdate`, and the launcher's turn before the game with a real mouse's events, Escape and the pointer, and taps on the touch screen; 351 checks |
| `iLowHeap.h`, `iLowHeap.cpp` | RenderWare's heap on 64-bit hosts: a TLSF heap over a block reserved below 4 GB with `iHostReserveLow` (256 MB, `TSSM_RWHEAP_MB`), passed to `RwEngineInit` by `iSystem.cpp`, so RenderWare and librw pointers the game keeps in 32 bits survive as on the console (where RenderWare allocates from `iMemMgr`). 32-bit builds keep the C library's heap; `TSSM_RWHEAP=1` uses this one anyway |
| `iSaveFormat.h`, `iSaveFormat.cpp` | the save formats as data (docs/SAVES.md): the payload's walk and checks, its CRC, canonical <-> host byte order, `.gci`/`.gcs` parse and build, raw card images, the card clock, the port's own banner and icon |
| `iSaveStore.h`, `iSaveStore.cpp` | the save folder (root, slots, atomic writes flushed to the disk, backups, the one-process claim on it, the repair at startup of what a crash left: `iSaveStoreRecover`), import from GameCube files and cards (each save's level and progress reported, even on a look-only pass), export to `.gci`, zip and a Dolphin GCI folder; the interface the in-game Saves tab calls. `iSaveStoreAutoSaveSlot` (the slot the game autosaves to) is defined in `isavegame.cpp`, beside the game's save code |
| `iSaveZip.h`, `iSaveZip.cpp` | zips, for every save in one file: written stored, read stored or deflated (a small inflate, so a zip any tool made of a save folder imports) |
| `iSaveLE.h`, `iSaveLE.cpp` | the payload as the PlayStation 2 and Xbox store it (little-endian, and each multi-byte value of the bit stream least significant byte first): where those values are in `PLYR`, `CNTR` and a level's block, a level's saved objects counted out of its package (`iSaveHipScan`), and the conversion both ways, byte for byte (docs/SAVES.md section 6). No file system |
| `iSaveXbox.h`, `iSaveXbox.cpp`, `iSaveSHA1.h`, `iSaveSHA1.cpp` | the Xbox's save folder as data: the folder name from the save name, `SaveMeta.xbx`/`TitleMeta.xbx`, the player's XBE (title, the two picture sections, the certificate field kept in memory only), `keys.bin`, the title key and the HMAC-SHA1 signature, emulator or real (docs/SAVES.md section 7); SHA-1 and HMAC in-repo. No key is in the code and none is printed |
| `iSaveStoreXbox.cpp` | the store's side of both: the level packages found under the asset folder (any case, a mod folder's first) and scanned once, `iSaveStoreToLE`/`FromLE`, Xbox import from a folder gathered into a bundle (`iSaveStoreReadFolder`), Xbox export with either signature into a folder, a UDATA or an emulator's data folder; `tests/xsave_selftest.cpp` (`xsave_selftest`). Folder import and export walk plain paths (`iHostDirOpen`, joined names): a phone's `content://` folder pick is not one, and needs its own reader when that port takes this up |
| `iSavePS2.h`, `iSavePS2.cpp` | the PlayStation 2's save folder as data: the names, the card's clock, `icon.sys`, the filler, an icon made from the port's own art and the game's found in a package; `.psu` and a PlayStation 3's `.psv` read and written (the `.psv` signed with the stand-in or with the key values of the player's own PS3 key file), `.max` (LZARI) read; a memory card image formatted, listed, read and written file by file, with the per-page error-correcting code, and so a PS3's `.VM2` card too (docs/SAVES.md sections 8 and 9). No file system, and no key in the code |
| `iSaveAES.h`, `iSaveAES.cpp` | AES-128 (FIPS 197), one block at a time, its tables made from their definition, for the `.psv` signature; tested against the standards' answers in `xsave_selftest` |
| `iSaveStorePS2.cpp` | the store's side of it: what a file holds (`iSaveStorePS2Folders`), which icon an export writes (`iSaveStorePS2Icon`), export of a slot or a folder's three into a `.psu`, a `.psv`, a card file (copied to `.bak` first; a new `.vm2` is made without spare bytes) or PCSX2's folder-type card with its entry and index files; the PS3 key file (`iSaveStorePsvKeys`, `iSaveStorePsvKeysUsable`) and which signature a `.psv` carries (`iSaveStorePsvSignature`); import is `iSaveStoreImport`; tested in `xsave_selftest` and `tests/psv_sign_check.py` |
| `iSaveText.h`, `iSaveText.cpp`, `iSaveTextTable.cpp` | the load screen's "no saves" message (`LD NOGAMES TXT`, the Xbox disc's "No game saves present on the Xbox Hard Disk") rewritten in place to name the empty memory card slot, and the one holding the saves; and the save screens' warning as a setting (`[game] save_text`): every "Please don't turn off your Xbox console" / "Do not touch the Memory Card or the POWER Button" line of both discs, exactly, rewritten as it loads by a readXForm on the TEXT type (installed from `iAssetTypesInstall`, as treedome's text patch is) into a copy with only the warning changed; `tests/savetexttest.cpp` (`tssm_savetexttest`) |
| `iSaveCLI.h`, `iSaveCLI.cpp` | `tssm --saves`, `--import-save`, `--export-save`, `--check-save`, `--restore-save`, `--delete-save`, run from `iSystemInit` |
| `tests/save_selftest*.cpp`, `tests/save_selftest_prefix.h` | the `save_selftest` program: saves and loads through the game's own `xsavegame`/`xserializer`, round-trips `.gci`, card and zip (CMake target, `ctest`) |
| `iMod.h`, `iMod.cpp` | mods: the mods folder (one folder per mod, `mod.ini`, `mods.ini` load order), the override index (loose files, assets by ID or name and package, textures, sounds, movies, INI overlays), conflicts, the log (`mods.log`), and the API for a mod manager (list, enable, reorder, save, rescan). `docs/MODDING.md` is the modder's guide. Also every GameCube package's view, mods or not (`iModOpenPackage(path, true)`): each asset converted to the Xbox layout (`iGCSwap.h`) with its texture name back, mods' replacements on top, the views of the last level loads kept (32 views, 64 MB at most); a package whose table of contents does not hold together is a failure, never read as it is |
| `iModPackage.h`, `iModPackage.cpp` | a HIP/HOP with some assets replaced, at the file level so the packer, `xTextureManager`, sounds and cutscenes all see the same DICT: in place when the new bytes fit the old slot, otherwise the asset's layer is moved to the end of the stream; SNDI entries of replaced sounds follow (not in a GameCube package, `IMODPKG_GAMECUBE`). `iModPkgCheck`: a table of contents the packer can read without running off it (chunks that fit exactly, PCNT's counts, assets and layers inside the file, no missing or duplicate asset), asked of every mod package and, with exact counts, of every GameCube package; `iModPkgBuild` says whether a NULL view means "nothing to replace" or "unreadable" (`iModPkgStatus`) |
| `iModIni.h`, `iModIni.cpp` | `mod.ini`/`mods.ini` reading; overlays on the game's INI files (replace, add, remove keys by section) |
| `iModAudio.h`, `iModAudio.cpp` | replacement sounds to 16-bit PCM: WAV here, anything else through FFmpeg when the build has it |
| `iModTexture.cpp` | replacement images for textures by RenderWare name (PNG through librw's lodepng, DDS DXT1/3/5 and RGB(A), TGA, BMP), installed on `rw/texture.cpp`'s hook |
| `tests/modtest.cpp` | `tssm_modtest`: the mod system on its own, checked against real packages (`docs/MODDING.md`, "Testing") |
| `iGCPackage.h`, `iGCPackage.cpp` | which console's packer wrote a HIP/HOP, from its own PLAT chunk (`GC`, `BX`/`XB`, other), bytes only; `iFile.cpp`'s `iHipPlatform` and `iFilePackagePlatform` (cached per path) read files through it. Also the texture names the GameCube disc leaves out, written back from the asset names (`iGCPackageRestoreTextureNames`), and whether a model asset holds together as a RenderWare clump (`iGCPackageModelFits`, which a GameCube package's models must pass as it is converted, `iMod.cpp`) |
| `iGCSwap.h`, `iGCSwap.cpp`, `iGCSwapTable.inc` | GameCube assets byte-swapped into the Xbox layout, per asset type and DYNA subtype, with every count and offset checked against the asset. The table is generated by `tools/gcswap` from the decomp's own headers (32-bit layouts); the hand-written walkers (ANIM, the ATBL effects, CRDT, CTOC, CSN, DEST, DSCO, JAW, JSPINFO, MINF, PLYR) are beside it. After the BfBB PC port's gcswap (CC0); TSSM's tables are its own |
| `tests/gcswaptest.cpp` | `tssm_gcswaptest <GameCube files> [<Xbox files>]`: every asset of every GameCube package swapped against a guard page, cut short and damaged, and compared with its Xbox twin (`tools/gcswap/README.md`) |
| `tests/gcrwtest.cpp` | `tssm_gcrwtest <GameCube files> [<Xbox files>] [--fuzz N]`: every GameCube texture and clump read through `tools/librw/gc_*.patch` without a device, cut short and damaged, and compared with its Xbox twin (`docs/RENDERING.md`, "Changes to librw") |
| `iSndGC.h`, `iSndGC.cpp` | the GameCube release's sound table as bytes, nothing of the game: the SNDI header, its FSB3 banks (full and basic sample headers, DSP state per channel), the sounds by bank and sample as the console finds them, the cutscene tracks' DSP headers; read in place through a reader, every count, bank and sample checked against the asset |
| `iSndDsp.h`, `iSndDsp.cpp` | GameCube DSP-ADPCM, decoded a block at a time with the history kept, mono or stereo with the FSB3 banks' two-byte interleave; after the BfBB PC port's decoder (CC0) |
| `tests/gcsndtest.cpp` | `tssm_gcsndtest <GameCube files> [<Xbox files>] [--fuzz N] [--dump DIR]`: every GameCube sound table read and every sound and cutscene track decoded against a guard page, each compared with its Xbox twin (length, loudness over time), damaged tables read again |
| `gui/iGui.h`, `gui/iGui.cpp` | the Dear ImGui overlay: its context, F1 / Back+Start / three-finger toggle, the SDL event watch it listens through, `iGuiFilterPad` (no game input while open; buttons held at close stay hidden until released), the panel and audio-listener registrations other modules use. `docs/GUI.md` |
| `gui/iGuiRender.h`, `gui/iGuiRender.cpp` | the overlay's renderer: ImGui's DX9, DX11 or OpenGL 3 backend for the running librw device, drawn after the virtual screen's stretch and before the flip by taking over `rw::engine->device.showRaster` (librw itself is unchanged); D3D9 default-pool objects released before any reset (also through `iDeviceResetSetReleaseHook`); the window capture for `TSSM_GUI_CAPTURE` |
| `gui/iGuiLauncher.cpp` | the launcher: its own SDL window and SDL_Renderer before the game's, for the asset folder (SDL's native folder picker) and the startup-only settings |
| `gui/iGuiSettings.cpp`, `gui/iGuiTabs.cpp`, `gui/iGuiUtil.cpp`, `gui/iGuiInternal.h` | the Settings tab (through `iConfig*`), the list of tabs the overlay and the launcher both show, the About tab and its third-party notices, and what the tabs share (the look, the system's folder and file dialogs, whole-file reads and writes through SDL) |
| `gui/iGuiControls.cpp` | the Controls tab on the input layer's binding API (`iPadControls.h`): every row's controller and keyboard binding (replace, add, remove, type, unbind, default), shared-input marks, the `[input]` settings drawn from the settings table |
| `gui/iGuiSaves.cpp` | the Saves tab on the save store (`iSaveStore.h`): slots with level, progress, date, backups and the autosave slot; import through the system's file dialog (each save found sent to a slot of the player's choosing, replace only when asked, a question before the autosave slot); export of a slot as `.gci`, of every save as a zip or into a Dolphin GCI folder; backups and restore; delete |
| `gui/iGuiMods.cpp` | the Mods tab on the mod system (`iMod.h`): load order with on/off, arrows and drag to reorder, rescan, the global switch, details, conflicts, the log; `[assets] mod` below |
| `gui/iGuiCoop.cpp` | the Co-op tab and the co-op HUD layer (the partner's name tag, join/leave notices). `docs/MULTIPLAYER.md` |
| `gui/iGuiSelfTest.cpp` | `TSSM_GUI_SELFTEST`: the overlay over a test picture through the real present, with an optional window resize and a scripted virtual controller |
| `gui/iGuiNull.cpp` | `iGui.h` with `TSSM_GUI=OFF` |
| `iNetSock.h`, `iNetSockCommon.cpp`, `iNetSockWin32.cpp`, `iNetSockPosix.cpp` | online co-op's UDP sockets on the system's own API (Winsock2, POSIX): dual-stack bind or loopback, oversized and truncated datagrams dropped unread, `SIO_UDP_CONNRESET` off on Windows, numeric-only address parsing (no resolver). `docs/MULTIPLAYER.md` |
| `iNetWire.h`, `iNetCrypto.h`, `iNetCrypto.cpp` | the bounded little-endian reader and writer every network field goes through; SHA-256, HMAC, PBKDF2, HKDF, constant-time compare and the OS random source (BCryptGenRandom, getrandom) |
| `iNetProto.h`, `iNetProto.cpp` | the co-op wire format: the handshake packets, the M1 payload (PLAYER_STATE, PING, PONG, DISCONNECT), M2's SNAPSHOT (host to guest), SNAP_ACK (guest to host) and STALL, and M3's EVENT (the guest's hit and pickup claims, the host's damage and grants), REL_ACK and PICKUPS (host to guest); strict canonical parsing with each direction enforced; INPUT (reserved) refused; protocol 14's GHOST (either side) and its link's two ends (`GhostOut`, `GhostIn`) |
| `iNetGhost.cpp` | GHOST's body check (protocol 14, `docs/MULTIPLAYER.md` 19): only what the time trial ghost's own decoders take (`iGhostNet.h`); apart from `iNetProto.cpp` so the wire format itself has no game headers; `tssm_nettest` and `tssm_netfuzz` link `iGhostNet.cpp` and `iGhostData.cpp` for it |
| `iNetSession.h`, `iNetSession.cpp` | the host and guest sessions: stateless cookies, the PBKDF2/HMAC password proof both ways, HKDF session keys, HMAC-tagged packets with a 64-packet replay window, rate limits, wrong-password blocks, kick, keepalives and timeouts; the reliable layer M3's events go through (run by `iCoop.cpp`'s I/O thread) |
| `iCoop.h`, `iCoop.cpp`, `iCoopInternal.h` | the co-op service: `[coop]`, `TSSM_COOP_*`, `--host` / `--join` / `--coop-name`, the I/O thread that owns the socket (started only when a player hosts or joins), the mailboxes between it and the game thread, the build ID, the status and notices for the GUI. `iCoopInit` and `iCoopShutdown` are called by `iSystem.cpp` |
| `iCoopAssets.cpp` | the game-files hash both players must share (SHA-256 over the asset folder's packages and INIs and the mods in use), cached in the save folder (`coop_files.cache`) |
| `iCoopPuppet.cpp` | the game-side half of co-op, compiled with the game units: reads the local player, places the partner (interpolation 100 ms back, short extrapolation, snaps), drives and draws the partner with the idle character model (animation state set, never updated; the player's `BeforeAnimMatrices` callbacks off while it is evaluated), the guest's switch to the other character, the name tag's position. Called from `zGame.cpp` and `zScene.cpp` (one `PLATFORM_PC` line each) |
| `iCoopWorld.cpp` | co-op's shared world (M2), compiled with the game units: the level's table of shared things (enemies, movers, breakables), the host's delta snapshots and the guest's acknowledgements, the guest's posing of host-owned things (interpolated 100 ms back by the host's clock; breaks, respawns and death effects), the host's stand-in (an enemy's update with the host's player at the guest's place) and update cull near the guest, the guest following the host's level, no autosave while joined. `docs/MULTIPLAYER.md` section 5 |
| `iCoopPoseRows.h` | the rows of the guest's pose of a host-owned thing: the host's rotation scaled by the thing's kept row lengths, header-only with no game headers; `tests/poserowstest.cpp` (`tssm_poserowstest`) |
| `iCoopCombat.cpp`, `iCoopWorldInternal.h` | co-op's fights (M3), compiled with the game units: the guest's hits on the host's enemies as claims the host checks and applies, the enemies' hits on the guest (the stand-in's damage, projectiles) applied by the guest's own game, the guest's respawn beside the host instead of a lost chance, the host's pickups (which are taken, the guest's claims counted on the host). `iCoopWorldInternal.h` is its seam to `iCoopWorld.cpp`. `docs/MULTIPLAYER.md` section 6 |
| `iCoopFlow.cpp` | co-op's playing through together (M4), compiled with the game units: the host's level changes (the guest goes along, both start the level together), the host's cutscenes and fly-throughs on the guest (only the host skips them), the guest's portals and saves refused while in the host's level. `docs/MULTIPLAYER.md` section 7 |
| `iCoopLook.cpp` | co-op's characters and costumes (M4), compiled with the game units: switching at any time (the Co-op tab, LB), the costumes each player's own save has unlocked, the partner's outfit packs loaded with the level, and the partner's own model, built per level from the model its game says it wears. `docs/MULTIPLAYER.md` section 7 |
| `iCoopBowl.cpp` | protocol 18, compiled with the game units: each player's SpongeBowl balls on the other's screen. Sends this player's balls with its state (`zEntPlayerPcBowlBalls`, its pops and zaps) and draws the partner's 100 ms back with copies of this game's own scene balls that are never updated (they hit nothing), its pops, explosions, lightning and zaps; called from `iCoopPuppet.cpp` and drawn from `zScene.cpp` (`iCoopRenderPartnerBalls`, one `PLATFORM_PC` line). `docs/MULTIPLAYER.md` section 22 |
| `iCoopHud.cpp` | co-op's challenge counters and texts (protocol 7), compiled with the game units: the counters a level's texts show and the text boxes their logic writes, in one table on both games; in the host's level the guest's show the host's counts and texts (COUNTERS) and its own level does not count them. `docs/MULTIPLAYER.md` 13.4 |
| `tests/nettest.cpp`, `tests/netfuzzcore.h`, `tests/netfuzzcore.cpp`, `tests/netfuzz.cpp` | `tssm_nettest` (crypto known answers, the wire rules, loopback sessions with loss, hostile cases, a fixed-seed fuzz loop; run by `tools/regress.py`) and the libFuzzer harness `tssm_netfuzz` (`TSSM_NETFUZZ=ON`) |
| `iAssetWiden.h`, `iAssetWiden.cpp` | 64-bit hosts: copy-at-load widening of the asset types that keep pointers in 4-byte slots (ATBL, SGRP, LODT, COLL, CRDT, DEST, SHRP, LKIT, the scene-parameters DYNA, SPLN, the JSP info blocks) into the host's struct layouts, and iPtr32's handle table. The header says why and how |
| `iAssetHooks.cpp` | the packer side: `iAssetTypesInstall`, which `zAssetStartup` calls under `PLATFORM_PC`, wraps those types' `readXForm`/`assetUnloaded` in the game's handler table; the copies live in the low heap and are freed with their asset. `TSSM_WIDEN=log` lists every copy, `TSSM_WIDEN=0` turns it off; one summary line at exit. Nothing is installed on a 32-bit host |
| `tests/widentest.cpp` | `tssm_widentest <asset folder>`: every widened asset of every package walked the way the game walks it and checked against the disk bytes (1.25 million checks over the Xbox data), and iPtr32 |

The GUI also touches four existing files, each by a line or two: `iSystem.cpp`
runs the launcher after `iConfigLoad`, `iGuiInit` once RenderWare has started and
`iGuiShutdown` in `iSystemExit`; `iPad.cpp` passes each port's host state
through `iGuiFilterPad`; `iConfigTable.cpp` has the `[audio]` volumes and the
`[gui]` settings; `CMakeLists.txt` builds `third_party/imgui` as `tssm_imgui`
and turns on SDL's renderer and dialogs in the vendored SDL.

On the 0.9.4 base (`docs/MULTIPLAYER.md` 16) co-op also has `iCoopExtras.cpp` (a game unit:
the host's `frame_lock`, `spotlights` and `crowds` for the guest, through `iExtras.h`'s
`iExtrasSessionSet`), a row in `gui/iGuiTabs.cpp`'s tab list (the launcher shows the Co-op tab's
switches), and `iCoopPuppet.cpp` fills `iXboxWaterSetPartnerDraw`. `iCoopPuppet.cpp` and
`iCoopExtras.cpp` are part of the co-op version and include `iXboxWater.h` and `iExtras.h`, so a
platform branch that builds co-op needs 0.9.4's game code and those two headers.

Online co-op (`port/coop`, `docs/MULTIPLAYER.md`) touches: `iSystem.cpp`
(`iCoopInit` after the save folder is claimed, `iCoopShutdown` in
`iSystemExit`), `gui/iGui.cpp` (the Co-op tab, the HUD layer's frames with the
overlay closed, the overlay opening on the Co-op tab when a join has no
password), `iConfigTable.cpp` (`[coop]`), `CMakeLists.txt` (the sources,
`ws2_32` and `bcrypt`, `tssm_nettest`, `TSSM_NETFUZZ`, the build ID), and these
game files, each by `PLATFORM_PC` calls that return at once with co-op off:
`zGame.cpp` (`iCoopFrame` after the player update in `zGameLoop`),
`zScene.cpp` (`iCoopRenderPartner` after the player is drawn in
`zSceneRenderPreFX`; M2: `iCoopWorldGuestPose` in `zSceneUpdate`'s entity
loop, `iCoopWorldSceneExit` in `zSceneExit`), and for M2 `zNMECommon.cpp`
(`zMODEnemy::Timestep` / `PostTimestep`, `Damage`, `DeathFXKick`),
`zNMETypeTiki.cpp` and `zNMETypeStandard.cpp` (`Damage`, `SetCarryState`),
`xUpdateCull.cpp` (`xUpdateCull_DistanceSquaredCB`), `zEntPlayer.cpp`
(`zEntPlayer_Damage`, `zEntPlayerEventCB`) and `zSaveLoad.cpp`
(`zSaveLoadAutoSaveUpdate`); `docs/MULTIPLAYER.md` 5.8 lists them. M3 adds
`zNMECommon.cpp` and `zNMETypeTiki.cpp` (`Damage`: the guest's claims),
`zEntPlayer.cpp` (`zEntPlayer_PowerupLevel`, the damage functions and the
event handler during a stand-in, the end of a defeat), `zNMEHazard.cpp`
(`zMODHazard::Timestep`) and `zEntPickup.cpp` (`CheckPickupAgainstPlayer`);
`docs/MULTIPLAYER.md` 6.6 lists them. The GameCube build is unchanged by
them.

and from the sound work:

| File | What |
|---|---|
| `iSnd.cpp` | TSSM's iSnd on the Xbox sound data, and on the GameCube's (a GameCube table's effects, streams and cutscene tracks decoded with `iSndDsp`, with the history carried): gc/iSnd.cpp's voice rules (free-voice choice and stealing, loops moved to virtual voices when they lose their channel, streams never stolen, the dialog flag, volume times the category's damped level, pitch in semitones with doppler) over the Xbox SNDI tables and the mixer. Sound effects are decoded whole and cached; streams (SNDS) are read and decoded three seconds ahead into fed voices; cutscene tracks are fed from the cutscene's chunks and start on its first frame. The Settings tab's volumes, which the console does not have, are the mixer's voice groups (`iSndHostSetGroupGain`) and the movie's level (`iFMVAudioSetVolume`), under everything the game does about volume (`docs/GUI.md`). `TSSM_SND`, `TSSM_SNDMIX`, `TSSM_SND_DUMP`, `TSSM_SND_TEST`, `TSSM_SND_ROLLOFF` |
| `iSndXbox.h`, `iSndXbox.cpp` | the Xbox sound formats as bytes, nothing of the game: the SNDI table, Xbox ADPCM (decoded with the header sample first and the 64th code dropped, which the disc's data shows; treedome's BfBB decoder plays all 64 codes and clicks at every block edge), a package's table of contents, the sound records of a cutscene chunk, a WAV writer |
| `iAudioSDL.h`, `iAudioSDL.cpp` | the SDL audio subsystem shared by the mixer and the movie device: every device closed on `SDL_EVENT_WILL_ENTER_BACKGROUND` (on the game thread, before SDL pauses the audio) and opened from scratch on `SDL_EVENT_DID_ENTER_FOREGROUND`; a restart (all closed, `SDL_INIT_AUDIO` down to zero, all opened) on a removed playback device SDL will not move the game off (one of the game's own devices given up on, or any playback device on a driver that cannot move devices, as Android's) or a stall a user reports; on Windows, macOS, PulseAudio and PipeWire SDL moves both devices to the new default itself, and a removal restarts nothing unless two seconds later no playback device is left or SDL still holds a removed device (the game's sound is still on it: SDL could not open the new default, or none was named); failed restarts retried after 1, 2, 4, 8, 16, then every 30 s. SDL keeps a failed Android device as a zombie that plays nothing and cannot be reopened, and drops a failed restart of a paused AAudio stream, so this is the only way back |
| `iAudioSDLTest.h`, `iAudioSDLTest.cpp`, `iAudioSDLTestSDL.c` | `TSSM_TEST_AUDIO_RESTART=<moment>[+ms][*count[/gap]][@how]`: what leads to the audio restart, at a chosen moment (a frame, a movie's start, its sound running out, its close, a package load): an `SDL_EVENT_AUDIO_DEVICE_REMOVED` alone (`event`) or through the calls SDL's WASAPI backend makes when Windows reports the device gone (`lost`) and names a new default (`swap`, `default`) or one SDL cannot open (`swapfail`), or another device gone (`other`), or every device gone (`alllost`), or Android's put-away (`bg`), or SDL dropping the game's own devices (`drop`) or a device that stopped taking audio (`stall`), the last two paired with `default~r` to start a restart while SDL moves the devices; every audio device event is logged with its device's name, and about once a second a `level` line gives the mixer's callbacks and loudest sample and the frames the movie's device has taken. The `SDL` file is compiled into SDL3-static (Windows, SDL from `third_party`) because it needs SDL's private structures; nothing on the machine changes |
| `tests/sndtest.cpp` | `tssm_sndtest`: the tables, decoding, the mixer and the cutscene feed on one package of the user's own data, offline (or on the device at zero gain with `--device`) |

## Stubs, gaps and known divergences

Each says at its site what it does not do.

- **The Patty Wagon above 60 fps drives as at 60** (a port fix; `zCar.cpp`,
  `zEntPlayerCar.cpp`, under `PLATFORM_PC`). `zCar::CarUpdate` adds its
  acceleration (the 0.6 push, the 0.2 gravity, grip, damping) once a step
  with no time factor, and a frame up to 1.5/60 s is one step. Neither
  console runs the car above 60, so at 120 fps the port's car was 1.6 times
  as quick off the line and fell twice as fast. A frame that is one step
  shorter than 1/60 s, while the pacer runs above 60 or uncapped, now scales
  those amounts by `stepDt * 60` (`iTimeFrameShare`), and the bun's bounce
  (`UpdateVirtualBunTop`, once a frame) the same way. At a cap of 60 or below
  the share is exactly 1 and the car is the original, bit for bit.
  `docs/EXTRAS.md` has the measurements.

- **A frame that came on time runs on a steady frame time** (a port fix;
  `zGame.cpp` under `PLATFORM_PC`, `iWindowGameFrameTime`, `iSteadyFrame.h`).
  The game's measured frame time wobbles by microseconds, and at exactly 60
  or 120 fps an enemy's `time + dt >= duration` end check falls on a frame
  boundary, so about one hurt or death end in five played its animation
  once more. Every frame within a quarter of the period that paced it now
  gets the on-time frames' average, a ten-thousandth long: the ends come on
  the console's frame (each console frame is one NTSC retrace, a thousandth
  longer than 1/60 s). What that gives too much or too little is kept as a
  running total and paid back at three eighths of a period, and a scene over
  budget moves the average to its own rate, so the game's clock runs 6 ms a
  minute ahead of the wall clock and is otherwise within three eighths of a
  frame of it under any load. Frames more than a quarter off and no cap keep
  the measured time; pacing and pictures are unchanged (`docs/PACING.md`).

- **The save screens name this platform by default** (`[game] save_text =
  auto`, `iSaveText.h`): "Please don't close the game." on a PC where the Xbox
  disc says "Please don't turn off your Xbox console". `xbox` and `gamecube`
  give each disc's own line, word for word. Only those lines change.

- **A level's missing HOP** is gone without a word, as in retail
  (`zSceneLoadPackFile`, `iFileOptionalPackage`): a mod's level can be one HIP.
  The port stops with the missing-file message where retail would crash
  later: a HOP that is there but cannot be opened (cut short), or missing for
  a level whose HIP has no world (JSP) of its own or is not a package. A HOP
  that opens but holds no game data still crashes later, as in retail.

- **The GameCube's 30 fps levels run at the cap by default**, as on the Xbox
  (`[extras] frame_lock = xbox`). `gamecube` holds them as the GameCube does
  (`docs/EXTRAS.md`).

- **The screen swirls while the Sonic Wave Guitar's wave is steered** by
  default, as on the Xbox (`[extras] guitar_distortion = xbox`, `iXboxDistort.h`),
  and the guitar's HUD is then drawn after the screen effects, as the Xbox
  draws it. `gamecube` draws no swirl and keeps the GameCube's order
  (`docs/EXTRAS.md`). One difference from the Xbox is deliberate: the swirl is
  drawn at the picture's own size, without the Xbox's trip through a 512x512
  picture, which would blur a large picture.

- **The SpongeBall keeps its full speed at low frame rates** (a deliberate,
  port-only difference; `zEntPlayer_BoulderVehicleSteps` in
  `zEntPlayer.cpp`, under `PLATFORM_PC`). On a device that cannot keep about
  45 fps, or with the frame rate cap below that, the ball now rolls as fast
  as at 60. The original slows it: the game moves the ball once a frame with
  the whole frame time, and `xEntBoulder_Update` stops a move longer than half
  the ball's radius (0.229 units on the ground), so its top speed is about
  `min(10, 0.229 / dt)` units a second: 7 at 30 fps and about 5 at 20, while the
  breakaway platforms of BL01-BL04 keep counting real time and break under the
  player. The GameCube runs these levels at 60, where the limit never acts. A
  frame longer than 1/48 s is now run as the fewest equal steps of at most
  1/60 s, each the steering push and `xEntBoulder_Update` as one 60 fps frame
  does them. The steady pushes the vents of BL04 give the ball once a frame
  (`zVent.cpp`, `xEntBoulder::force`) are given to every step, so a vent lifts
  and pushes the ball as at 60; a one-off kick (`instForce`) is given once.
  Frames of 1/48 s or less (a steady 60 fps and faster, a 60 Hz frame that
  comes late by a few milliseconds, 50 Hz) are one step with the whole frame
  time, exactly as before; a single longer frame at 60 (a hitch, the first
  frame after a SpongeBall level loads) is stepped too, so it covers the
  ground a 60 fps frame would. Everything else (the platforms' timers, the
  vents' own timers, the triggers, the camera, the check for the platform
  under the ball) still runs once a frame, so on a slow frame those checks
  look at a longer move (0.67 units a frame at 15 fps at full speed, against
  0.17 at 60): a very thin trigger, or a breakaway block the ball touched only
  in an earlier step of the frame, can be missed, as on foot at that rate.

- **Sound** (`iSnd.cpp`) is TSSM's console iSnd rewritten over the Xbox data
  and the mixer, not the console's FMOD code (the Xbox disc has no FMOD banks).
  Where it knowingly differs from the console: streams start at once rather
  than after FMOD opens them one at a time; a cutscene track starts on the
  cutscene's first frame (`iSndStartStereo`, empty on the console); FMOD's 3D
  panner is an equal-power pan on the listener's right axis, with no distance
  attenuation as FMOD's rolloff factor 0 had (`TSSM_SND_ROLLOFF=1` adds an
  inverse-distance falloff); Dolby Pro Logic II is mixed as stereo; the cave
  reverb is iSndReverb's I3DL2 reverb set to FMOD's numbers, not FMOD's
  algorithm. A cutscene whose sound starts but which is destroyed before its
  first update keeps a silent held voice until the scene's sounds stop (the
  console keeps its stream open the same way). Run on x86 and x64: the menu
  music, menu sounds and speech, the BB02 cutscene's track (fed in full, the
  same samples tssm_sndtest extracts) and the level's sounds; with
  `TSSM_SND=<n>` the two widths log the same tables and plays (only the menu's
  randomly chosen speech lines differ from run to run).
- **iAsync: no second thread, and the loading screen is drawn all the same.**
  On the console a thread woken by the retrace stops the load and draws one
  whole frame, sixty times a second. Here the game thread draws that frame
  itself where a piece of the load ends: `iFileRead`, `iFileAsyncService`
  (once per `xSTLoadStep`), the RenderWare readers (texture dictionary,
  clump, atomic, world) and, under `PLATFORM_PC`, `zSceneInit` (after its
  preparation, after each object type and after the enemies) call
  `iLoadFramePump`, and `iAsync.cpp` draws one pass
  of `zAsync::RenderThread`'s loop when a sixtieth of a second has gone by,
  with the console's own rule for skipping a frame (a camera open, or scratch
  memory in use). What differs:
  - A frame can only start at a pump, so the screen stands still through a
    piece of the load that reaches none. On the PC the longest is in the
    scene's set-up after the last package is read: `zSceneInit`'s preparation
    before the objects are made, about 29 ms of BB02's 105 ms in an x64 Debug
    build, then the enemies (17 ms) and the simple objects (6 ms). The longest
    wait between two frames is 28 to 47 ms over six levels (it was 64 to 101
    ms before `zSceneInit` had its pumps). `TSSM_TEST_LOADLOG=2` lists the
    stretches.
  - A loading frame's flip does not wait for the display, is not paced, is not
    counted as a frame (`TSSM_INPUT`, `TSSM_CAPTURE_FRAMES`, `TSSM_EXIT_AFTER`,
    `TSSM_PERF` and `TSSM_GUI_OPEN_AT` keep their numbering), and the overlay
    is not drawn on it. The window is pumped, so it answers the system and its
    close button through a load.
  - The next frame waits until the load has had nine times the last frame's
    cost, or a quarter of a second if that is sooner: the screen takes at most
    a tenth of a load while a frame costs under 28 ms, and one slow frame
    cannot hold it still for seconds.
  - There is no minimum time: as on the console the screen goes when the load
    ends, which on a fast PC is after a handful of frames.
  - Each loading frame adds one to `gFrameCount`, as the console's thread
    does, and how many a load draws depends on timing here as there (4 to 6
    at real speed). `zSurface.cpp` takes a texture animation's phase from
    that count, so if a test frame ever differs from run to run just after a
    load, look here first.
  - `iAsyncSuspend`/`iAsyncResume` (the console's disc-error screen) do nothing.

  **For another platform's port** (Android, Switch, 3DS): `iAsync.cpp`,
  `iLoadFrame.*` and the pump calls come over unchanged. Its `tssm_rw` list
  needs `iLoadFrame.cpp`. Its present must honour "no wait for the display" on
  a loading frame (`RwCameraShowRaster` drops `rwRASTERFLIPWAITVSYNC`; a
  backend that waits regardless costs the load up to a refresh per frame), and
  anything it draws at the present (a touch overlay, a second screen) should
  ask `iLoadFrameDrawing()` first. A backend that rebuilds something when
  the wait changes (Vulkan's swap chain) must keep its wait as it is on a
  loading frame instead. On a slow machine, check the stretches with
  `TSSM_TEST_LOADLOG=2`; a long one in shared game code takes an
  `iLoadFramePump(iLOADPUMP_SCENE)` call behind `PLATFORM_PC`, as
  `zSceneInit` has (the first candidate is its preparation, which has one
  pump at its end and none inside).
- **iFMV: the movie-texture path** (`iFMVOpen`/`iFMVClose`, xFMV.cpp's direct
  Bink calls) is not ported; `iFMVOpen` returns NULL. The game's data never
  takes it: neither data set has a `BINK` asset, and every PlayMovie link goes
  to a dispatcher, which plays the movie full screen (`docs/RENDERING.md`).
  Subtitles in `iFMVPlay` are not drawn.
- **Lens flares**: the occlusion test reports every flare hidden (no occlusion
  query in the librw fork yet). No package of either data set has a lens flare
  source, so the console draws none either (`docs/RENDERING.md`).
- **TSSM's screen passes** are PC passes behind `i*` functions:
  `xFXHighDynamicRange` (the glow) calls `iHDRGlowRender` and `xScreenWarp`'s
  draw calls `iScreenWarpRender` under `PLATFORM_PC`; `docs/RENDERING.md` has what each does on the console and here,
  and `video.hdr_glow` and `video.screen_warp` turn them off. treedome's own
  passes (glow, distortion, snapshot) are imported but switched off: they draw
  BfBB's Xbox effects.
- **xShadow's frame-buffer corner save and restore** is skipped on PC
  (`PLATFORM_PC` in xShadow.cpp). On the console the
  shadow camera renders into the top-left 128x128 of the EFB, so
  `ShadowCameraUpdate` copies that corner into `gc_saveraster` first
  (`GCSaveFrameBuffer`) and draws it back with ONE/ZERO blending afterwards
  (`GCRestoreFrameBuffer`). librw gives the shadow camera its own render
  target, so the picture is never touched; before the change the restore drew
  the never-filled raster as a black square over the corner of every frame
  with a shadow. The render states around the skipped draw are still set.
- **JSP node lights** are not tied to JSP atomics on PC (xJSP.cpp skips the
  dummy world-sector link under `PLATFORM_PC`; librw's atomic has no sector
  list). Another way to light them is needed.
- **zSpotlight's cone strip**: librw builds triangle lists and never calls a
  custom tri-strip method (`rw/tssm.cpp`), so the cone draws from its triangle
  list.
- **Memory-card calls** (`stubs/dolphin_card.cpp`): `CARDProbeEx` answers the
  two folder slots `isavegame` keeps; the boot check's format and delete path
  is stubbed, and is not reached because `isavegame` never reports a broken
  card.
- **iTRC**: no disc-error screen, no reset button; `ResetSystem` exits.
- **iSystemInitRWFailSafe/ExitRWFailSafe**: empty (they bracket the disc-error
  screen's RenderWare use on the console).
- **iFileGetSectorSize** answers 32, the console's; whether the Xbox packs'
  `TEXS` sector numbers use the same unit is unchecked.
- **iSystemGetWidthHeight** answers the configured render size instead of
  512x480 (the console's framebuffer, stretched by the VI).
- **iDrawSetDisplayOffset** (PAL picture position) does nothing.
- **iSGIsGameCorrupt** checks the save's header (magic, version, size); like
  the console's check it leaves the checksum to the load.
- **64-bit**: `xMemoryManagerGeneral::FreeNode` is 24 bytes on a 64-bit host
  while `AllocatedNode` is 16, and the allocator turns one into the other in
  place. Checked: nothing allocates from `MemoryManagerMulti` on the PC
  (RenderWare has its own heap, `iMemMgrMalloc` has no caller), so the general
  heap only ever holds the free node `Init` makes. It would have to be fixed
  before anything allocated there. Pointers stored in `U32`s are counted by
  `tools/pcprogress.py` (the "width" column): one is left, the documented
  `iSndGroupHandle` cast in `xSnd.h`.
- **Retail COMMON globals** have no definition in any source file (they are
  linker COMMON in the GameCube build); `common.cpp` defines them on PC. The
  opposite case, objects defined in a header several wads include (`gUIMgr`,
  `sSorted`, `zSaveLoadGameTable`), is `WAD_COMMON` in `include/types.h` (a
  C++17 inline variable on hosts).
- **64-bit: RenderWare allocates below 4 GB** (`iLowHeap.h`). Phase 1's x64
  boot stopped in `PKR_getmem` (xpkrsvc.cpp), which rounded an `RwMalloc`
  pointer through `(U32)(S32)` when `RwMalloc` was the C library's. The cast is
  `UPtr`, and the heap keeps every other RenderWare
  pointer the game stores in a `U32` exact. Asset data with 4-byte pointer
  slots (the "copy-at-load" markers) is widened as it loads
  (`iAssetWiden.h`), except the two structs also read out of cutscene stream
  buffers, which keep a 4-byte `iPtr32`. Two element sizes written as 4 were
  pointer arrays (`xAnimFileNewBilinear`, `xGroupInit`); the game code now
  sizes them with `sizeof`. With those, x64 plays as x86 does: boot, menus,
  the save, story1.bik, BB02's opening cutscene and gameplay, the frames
  matching x86's (`tools/regress.py`). Not covered: MPHT, CRV, VOLU and SPLP
  assets (none in the Xbox data; a 64-bit load of one is reported).
  Every allocator the game sees is below 4 GB (game arena from 0x04000000,
  RenderWare heap at 0x0C000000), and `iMemCheckLow` (`iMemMgr.h`) stops the
  game if iMemMgr or iLowHeap ever returns memory above it.
- **`iFileLoad`** allocates with `RwMalloc`, as the console's does, because
  its callers free with `RwFree` (zMainReadINI).
- **`s32`/`u32`** are `long` in `include/types.h` on every host, which is 64
  bits on LP64 (Linux, Android, macOS). Windows is LLP64 and unaffected.
- **Sorts that subtract two texture pointers** (`compare_buckets` in
  xParticleBatch.cpp, `compare_decals` in xDecal.cpp, `compare_types` in
  zSmoke.cpp) compare the addresses under `PLATFORM_PC`. The console's compiler
  really divides by `sizeof(RwTexture)`, so for two real textures the sign is the
  address order. A NULL texture is the one difference: the console's addresses
  are above 0x80000000, so its wrapped difference sorts NULL last, and the port
  sorts it first. Optimizing clang and gcc treat a pointer difference as an exact division,
  which is only true inside one array: the sign came out wrong, and the bucket
  quicksort, which relies on its comparison to stop it, ran off its array on
  32-bit builds. A debug (-O0) build really divides, so it never showed. These
  three are the only pointer differences in the game's code between separate
  objects where the divide is not a power of two (the compiler's own IR, every
  `sdiv exact`, checked by hand).

## Not imported from treedome (BfBB-specific)

`menu/` (BfBB's code-built menus), `iAssetOverride` (code-built packages; TSSM's mod support, `iMod*`, replaces assets at the file level instead), `iHipoly*`, `iToon`,
`iEnvNormals`, `iDayNight`, `iTour`, `iCheats` (BfBB's cheats; TSSM's own `iCheats` is written for
this game, `docs/CHEATS.md`), `iFixes`, `iTextPatch` (TSSM's
prompt rewrites are `iPadPrompts.cpp`),
`iHostWords.h`, `iSoundtrack`, `iMenuFrame`, `iLoadScreen`, `iLoadTransition`,
`iScreenBleed`, `iDrawDist` (TSSM's is written for this game: `docs/RENDERING.md`, "Draw distance"), `iFont`/`iFontTexture` (TTF text), `iPadGlyph`
(TSSM draws its own glyphs in `iPadPrompts.cpp`),
`iSnd.cpp` (BfBB's Xbox sound front end: TSSM's is written for TSSM's
xSndMgr; `iSndData.cpp` is adapted, above), `iCollide.cpp`/`iCollideFast.cpp` (TSSM has neither), `configurator/`
(wxWidgets; optional), `res/` (BfBB's
icon and button glyphs), `tests/` (BfBB's interface tests), `bfbb_main.cpp`
(became `tssm_main.cpp`), and treedome's own docs (`README.md`, `PORTING.md`,
`LINKING.md`), whose lessons apply here and are worth reading in the treedome
checkout.

## Measuring

    tools/pcprogress.py [--link] [--files] [--errors N] [--build build-pc]
    tools/pcimport.py --check
    tools/pcstubs.py [--check]
    build-pc/tssm_sndtest <package> <out folder> [sounds] [--device]
    build-pc/tssm_widentest <asset folder> [--verbose]
    tools/regress.py --assets DIR --reference DIR --out DIR [--build] [--update-reference]

`pcprogress.py` compiles every unit CMake compiles, counts errors per unit and
per file (wad-aware), counts pointer-width casts separately, and with `--link`
links what compiled and lists what is undefined. `pcimport.py --check` says
which treedome copies, gc copies and shadowed shared files have drifted.
`pcstubs.py` rewrites `stubs/STUBS.md`, the stub inventory, from the source.
`tssm_sndtest` runs one package of the user's own data through the sound code
without the game and writes WAV files to the folder it is given.
