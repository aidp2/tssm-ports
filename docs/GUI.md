# The PC port's GUI: launcher and in-game overlay

TSSM Dehydrated, the PC port of The SpongeBob SquarePants Movie, has its own interface for everything the console never
had to ask: which renderer, which window mode, where the game's files are, which key does what. It is
drawn with [Dear ImGui](https://github.com/ocornut/imgui) (MIT), pinned as the `third_party/imgui`
submodule at release **v1.92.9b**. Dear ImGui runs on Windows, Linux and Android, and it handles touch.
wxWidgets, which the BfBB port's configurator used, cannot run on Android.

There are two parts, and they never run at the same time:

- **The launcher** is a window shown before the game's own window opens. It has every tab the
  overlay has, so every setting can be changed before the game starts, and the folder with the
  game's files is chosen there.
- **The overlay** is drawn over the running game. It has Settings, Enhancements, Controls, Saves, Mods, Co-op,
  Cheats, Codes, Developer, Game files and About tabs.

The two show the same list of tabs (`gui/iGuiTabs.cpp`): a tab added later is in both.

Both read and write `config.ini` through the port's config layer (`iConfig.h`). A setting changed in
the GUI and a setting typed into the file by hand are the same thing.

## For players

### Opening and closing the overlay

| Action | Opens or closes the overlay |
|---|---|
| **F1** | yes. The key is set by `[gui] key`. |
| **Back + Start** on a controller | yes. Hold Back, then press Start. Turn it off with `[gui] pad_combo`. |
| **Three fingers** touching the screen together | yes. They must land within a quarter of a second. |
| **Esc** | closes only |
| **Resume** | closes only |

On the Switch - and + open it (or three fingers, or `[gui] key` on a USB keyboard), B chooses, A
goes back and L/R change the tab; docs/SWITCH.md, "The settings window", has the rest.

On the 3DS the overlay is on the bottom screen, the game stays on the top one, and START + SELECT
(in either order) open and close it; B chooses, A goes back, L/R change the tab, and a tap works too.
docs/3DS.md, "The settings menu (bottom screen)", has the rest.

The game does not take input while the overlay is open.

The overlay's own controls:

- **Mouse:** click as usual.
- **Keyboard:** arrow keys, Enter and Esc.
- **Controller:** the D-pad or left stick to move, A to choose, B to go back.
- **Touch:** tap as with a mouse.

The game keeps running behind the overlay, but it gets no input until the overlay closes. Buttons held
when the overlay closes stay hidden from the game until you let them go. Without this, the Start of
Back+Start would reach the game as a fresh press and open the pause menu.

**Quit game** asks first, then closes the game the same way the window's close button does.

### What applies when

Most settings take effect immediately:

- window or borderless
- vertical sync
- the frame-rate cap
- field of view
- the HUD position and its edge margin
- the glow and the screen warp (`docs/RENDERING.md`)
- camera speed
- stick deadzone
- the controls
- the save screen text
- the draw distance
- the enemy clouds

These settings take effect at the next start, and are tagged **restart**:

- the renderer
- the aspect ratio and the render size
- anti-aliasing
- the Direct3D 9 path
- exclusive fullscreen
- touch controls
- intro movies
- the game and save folders
- the mod folder

The Xbox extras' spotlights, crowds and water (`[extras]`) take effect when the next level loads.

### The tabs

- **Settings:**
  - **Display:** renderer, window mode, aspect ratio, render size, anti-aliasing, vsync, frame-rate cap, enemy clouds,
    field of view, glow and screen warp. Three of the settings say what they cost, in a line
    under the control:
    - **Frame rate cap** above 60 (a number, or "Display rate" on a 90, 120 or 144 Hz screen) says
      how many times the work of 60 that is. The game draws and simulates every frame, so the work
      per second goes up with the rate, and so do a phone's heat and battery use. Measured on a
      120 Hz phone at 2340x1080 with 4x anti-aliasing, four minutes at 120 took the chip from 37 to
      49.5 C and still rising; at 60 it levelled off at 41 C. "No cap" says the same. Movies play
      at 60 at most whatever the cap (`iWindowSetFrameRateCeiling`): they are 30 frames a second
      or less, and above 60 the player only showed the same picture again.
      Below 60 (the "30" choice, or a device that cannot keep up), the game moves and checks
      everything in bigger steps, as the original does. One thing is changed on purpose: on a
      device that cannot keep about 45 frames a second the SpongeBall keeps its full speed. The
      original game slows it at those rates, while the falling blocks of the SpongeBall levels do
      not slow, so the player fell through them; the port gives the ball the steps it would have
      had at 60 (`src/SB/Core/pc/PORTING.md`, known divergences). At a steady 60 and faster nothing
      changes.
      On Android, with vsync on and the cap at or above the screen's rate ("Display rate" is),
      the screen's own refresh paces the frames, and the cap's timer only stands behind it in case
      vsync does not wait (`iWindowPaceFrame`): two clocks at nearly the same rate drift against
      each other, and a frame that fitted was then shown a refresh late. On a desktop, where a
      variable-refresh monitor or the compositor does not hold the rate, and under the screen's
      rate anywhere, the timer paces as before.
    - **Anti-aliasing** says when the GPU gave fewer samples than asked (most phones give 4x for
      8x), and that it costs GPU time in every frame otherwise.
    - **Render size** says that a bigger picture costs more GPU time in every frame.

    Under the frame-rate cap, **Enemy clouds** (`[gameplay] enemy_clouds`) chooses how the
    Fogger's breath and the Slammer's dust follow the frame rate, with a note under the row that
    is always shown and a (?) with the details. The original game makes them a little every
    frame, so above 60 they shrink and can miss you, and at 30 in a 60 fps level they grow
    (GitHub issue 2, `docs/PACING.md`). **Original** keeps that, exactly as 0.9.9 and the
    original code did. **Same size at every frame rate** (the default) gives them the size they
    have at 60, or at 30 where "30 fps levels" holds a level at 30. **GameCube sizes** is Same
    size, except that in the six levels the GameCube runs at 30 (the driving levels, Bubble
    Blowing Baby Hunt and Google-Eyes and Smelly Knick Knacks) the clouds have the GameCube's
    bigger size also when the port runs those levels faster. In any other level at 60 the three
    are the same. It applies at once. On the 3DS the middle choice is named **Same size** and the
    note is one line ("At 30 fps the original game's enemy clouds grow. Same size keeps them as at
    60."), the GameCube sizes detail in its (?): there the cap is 30 or 60, so the original's clouds
    grow at 30.
  - **Audio:** master, music, effects and movie volumes, all live. Music is the game's music,
    Sound effects its effects and speech, Movies the movies and the cutscenes, whose tracks are one
    mix of speech, music and effects. Master scales all of them. The game's own music and effects
    volumes, in its options menu, stay separate from these and apply on top; its effects volume
    covers the movies and cutscenes as well, as on the console.
  - **Game:** the save folder and the **save screen text**: what the save, load and
    New Game screens ask you not to do while the game saves (`[game] save_text`). It applies at
    once, to a screen already showing too.

    | Choice | Says |
    |---|---|
    | Automatic (the default) | this platform's own words: PC "Please don't close the game." (Android, Switch and 3DS builds have their own) |
    | Xbox (original) | the Xbox disc's line, "Please don't turn off your Xbox console." |
    | GameCube (original) | the GameCube disc's line, "Do not touch the Memory Card or the POWER Button" |
    | PlayStation 2 | the US PS2 disc's line, "Do not remove memory card (8MB) (for PlayStation®2) in MEMORY CARD slot 1, or the DUALSHOCK®2 analog controller, or reset/switch off the console." |
    | Any console | "Please don't turn off the power or quit the game." |
    | PC, Android, Switch, 3DS | that platform's words, on any build: "Please don't close the game.", "Please don't close the app.", "Please don't close the game or turn off the console.", "Please don't turn off the power or close the game." |

    Xbox and GameCube are the discs' own words. With the Xbox disc's files, Xbox leaves every line
    exactly as the disc has it; with the GameCube disc's files, GameCube does. The other disc's
    choice puts its words into the same lines. Only these lines change, and only their warning: the
    rest of each line ("Saving Game.....", "Would you like to create a game save...") stays the
    disc's, and no other text in the game is touched. The PS2 wording is the US PS2 disc's own
    line, with the controller's name written in where the PS2 program fills it in itself; the
    slot reads "slot A" with the GameCube disc's files (`src/SB/Core/pc/iSaveTextTable.cpp` keeps
    it in one place).
  - **Game files:** the folder, with a folder picker and a check of what is in it. The check
    names the release it found: Xbox, GameCube or PlayStation 2.
    - **Differences with PlayStation 2 files:** the sound is mixed as the PS2 mixes it, so music,
      speech, menu sounds and cutscenes, which play in the centre, are about 3 dB quieter than a
      sound panned fully to one side, and sounds in the world fade out with distance.
  - **This window:** overlay size, the key that opens it, the controller shortcut, when the launcher
    shows, and where `config.ini` is.
- **Enhancements** in the launcher and in-game settings contains these options.
  - **Window and taskbar icon** on Windows lets you choose a PNG or restore the built-in picture.
  - **Startup** can skip the copyright screen and logo movies, or the logo movies alone.
    **Skip all movies** skips every fullscreen video, including story movies and the startup
    logos, starting with the next movie. All three checkboxes are clear by default. In co-op
    each player's own: each game plays its movies by itself, so skipping one is like pressing
    X in it. A guest still sees the host's story movies, which the host starts and skips for
    both; the setting skips the movies the guest plays alone (MULTIPLAYER.md 29).
  - **View: Draw distance** (`[video] draw_distance`): how far away scenery and objects stay in
    the picture. **Original** (the default) is the game's own distances, where things pop in and
    out. **1.5x**, **2x**, **3x** and **4x** draw them that much farther and keep their full
    model that much longer; **Far** draws them up to where the view or the level's fog ends. Fog
    stays as each level has it. Only the picture changes: enemies, characters, pickups and moving
    props stop moving where the game stops them, and the game plays as before. It applies at once.
    The 3DS offers Original and 1.5x. What it reaches, and what it costs, is in `docs/RENDERING.md`
    ("Draw distance").
  - **HUD** sets its position and edge margin, and whether a HUD at the screen's edges stays there while the game is paused (off by default).
    **Race timer: In 60ths of a second** (off by default) shows the timer of the races and timed
    challenges as minutes:seconds:60ths, such as 1:05:30, instead of minutes and seconds. Only the
    text changes; it applies at once.
  - **Time trials** (`[ghost]`, `docs/GHOST.md`): **Time trial ghost: Race against my best run**
    (off by default; **Ghost: Race my best** on the 3DS, Switch and Android). In Mindy's Patty
    Wagon and sliding challenges your best run is drawn as a see-through copy of you to race
    against; it has no collision, no sound and changes nothing in the game. A faster finish
    becomes the new best, kept in a file beside the save (the save itself is unchanged). It counts
    from the next start of a challenge; turned off, a ghost is hidden at once. **Co-op ghost**
    (only in a build with co-op): **Fastest player** (the default: both players race the ghost of
    whoever has the better time for that challenge) or **My own**; the host's choice is the
    session's (a guest's row shows it, greyed), and a partner's ghost is never saved. **Saved
    ghosts** shows how many the save in use has and deletes them after a second press (**Yes,
    delete**).
  - **Camera** (each off by default): **Frogfish**, **Dennis (first)**, **Dennis (second)** and
    **King Neptune**, each with **Keep my camera (no boss camera)**: that fight keeps your own
    camera instead of the boss camera that holds the boss in view. The Frogfish's camera swing to
    the tongue is skipped too; King Neptune's view through his scope, when he aims, stays. A box
    changed during a fight is in force by the time the fight is retried. Unlike the community codes
    these come from, the camera stays off after dying and retrying (the respawn put the Frogfish's
    camera back).
  - **Xbox extras:** the features of the Xbox release that the GameCube release cut, each a choice
    between the two (`[extras]`; `docs/EXTRAS.md`). **All Xbox** and **All GameCube** set every
    one. **Glow** (the Xbox's wide glow, stronger in some levels, or the GameCube's)
    applies at once and is greyed out while Display's Glow is off. **Spotlights** (the moving
    spotlights of No Cheese!, Bubble Blowing Baby Hunt and Turn the Tables on Plankton on, every
    spotlight lighting what it shines on and with a lamp flare; or those lights off and every
    spotlight a cone only), **Fish crowds** (the crowds of No Cheese! and Sandwich Driving 101
    move, or stand still) and **Water** (the Xbox water of SC02's tanks and B301's sea, with
    reflections, refraction and ripples; the PS2's there instead, a rolling wave surface; or the
    GameCube's; its note says the two extra pictures it draws per water area) apply when the next level loads and are tagged **next level** until
    then; **Sonic Wave Guitar** (the screen swirls while you steer the wave, or no swirl) applies
    at once; **30 fps levels** (the six levels the GameCube holds at 30) applies at once, and says
    that the Patty Wagon drives as at 60 either way. A row says why when the level in play cannot
    give the Xbox version (GameCube files, Direct3D 9's fixed path, and for the water and the
    guitar's swirl also their own reasons, such as Vulkan: `docs/RENDERING.md`, "Water";
    `docs/EXTRAS.md`, "guitar_distortion"), and what `config.ini` has
    when its value is unrecognized (the default is used). The Android and Switch
    versions do not have these rows yet; they come with a later update. The 3DS shows none of
    them either (its defaults are the GameCube versions until each is timed on the console).
  - **Gameplay changes**, at the end of the tab: settings that change how the game plays, each off
    by default (off, the game plays as the original). In co-op a joiner plays with the host's, all
    but the Manliness sound: its rows show the host's, greyed, under a line saying so, and its own
    are back when the session ends (`docs/MULTIPLAYER.md` 17):
    - **Raise Manliness Point cap to max** (`[gameplay] manliness_max`; "Manliness cap: Raise to
      max" on the 3DS) raises the cap from 99,999 to
      4,294,967,295, the most the game's 32-bit counter holds. Up to 99,999 the HUD counts as in
      the original; past it, its number goes straight to the new total with one start sound
      (none when muted) instead of counting up with a sound per point. It changes the save's point count: a save
      keeps the bigger number, and with this off it is cut back to 99,999 (the game's own cap)
      when the save loads, or at the next point change if it is turned off in play. Upgrades
      still stop at the original 14. Applies at once.
    - **Mute Manliness Point sound** (`[gameplay] manliness_quiet`; "Manliness sound: Mute" on the
      3DS): the Manliness Points counter on the HUD plays none of
      its sounds (the start of a count up or down and the sound for each point counted). The
      points, the upgrade sound, SpongeBob's and Patrick's lines and every other sound are
      unchanged. Separate from the cap: either can be on alone. Applies at once.
    - **Full health on sliding and driving levels** (`[gameplay] slide_drive_health`): on the
      sliding levels and in the Patty Wagon the health is the most that SpongeBob or Patrick has
      on foot (3 plus their health upgrades, up to 6, the health cheat included) instead of 3. The
      Patty Wagon takes that many hits; its three damage models are spread over them. Applies when
      a level starts, a save loads or a chance is lost.
    - **Patrick spins in midair** (`[game] patrick_air_spin`): Patrick's attack button spins in
      the air. With the belly flop on the attack button (below), once a jump: the next press
      belly flops, during the spin or after it. Applies at once.
    - **Belly flop button** (`[game] patrick_flop_button`; on the 3DS **Belly flop**, choices
      **Attack** and **ZR**), greyed out while the spin is off: which button belly flops in the
      air (and does the upgraded flop). **Attack, after the spin** (`attack`, the default) is the
      above. **RT (the mod kit's R)** (`r`; **ZR (the mod kit's R)** on a Switch, **R (the mod
      kit's R)** on Android) is the mod kit's layout: RT, the game's R (ZR on a Switch or 3DS, R2
      on a PlayStation pad, R on a GameCube pad, E on the keyboard, R on the touch controls),
      belly flops, during a spin or without one, and the attack button spins again each time a
      spin ends (the first spin of a jump stalls the fall, the later ones do not, as SpongeBob's).
      RT keeps its other jobs: where it talks to Mindy or answers a prompt (a gate, portal or
      warp), it does that and Patrick does not flop; picking up and throwing, the bus stops and
      the Sonic Wave are on the ground or SpongeBob's, so they never meet the flop. With the spin
      off this changes nothing. Applies at once.
    - **Patrick's smash: Cancel Patrick's smash with jump** (`[game] patrick_smash_cancel`; on
      the 3DS, Switch and Android **Cancel with jump**): jump during Patrick's smash (his belly
      flop from the air, plain or upgraded; `StunJump`/`StunFall` in `zEntPlayer.cpp`), from its
      first frame until it lands, stops it: he goes to the fall of a jump (`Fall01`). The smash
      falls by the jump's own gravity and the stick steers it as it steers a fall, so the fall
      goes on as it was, speed, steering and all; what the cancel takes away is the smash's
      landing (its hit around him, the shake and the time it holds him) and its blur trail. The
      press is not a jump (not a springboard bounce's late boost either). On the way down his
      double jump is as it was before the smash: his if he had not used it (a later jump press
      does it, once), gone if he had. The attack Star Spins once on the way down, whether
      **Patrick spins in midair** is on or off; like that setting's spin it stalls the fall only
      if it is his first attack since he left the ground, and it falls on when it ends in the
      air. With that setting on and its belly flop on RT, its own rule (a spin each time one
      ends) applies as well. No jump off a slide track and no second smash until he lands, not
      from the spin and not after the double jump (a springboard or bounce that throws him into
      a new jump ends this); he can still grab a ledge, as in any fall. Not on the frame he
      lands: the landing has the press then. SpongeBob's moves are unchanged, so this
      and the bash momentum never meet. Applies at once: turned off before he lands, the fall is
      the original's again, and he can smash. In co-op the host's setting is the one in force for both games (the shared
      cheats record's port word, bit 23, from co-op protocol 14).
    - **Springboard bounce** (`[game] springboard_boost`, 5% to 50% in steps of 5): pressing or
      holding jump as you hit a springboard that sends you straight up, or at any time after that
      until you can jump again (the moment the game allows the double jump after it, and at least
      a fifth of a second: a low springboard allows it at once, and then the double jump waits
      for that fifth of a second unless jump boosted the bounce), bounces you that much higher; a
      later press takes you to the same height from where you are. The
      springboards that throw you toward a ledge keep their aim. Applies at once.
    - **Bash: Keep momentum into bash** (`[game] bash_momentum`; on the 3DS, Switch and Android
      **Keep momentum**): SpongeBob's bash keeps the speed he was moving at. The original
      stops him dead: while the bash rises the stick does nothing, and it gets its say back
      only as he falls back below 3 units over where the bash started, all of it 1.5 units
      lower (`zEntPlayer.cpp`, `PlayerAbsControl`'s case 0xe). With this on he keeps his last
      frame's speed (no more than his top running speed, 5 units a second) in its place: all
      of it as he rises, then less as the stick's share grows, none once the stick has it all.
      So a running bash carries him on the way he ran, over a gap too, and the stick still
      steers the landing as in the original. Every bash is alike: on the ground, or off a
      ledge in the half second before the fall takes over (the game lets the bash start only
      from those, never from a jump, unless **Bash in midair** below is on). A standing bash has no speed to keep; the movement of
      a ledge climb that has just ended is not kept. It ends with the bash's rise: a hit on
      something above (the strike), the end of the animation (the fall) or a landing hand him
      to the original controls, which have no momentum of their own; nothing carries into
      the landing. The height and the fall are the original's. It is a speed, so the path is
      the same at any frame rate. Read as each bash starts. In co-op the host's setting is
      the one in force for both games (`iGameplayShared.h`; it rides in the shared cheats
      record's port word, bit 22, from co-op protocol 14).
    - **SpongeBob's bash: Bash in midair** (`[game] spongebob_air_bash`; on the 3DS, Switch and
      Android **Air bash: In midair**): the bash button starts SpongeBob's bash in the air too:
      after a jump, a double jump, a fall (off a ledge, once the fall has taken over) or a
      springboard or bounce (`zEntPlayer.cpp`, `PcAirBashCheck`). The original starts it only
      from the ground states (on the ground, or off a ledge in the half second before the fall
      takes over); in the air the button does nothing. It is the original bash from where he
      is: the same checks (the move bought, its upgrade or **Bash** in Player options, control,
      the teleport box), the same hit, animation, sounds, hover, rise of about 4.5 units and
      fall. Before it starts, the jump's hold and its lighter gravity end, as when jump is let
      go, so it rises and falls as a bash off a ledge does. Once until he lands: any bash
      counts, the ground's and the ledge's too, since each lifts him, so no bash follows a bash
      before the landing (landing on a springboard counts, at any frame rate, though its
      launch can come on the frame he touches it). His double jump is left as it was, as a bash
      off a ledge leaves it:
      one he has not used can follow the bash, one he has stays spent. Not on the frame he
      lands: the landing has the press, then the ground bash. A straight-up springboard gives
      the double jump back near the top of its bounce; a bash in that bounce slows him enough
      for the game to give it back at once (`zEntPlayerJumpUpdate`'s test), as the bounce would
      have later in the same airtime. A springboard that throws him toward a ledge throws him
      sideways too; a bash in that throw stops him as any bash does, unless **Keep momentum
      into bash** is on: then he keeps the throw, as an air bash keeps his speed as any bash
      does. A springboard that holds his controls for its bounce (`springflags` 0x4) has no bash
      in it, as it has no jump. Patrick has no bash: unchanged. Applies
      at once. In co-op the host's setting is the one in force for both games (the shared
      cheats record's port word, bit 30, from co-op protocol 14).
    - **SpongeBowl: Instant bowling** (`[game] spongebowl_instant`; on the 3DS, Switch and
      Android **SpongeBowl: Instant**): the ball leaves the moment the button is let go
      (`zEntPlayer.cpp`, `PcInstantBowlCheck`). The original bowls once the button is let go or
      the wind-up is full, but only when the wind-up's loop next comes round, then plays the
      toss, and the ball leaves at the toss's end (`BbowlTossEndCB`). With this on, the wind-up
      (or its start, `BbowlStart01`) goes straight to the follow-through (`BbowlRecover01`)
      through the same `BbowlTossEndCB`, on the frame the button is let go (or the wind-up is
      full): the same ball, the same power for the time the wind-up was held (worked out as the
      original does; let go before the wind-up starts is its least power, as a tap is), from
      where SpongeBob is and the way he faces then. The follow-through, the 0.6 s before the
      next bowl and the plain and upgraded bowls are the original's. Not while the game holds
      his controls (a cutscene starting): then the original toss. Applies at once. In co-op the
      host decides (the shared cheats record's port word, bit 13, protocol 17).
    - **SpongeBowl: Multiple bowling balls** (`[game] spongebowl_multiple`; on the 3DS,
      Switch and Android **Many balls**): SpongeBob can bowl while a ball is still out, and the
      one out rolls on (`zEntPlayer.cpp`, `PcBowlHandOff`). The game has one ball for each
      SpongeBowl (the scene's `BUBBLEBOWL` and, upgraded, `BUBBLEBOWL2`): a new bowl pops the
      plain ball still rolling, and with the upgraded ball out the button sets it off instead
      of bowling. With this on, a ball still rolling when the next leaves his hand goes on as a
      copy of the scene's ball (the entity, with a frame and model of its own), run by the
      game's own ball code and event handler with the game's "the ball" answering it, so it
      rolls, hits and hurts, ends (a hit, a wall, 60 units from him, its time) and, upgraded,
      explodes as the ball does. The button follows his upgrade (the owner's answer of
      2026-12-07, "It should follow your current upgrade status. No button."): with the
      upgraded SpongeBowl (bought and not turned off in Player options) a press while his ball
      rolls still sets it off, as in the original, so only the plain SpongeBowl's bowls leave
      older balls rolling. The other reading (the press always bowls, and an upgraded ball goes
      off only by itself) is one line, `kMultiBowlUpgradedPressThrows` in
      `src/SB/Core/pc/iPlayerMoves.h`. There is no limit of the port's: a copy is made when
      none is spare and kept for the level (freed when it ends). If one cannot be made (no
      memory left), no bowl starts while a ball is out, so there is never a wind-up with no
      ball. The upgraded ball's lightning (16 bolts about it and one to each enemy it picks
      near its path) comes from the game's 80 bolts, which bosses, hazards and enemies share,
      some of them without a check for none left; the original never takes more than one
      ball's, so only the newest ball has it: an older one keeps the zaps it had picked, which
      land when due without their bolts, picks no new ones and still explodes where it ends.
      Each explosion plays its own sound; the see-through blast sphere is the game's one, drawn
      while any ball's explosion lasts. The enemies that turn the ball aside do so to every
      ball: Mervyn pushes away each one coming at him (he turns to the nearest), and a
      Spinner in battle smacks aside each one in reach. His balls do not knock each other out.
      Taking control from him (a cutscene), defeat and goo end every ball, as they end the
      ball. The 0.6 s between bowls is the original's. Applies to the next bowl; balls out when
      it is turned off roll on to their end. In co-op the host decides (bit 14, protocol 17); a
      guest's balls are its own game's, and each of their hits on the host's enemies is a claim
      as the first ball's (`docs/MULTIPLAYER.md` 6.2). Each player sees the other's balls, the
      first and every older one, where they roll, their pops, an upgraded ball's explosion and
      the newest upgraded ball's lightning and zaps (`docs/MULTIPLAYER.md` 22); what a game
      draws of the other's balls hits nothing.
    - **Poppers: Don't notice sneaking from behind** (`[gameplay] popper_sneak`; on the 3DS
      **Sneak past**): a Popper that has not noticed you yet does not notice SpongeBob while he
      sneaks behind it. Sneaking is the game's own: the slow walk (a slight push of the stick, the
      D-pad, or a move key with the walk key held), the steps the sneak sound plays with (the
      player's animation flags 2 or 4, `zEntPlayer.cpp`). Behind is the half of the ground behind
      the line across the Popper's facing. Running, standing still, jumping, being hit, or being
      in front of it, it notices you as in the original; once it has, nothing changes (it turns
      to you and attacks as before). Patrick has no sneak in this game, so it is SpongeBob's only.
      Where the level forces a Popper to notice you (an event, or its spawn settings), it still
      does; the "attack when near" a level turns on as you come close (PT01's Poppers) does not
      count, or the option would do nothing there. In co-op the host runs the enemies, so the
      host's setting is the one in force, and a Popper watching the joiner notices as in the
      original (the host's game cannot tell the joiner's sneak). A joiner's row says **Host
      decides** instead of its switch while the session lasts.
      Applies at once (`zNMETypeStdPopper.cpp`, `zNMEGoalPopNormal::Process`).
    - **Spinners: Get dizzy** (`[gameplay] spinner_dizzy`), and under it while it is ticked
      **Seconds spinning** (`[gameplay] spinner_dizzy_seconds`, 1 to 60, tenths count, 10 by
      default; on the 3DS **Seconds**): a Spinner that has spun at you for that long without a
      break gets dizzy: the stunned state the shockwave of Patrick's upgraded belly flop puts it
      in (`zNMEGoalEvilPat`, then `zNMEGoalStunned`: the dizzy stars over its head, its Stun
      animations, its recover sound), and like that it can be hit or picked up by Patrick. It
      recovers as from a stun (after 13 to 17 seconds, the game's own time) and goes for you
      again. The seconds run from its wind-up, where the spin starts. A break is its wind-down,
      or the laugh it stops for when it has hit you and you are more than 3.2 units away. Closer
      than that it backs off still spinning, and when you leave its area it spins on its way
      home until the wind-down there, so both count on (it can get dizzy on the way home). The
      time is the game's clock, so it is the same at any frame rate. The seconds are a number
      box: its - and + buttons (1 second a press, 5 with Ctrl) work with a mouse, touch or a
      controller; on a computer typing a value needs a keyboard, on the phone and the Switch a tap
      or A on it opens the on-screen keyboard's digits ("Typing" below). A hand-typed value in config.ini outside 1 to
      60 is used as the nearest end. In co-op the host runs the enemies, so the host's setting
      is the one in force; a joiner's row says **Host decides** and its seconds box is hidden while
      the session lasts. Applies at once (`zNMETypeStdSpinner.cpp`, `zNMEGoalSpinBattle::Process`).
  - **Player options**, after Gameplay changes: Proboscis-2's suggestions, each off by default (off,
    the game plays as the original; `src/SB/Core/pc/iPlayerOpts.h`). In co-op a joiner plays with
    the host's Fogger size, dash and upgrades: its rows show the host's, greyed, under a line saying
    so, and its own are back when the session ends (`docs/MULTIPLAYER.md` 20). The two buttons are
    each player's own:
    - **Fogger size** (`[gameplay] fogger_size`): a slider from 0.25x to 4x in steps of 0.05; 1x is
      the original. Foggers are drawn that many times their size, like the mod kit's Fogger Size
      Modifier (which scales the three numbers `zNMEFogger::Process` gives the model). Only the
      picture: where a Fogger reaches, sees and hits you is unchanged. With the Tiny Foggers cheat
      on, its small size is the one scaled. A hand-typed value outside 0.25 to 4 is used as the
      nearest end. Applies at once, also to a co-op guest's copies of the host's Foggers.
    - **Hold to dash** (`[gameplay] hold_dash`; "On" on the 3DS) and **Dash button**
      (`[gameplay] dash_button`: `back`, the default, as the mod kit's Speed Shoes held the
      GameCube's Z; `lb`, white; `rb`, black): while the button is held, SpongeBob's and
      Patrick's top running speed is doubled (the mod kit's "Speed Shoes", the only Z-held move
      in its codes; the game has no dash move of its own). The speed is a speed, so it is the
      same at any frame rate. On Back, a tap shorter than 0.3 s still does what it did: the
      game gets the press when it is let go (so Back still opens the upgrade window, a moment
      later), and no dash starts on a Back pressed with LT and RT down while Quick death is on
      (that is Quick death's, at once). The choices are named as the player's button pictures
      name them (LB/RB, L1/R1, L/R, or keys): the Xbox's white and black buttons, which the
      Controls tab also lists as LB and RB. White and black do nothing alone in play, so they reach
      the game while you dash: what goes with them still works (the fly cheat's white+black). White
      is greyed out, and a dash on it does nothing, while the Cheats tab's character switch is on
      white (its tap); in co-op, a long white press is the dash and changes no costume. In menus,
      cutscenes, the pause screen and the overlay the button works exactly as before. This is the
      one "hold to run faster" feature (the mod kit's Speed Shoes); the Player speed cheat has no
      hold choice.
    - **Karate Spin** to **Throw**, eight rows (`[upgrades] karate_spin_off`, `bash_off`,
      `spongebowl_off`, `sonic_wave_off`, `star_spin_off`, `cartwheel_off`, `smash_off`,
      `throw_off`; "Upgrade off" on the 3DS, Switch and Android): a ticked move plays as before its
      upgrade was bought. The save keeps the upgrade and the points spent on it; only config.ini
      changes. In a level each row says whether its upgrade is bought. Health upgrades are not
      among them. Applies at once, but a SpongeBowl change waits until no bowl is rolling (the
      plain and the upgraded bowl are two things in the level).
    - **Upgrades window: Upgrades button beside Resume** (`[upgrades] menu_button`): adds an
      **Upgrades** button to the overlay's bottom row. It closes the overlay and hands the game one
      press of Back, so the game's own upgrade window opens and buying works exactly as there. It
      is greyed out unless a level is being played (not paused, the player in control).
  - **Challenges**, after Player options: options for Mindy's challenges and the ring
    challenges, each off by default (off, the challenges are as the original; `docs/CHALLENGES.md`
    has how each works). In co-op the host decides all five: a joiner's rows show the host's,
    greyed, under a line saying so, and its own are back when the session ends:
    - **Rings shown at once** (`[rings] next_rings`, a slider from 1, the original, to 5, the most
      the game can draw; on the 3DS, Switch and Android **Rings shown**): the ring to go through and
      up to four after it, each a little darker. Applies when a ring challenge starts.
    - **Restart ring challenges at checkpoints** (`[rings] checkpoints`): Mindy's ring challenges
      in the Patty Wagon and sliding levels start again from the last checkpoint passed, at the
      ring reached there; the time keeps counting. Sliding, the checkpoints are the flags the
      level's other challenges use; the Patty Wagon levels have no checkpoints of their own, so
      there they are the six lap triggers around the course. The first ring after a restart gets 2 seconds more with the Patty Wagon and 4 more
      sliding, measured for starting from a standstill. The Sonic Wave Guitar's ring challenges
      have none (the wave starts from SpongeBob). On the 3DS, Switch and Android: **Checkpoints**,
      **On**.
    - **Rings never run out** (`[rings] no_time_limit`): no ring flashes red or runs out, and the
      Sonic Wave's wave keeps flying during its ring challenge, so a ring challenge cannot be lost
      on time. A clock in the level's timer box shows the time, and the best time in each level
      shows below it; best times are kept in `SpongeBobMovieNN.challenges` beside the save slot
      (`docs/SAVES.md`), not in the save.
    - **Show the Time and Macho Time times** (`[time] show_both`): the Time Challenge shows the
      Macho Time Challenge's time in a third box below its two, and Macho Time the Time
      Challenge's.
    - **Both tokens from one run** (`[time] both_tokens`): a Time Challenge finished inside Macho
      Time's time wins Macho Time too. Its token is held until the Ring Challenge is done (Mindy's
      order of tasks): when Macho Time would come up, Mindy says "You did it!" and gives it. Until
      then the win is kept in the slot's `.challenges` file. Patty Wagon and sliding levels. The
      other short labels on the 3DS, Switch and Android: **Rings**, **Time: Both times**,
      **Tokens: One run**.
  - **Replay**, after Challenges, off by default (off, the game plays as the original):
    - **Start a finished task fresh** (`[replay] tasks`; on the 3DS, Switch and Android
      **Replay tasks**, **On**): a task you already have the token for, chosen in the pause
      menu's task select, starts again from its own beginning instead of where the level was
      left. Mindy's driving and sliding challenges start with her talk for that task (skippable
      as usual); the bosses and the small side levels (Patty Wagon chases, bonus areas,
      arenas) start as on a first visit, cutscenes included. Afterwards the level is as you
      left it. Only progress is kept, and only upwards:
      task counters never go down, a task finished for the first time during a replay gives its
      token, a better best time is kept, and nothing else changes; shinies and treasure chests
      found in a replay give nothing and stay in your real level. Story levels work as before for
      now. In co-op the host decides (a joined game starts no replay of its own), and Mindy's
      challenges are not replayed in co-op yet. Read when a task is chosen. `docs/REPLAY.md` has
      the details.
- **Controls:** the connected controllers and what controller 1 is read as, then a table of every
  button the game reads (and the keyboard's stick rows) with what it does, its controller binding and
  its keyboard and mouse binding, then the `[input]` settings. `docs/CONTROLS.md` has the controls
  themselves.
  - Click a binding for its menu: press a new button or key in its place, add another one beside
    it, remove one of several, type it in config.ini's grammar (chords `rt+rb`, "not" `!rb`), unbind
    it, or put the default back.
  - `*` marks a binding changed from the default, and `!` an input that also presses another
    button (its tooltip says which).
  - The settings are the input layer's own: controller type, move layout (Karate Spin on X or B),
    button pictures, keyboard alongside a controller, stick response, deadzone, trigger press point,
    **Turn off D-pad movement** (off by default; see `docs/CONTROLS.md`),
    camera speed and inversion, mouse look (on or off, speed left/right and up/down, inversion of
    each, raw input, smoothing, the key that frees the pointer), the mouse pointer in the game's
    menus, rumble, touch controls and the input test. Each applies at once except touch controls
    (restart).
  - While the overlay is open the mouse is the overlay's: mouse look lets go of it, and takes it
    back when the overlay closes.
- **Saves:** the save folder, and every slot of folders A and B (or of A to J) with its level,
  progress, when it was saved, its backups, and which slot the game in progress autosaves to.
  - **Import...** opens the system's file dialog for a Dolphin `.gci`, a GameShark `.gcs`, a memory
    card image (`.raw`, `.gcp`), a `.zip` from Export, or a save file from another install. Every save
    found is listed with where it would go; each can be left out or sent to another folder and slot.
    A slot that already holds a save is only replaced with **Replace** ticked (the old save becomes
    backup 1). Importing over the slot the game autosaves to asks first: the game's next autosave
    would write over it.
  - **Export...** beside a slot writes that save as a `.gci` (Dolphin's Import, or a console's memory
    card manager). **Every save as a .zip** carries them all to another install; **Every save into a
    GCI folder** writes them as Dolphin names them, as Dolphin's GCI-folder memory card keeps them.
    The region (North America or Europe) can be chosen for saves that never saw a card.
  - **Backups** lists a slot's last three saves; **Restore** puts one back (what is there becomes
    backup 1). **Delete** empties a slot, keeping the save as backup 1.
  - `docs/SAVES.md` has the formats.
  - **Where there is no system file dialog** (the Switch; or `[gui] file_picker = builtin` /
    `TSSM_FILE_PICKER=builtin` on a PC) the GUI's own file browser stands in, see "The built-in file
    browser" below: Import starts it in the import folder, and the exports need no dialog at all.
    **Export** writes the slot's `.gci` into the export folder under the name Dolphin gives it,
    **Every save as a .zip** writes `tssm-saves-YYYYMMDD-HHMMSS.zip` there, and **Every save into a
    GCI folder** a new `gci-YYYYMMDD-HHMMSS/` folder. Nothing is written over: a second export of
    the same name gets `-2`, `-3`. The status line says where each file went, and the tab says where
    the two folders are.
- **Mods:** the mods folder, with **Open**, **Rescan**, **Disable all** and the **Use mods** switch, then the mods in
  load order: each switched on or off, moved with the arrows or by dragging its name, with what it
  replaces and how many conflicts it has; a click shows its description and counts. Then the
  conflicts (what, which mod is used, over which) and the mod log, with a filter, **Copy** and
  **Open mods.log**. Every change is written to `mods/mods.ini` at once. The single mod folder of
  `[assets] mod` is kept at the bottom; **Use mods** off turns it off too, from the next start.
  **Disable all** clears each listed mod's checkbox and saves the order. Players can then turn individual mods back on. `docs/MODDING.md` is the modder's guide.
- **Co-op:** co-op for two players (`docs/MULTIPLAYER.md`). In the launcher, before the game
  runs: the tab's switches and the co-op version, and one line saying that hosting and joining start
  in the game. In the game, with co-op off: your name; **Join a
  game**, with the list **Games on this network** (`docs/MULTIPLAYER.md` 14.3; it searches by itself
  when the tab opens and again when a host or join ends, for a minute, **Search again** for more):
  each row the host's name, device, level, "waiting" or "has a player", and **Ready** or why not
  ("Different version" and "Different game files" with both codes, "Full"); after 5 s with nothing
  found, a checklist, with **Join by address** opened beside it the first time; when a search that
  listed games ends, a line saying so. A tap or A on a controller on a **Ready** row opens its code
  entry and code pad at once; a mouse click picks the row (the headers are not cursor stops), and
  **Join** (or a double click) opens the code entry, which keeps working after the search ends: the
  code large, a field for a keyboard, and the **code pad**, a QWERTY keyboard in straight columns
  (`1234567890`, `QWERTYUIOP`, `ASDFGHJKL`, `ZXCVBNM`; I, L, O and U, which a code never has, are
  greyed and skipped by the cursor) with **Delete**, **Clear**, **Keyboard**, **Join**; on a
  controller the d-pad moves, A types, B deletes (on an empty code it closes the pad), Y opens the
  keyboard, Start joins. After a refused join from the list, **Try
  again** opens the code entry again, empty. The search stops once the tab is no longer shown.
  **Name pad** beside "Your name" opens the same QWERTY layout for the name, with **Shift**,
  **Space**, **Delete**, **Done** and `. - _` (on a controller Y is Shift and Start is Done); on
  Windows, Linux and macOS a controller's A on "Your name" opens it by itself. On the phone and
  the Switch every field of the tab (the name, the code, the address, the passwords, the port)
  opens its on-screen keyboard by a tap or A, and a small **Keyboard** button beside it opens the
  system's keyboard instead ("Typing" below).
  The code field asks the system keyboard for a
  visible password, capitals and no autocorrect. **Join by address** (folded) is the internet's
  form: the host's numeric address and the code, **Join**. **Host a game**: **Host on this
  network** (one press: a new 8-symbol code such as K7QX-M2PD, visible on the network) or
  **Host over the internet** (a 12-symbol code such as K7QX-M2PD-9TRW; the
  port, join code or your own password, **Start hosting**; not visible until ticked). While
  hosting: the join code in large letters, who others on the network see ("NAME (Windows)"),
  **Visible on this network**, this device's addresses on its networks with the port, the address
  to forward on the router (internet hosting), wrong code attempts, **Kick**, **Stop hosting**.
  While joining: **Leave**, and once joined **Rejoin** beside it (leaves and joins the same host
  again in one step, then loads the level again beside the host: for a stuck camera, a frozen
  player or another glitch; `docs/MULTIPLAYER.md` 21.2). Below: the status in plain words (a refusal or failure says what to
  check; after a dropped connection, "joining again by itself (N s left)"), the partner (name, ping,
  the connection's quality and lost packets, character, level, whether they are in yours), whether
  the level's enemies and objects are shared right now, the traffic, **Go to the host's level** when
  joined and the host is elsewhere, and the switches for the name tag, for following the host
  (`[coop] follow`), for joining again by itself after a drop (`[coop] reconnect`) and for the
  connection-quality dot on screen (`[coop] quality`) and for the join code on screen
  (`[coop] show_code`). The name, port and address of the last host
  or join are kept in `config.ini`, never the password; the address only once that join's session is
  up (`docs/MULTIPLAYER.md` 14.2). At the bottom, the co-op version both
  players must share (`docs/MULTIPLAYER.md` 8). **Customize** (M4,
  `docs/MULTIPLAYER.md` 7.4): the character (**Automatic**, **SpongeBob**, **Patrick**; switches at
  once where the level has both, and says why not when it cannot), what you play now, a costume for
  each character from the ones your own save has unlocked (locked ones are shown greyed; a new
  costume is worn from the next level), and the other player's costumes (with "NAME's costume shows
  here from the next level" while this game draws them in another outfit, as in the first level of a
  session; `docs/MULTIPLAYER.md` 7.5). A controller reaches it
  with Back+Start and the d-pad; in play, a tap of LB (Z on the keyboard) switches the character and
  a hold changes the costume. While co-op is on, a HUD layer is drawn
  over the game even with the overlay closed: the partner's name above their head (at the edge of
  the picture when they are off screen), a dot in the connection's colour with the ping at the top
  right (green good, yellow fair, red poor, or "no signal"), "no word from NAME" while nothing has
  come for 2 seconds, "joining the host's game again" after a drop, short notices when they join or
  leave, and while the
  partner's game has stopped for 2 seconds or more (its window held, a hitch, a load) "waiting for
  NAME's game" until it runs again (the tab's partner line says so from 1 second;
  `docs/MULTIPLAYER.md` 5.11), and while a host on the home network waits for a player, "Join
  code: K7QX-M2PD" (12 symbols for a host over the internet) large at the bottom right, to be read off the TV (`[coop] show_code`; only
  while "Visible on this network" is ticked; never for local co-op or a host only this PC can join,
  never a typed password; hidden while the overlay is open). The notices go at the bottom of the picture while the overlay is
  open, so they are not drawn over its window. It takes no input.
- **Cheats:** the game's own cheats and the port's (`docs/CHEATS.md`).
  - **The game's own cheats:** the original's nine button codes, each with its code, what it does and
    how long it lasts, as a switch or an **Enter** button (pressed twice for a code that cannot be
    undone), and the costumes and functions of the
    Extras screen with the treasure chests each needs. A click does what entering the code or
    selecting the icon does, in the game's own code, so they are saved and forgotten as on the
    console. They work while a level is running; at the title screen and in the launcher they are
    listed and greyed.
  - **Port cheats:** *No damage*, *Flight*, *Extras without treasure chests* and *Enemy health* (`[cheats]` in
    config.ini, each off by default, never in a save, applied at once), **Turn all port cheats off**
    and **Refill health**. Flight says what it can do to a level.
  - **More port cheats** (0.9.9): the community's codes as port cheats, under seven headings that fold
    away (Health and survival, Upgrades and points, Driving and guitar, Challenges and timing,
    Movement, Other, Characters), one row each with a (?) note: a switch, a choice (No Hans, Player
    speed, Spin stalling) or the Nitro limit slider, and under Quick death and the Character switch
    the button each uses (the D-pad only while D-pad movement is off). The Points button's row
    has a **Give points** button (**+1,000** on the small screens) next to its switch: 1,000
    Manliness Points at once while the cheat is on and a level is running (a co-op guest's are its
    own). Short labels on the 3DS, the Switch and Android. Every button named in the tab (labels,
    notes, button choices, the game's button codes) follows the chosen glyphs
    (`input.button_icons`: the Xbox's X reads Square with PlayStation glyphs). A co-op guest's rows
    show the host's, greyed, except the character switch and the buttons, which are each player's
    own.
- **Codes:** Gecko and Action Replay codes for the GameCube game (`docs/CODES.md`). One switch, **Use
  codes** (`[codes] enabled`, off by default): off, nothing is read or runs and the rest of the tab is
  hidden.
  - **Known codes:** all 158 known codes (the Heavy Iron Modding wiki's and Proboscis-2's mod kit's),
    under six folding headings by where each lives in the port, with a filter box. A row's tick is
    its setting where the port has one (the same key its own tab changes), a built-in code that is
    added to My codes and turned on, or the game's own cheat or Extras item (while a level is
    running). A row that does not run yet is greyed with the reason ("coming in 1.0.0", "later",
    "planned, not in this build yet", or what the code engine says). A tick that changes
    your save asks a second time. Buttons are named by the chosen glyphs; the 3DS, Switch and
    Android show the short labels.
  - **My codes:** the player's codes from `codes.ini` (Dolphin's format), each with its tick, name,
    format, status, what each line does, a value field for X digits, "changes your save" where it
    applies, **Remove** (twice), and **Save a request file** for a code that does not run. **Add a
    code** takes one code or a Dolphin INI block (format detected or chosen); a known code that is
    a port setting turns that setting on instead. **Import from Dolphin** (PC) merges a
    `GGVE78.ini`, all off. A mod's codes show under its name, greyed while it is off.
- **Developer:** switches the original developers left in the game, whose code and data are all
  in the GameCube release; the port only turns them on (`[developer]`,
  `src/SB/Core/pc/iDevExtras.h`). Each is off by default (off, the game plays as the original),
  none is part of a save, and each applies at once. In co-op the host decides the first three for
  both games (see "In co-op" below); the safe-area frame is each player's own.
  - **Super Sonic Wave Guitar** (`[developer] super_guitar`): the stronger guitar behind the
    unused cheat bit 0x20000000 (BfBB's "Cruise Control" carried over): the wave flies faster
    and turns more sharply, hits a wider area, and has a different look, bubble trail and a
    bigger blast, from its own settings (`load_cheat_tweak`) and two textures in `boot.HIP`.
    Only the low 16 bits of the cheat word are saved, so saves do not change.
  - **Always Portal** (`[developer] always_portal`): the developers' "Always Portal" switch
    (`CheatAlwaysPortal`), which the pause menu's task warp tests: the warp is always allowed,
    even where the level would refuse it.
  - **Character switch** (`[developer] character_switch`): the developers' D-pad character
    switch (`CheatPlayerSwitch`): up SpongeBob, left Patrick, right SpongePat, down the Patty
    Wagon, in a level that has that character, not while carrying something. While it is on the
    D-pad no longer walks (the game's own rule). **It may break a level**: the original team
    never tried every character in every level, so a task may not start or finish, or you can
    get stuck. Save first. It takes all four D-pad directions, so a port option that puts
    something else on the D-pad gives way to it while it is on.
  - **TV safe area** (`[developer] safe_area`): the developers' thin red frame around the part
    of the picture an old TV could cut off (85% of the screen, `xScrFxDrawSafeArea`), in the
    menus and in play. Handy for checking the HUD at the screen's edges.
  - **In co-op** a joiner plays with the host's guitar, Always Portal and character switch, as it
    does with the host's cheats: the guitar comes with the host's cheat word, which a joiner
    takes whole, and the other two as two bits of the host's cheat record (`iCheatsShared`,
    `ICHEATS_SHARED_DEV_*`; a host that sends neither has them off). The joiner's three boxes
    show the host's and are greyed; its own settings are not changed, and are in force again
    when the session ends.
- **Game files:** which files are recommended (Xbox) and the differences between the Xbox, GameCube and PlayStation 2 files: loading, textures, the Xbox extras, water, movies, trailers, sound and wording (`docs/GAME-FILES.md` has the figures).
- **About:** the version, the renderer and library versions in use, the original build stamp
  the GameCube program still carries ("SpongeBob: Naught Four", Build 127, Sep 5 2004; shown
  exactly as written there, `timestamp` in `xTimestamp.cpp`; the screen that once showed it is gone
  from the release), and the full license text of every third-party component.

### The built-in file browser

`iGuiFilePicker.cpp`. The system's dialogs come through SDL, and SDL has none on the Switch (its
stubs answer "unsupported"). There, and wherever a system dialog fails at run time, the GUI's own
browser answers the same `iGui::PickFolder` / `PickOpenFile` / `PickSaveFile` request, so the tabs
that ask do not know which one answered.

- **Which one:** `[gui] file_picker` = `auto` (the default: the system's dialog, and the built-in
  browser from the first time a system file dialog fails, for the rest of the run; a failed folder
  dialog -- Android's SDL has none -- hands over only that request), `system` or `builtin`.
  `TSSM_FILE_PICKER` overrides the setting. The Switch and the 3DS always use the built-in one.
- **Folders:** saves to import are looked for in `<base>/import/`, exports go to `<base>/export/`,
  both made when first needed. `<base>` is `/switch/tssm` on the Switch, `/3ds/tssm` on the 3DS
  (`sdmc:/3ds/tssm`, shown without the `sdmc:`, whose top the browser knows), the per-user data
  folder's `tssm` elsewhere (`%APPDATA%/tssm` on Windows), or `TSSM_FILE_PICKER_DIR` when that is
  set.
- **Opening a file or a folder:** a list of the folder's folders, then the files the dialog's
  filter takes (Import: `.gci .gcs .raw .gcp .zip`; **Every file** shows the rest), sorted by name.
  A long name is cut in the middle in the list and shown whole under it. **Up**, **SD card** (the
  top of the drive on a PC) and **Import folder** (the folder it started in) move about. A folder
  picker (the launcher's **Browse...**, the Mods tab's single mod folder) lists only folders and
  has **Choose this folder**.
- **Controller:** the d-pad or stick moves, the accept button (the button that presses buttons
  everywhere else in the overlay) opens a folder or chooses a file, the back button returns to the
  folder before or, in the first folder, cancels; the top face button goes up a folder, the left
  one chooses the folder shown in a folder picker, and L and R move a page. The line at the bottom
  names the buttons as the controller in hand prints them. Keyboard: arrows, Enter, Backspace,
  Page Up/Down, Esc cancels.
- **Touch and mouse:** a tap opens or chooses; dragging the list scrolls it (the row under the
  finger is not chosen when it lets go), and so does the scroll bar.
- **Saving a file** asks nothing: the file goes into the export folder under the name the caller
  suggests, made unique.

### Typing

Owner's test 2026-12-06: "Phone and switch need to have an on screen keyboard for everything, with
a small button for opening the system keyboard."

- **Windows, Linux and macOS:** every text field takes the real keyboard, as before. The
  on-screen keyboard opens there only in the Co-op tab: by the **Name pad** and **Code pad**
  buttons, a controller's A on "Your name", and the code entry when a controller or a tap opened
  it (A or a tap on a Ready row, Join, or Try again; see "Co-op" above). A mouse click or the
  real keyboard never opens it.
- **Android and the Switch:** every text field of the overlay is shown, not typed in: a tap or a
  controller's A on it opens the port's **on-screen keyboard** right under it, so it never covers
  the field (the tab scrolls so both are on screen), and the field is lit while the keyboard types
  into it. The small **Keyboard** button beside each field opens the system's keyboard in it
  instead (the on-screen one closes; the field goes to the top third of the screen, above a
  phone's keyboard; the cursor is at the end of the text, so the keyboard goes on from it). The
  field stays with the system keyboard until it lets go, the overlay closes or the field is no
  longer shown; then a tap opens the on-screen keyboard again. One keyboard at a time: a tap on another field moves it there.
- **The keyboard:** QWERTY in straight columns (`1234567890`, `QWERTYUIOP`, `ASDFGHJKL`,
  `ZXCVBNM`, then `. - _` where the field takes them), so the d-pad moves straight up and down.
  Only the keys the field takes are lit; the rest are greyed and the controller's cursor passes
  over them. Under the keys: **Shift** (a capital for the next letter; on by itself for a name's
  first letter), **#+=** (a page with every other printable symbol, in three rows of 11, 11 and
  10; **ABC** goes back), **Space**, **Delete**, **Enter** (the Codes
  tab's code box: a new line), **Done**. A number field (the port, a code's value, the custom
  window size, a Spinner's seconds) has the digits and `-` (and `.` for seconds) with **Delete**,
  **Clear** and **Done**; its - and + buttons stay. The number takes each key as it is typed (as
  a computer's number field does), so moving on to another field, **Use** or **Start hosting**
  without Done keeps it; - and + change the number shown on the keyboard too. The join code's pad keeps its own keys
  (**Delete**, **Clear**, **Keyboard**, **Join**). The keyboard types at the end of the text and
  Delete takes the last character: a field shown read-only has no cursor to move, and a code or a
  name is typed from its start (the system keyboard moves the cursor, if it is needed).
- **Its size:** the keys are as tall as fit under their field in what the window shows (2.6 lines
  of text at most), never shorter than a line and a half of text; they keep their width. The
  Codes tab's code box shows three lines while the keyboard types into it, fewer (down to one)
  where three would not fit above keys of that shortest height. At the devices' own sizes (the
  Switch's 1280x720 and 1920x1080, a phone's automatic scale: about 600 units tall) the keys are
  full size and the box shows three lines; shorter keys come only in a window under about 450
  units tall (a `[gui] scale` set by hand), fewer lines under about 365.
- **Something above the field grows or shrinks** while the keyboard is open (a game found on the
  network, the Co-op tab's checklist 5 s after it opens): the keyboard stays where it is on
  screen, on that frame too, so a tap pressed or let go just then still types the key it was on.
- **A controller:** the d-pad moves, A types, B deletes (on an empty field B closes the keyboard),
  Y is Shift (on the code pad: the system keyboard), X the symbols' page, Start is Done (Join on
  the code pad). On the Switch the buttons go by position: B types, A deletes, X is Shift, Y the
  symbols, + is done.
- **Sliders** on the phone and the Switch take no typed value (a held A on one would open the
  system keyboard over it); the d-pad and a finger set them.

The 3DS has a keyboard flow of its own (its branch).

### The launcher

The launcher shows on its own when the game's files are not where `config.ini` says. On a first run,
that turns the "files not found" error into a folder picker.

The launcher has **Settings**, **Enhancements**, **Controls**, **Saves**, **Mods**, **Co-op**, **Cheats**, **Codes**, **Developer**, **Game files** and **About**. The folder picker appears first in Settings.
Everything there works before the game starts (in the Cheats tab: the port's cheats; the game's own
are listed greyed until a level is running):

- A setting is saved to `config.ini` as soon as it is changed, and the game starts with it. Nothing
  is tagged **restart** here: the game has not started yet.
- **Controls** lists the connected controllers and takes a key, a mouse button or a controller
  button for a binding, as in the game.
  - The mouse settings are there too, and the game starts with them. The pointer is never held in
    the launcher, and what the mouse did over it (its movement, the click on Play, the wheel) does
    not reach the game.
- **Saves** imports, exports, restores and deletes in the save folder the Game section names.
- **Mods** reads the mods folder, and its switches and order are what the game loads.
- **About** names the renderer the game will start with (the setting), not one in use.

What cannot work before the game starts is greyed, with a line that says why. Today that is only
**Saves** while another copy of the game is running on the same save folder: that copy owns the
saves then, so they are changed there.

- **Browse...** opens the system's own folder picker (through SDL3).
- The line under the folder says whether it is right. It also catches the usual mistakes:
  - the folder one level above the game's files
  - a disc image instead of extracted files
  - another console's release
- **Play**, the large yellow button, starts the game (Enter does too). It is greyed until the
  game's files are found.
- **Quit** ends without starting the game.

`[gui] launcher` controls when it appears:

- `auto` (the default): only when the files are missing.
- `always`: on every start.
- `never`: never; the old error message stays.

### config.ini

| Setting | Default | Meaning |
|---|---|---|
| `[gui] launcher` | `auto` | `auto`, `always` or `never`; see above |
| `[gui] key` | `F1` | the key that opens the overlay. Any name SDL knows, such as `F1`, `F10` or `Insert`. |
| `[gui] pad_combo` | `on` | whether Back+Start opens the overlay |
| `[gui] scale` | `auto` | the overlay's size: `auto`, or a factor from 0.5 to 4 |
| `[gui] file_picker` | `auto` | `auto`, `system` or `builtin`: which file and folder picker Import, Export and Browse use; see "The built-in file browser" |
| `[video] ui`, `ui_margin` | `pillarbox`, `0` | HUD placement in the Enhancements tab. On wide screens choose the original 4:3 area (`pillarbox`) or the edges (`native`), and set a margin in percent. On taller screens the HUD stays at the top and bottom edges (`docs/WIDESCREEN.md`). |
| `[video] ui_edges_paused` | `off` | **HUD when paused** in the Enhancements tab: `on` keeps a HUD at the screen's edges there while the game is paused. |
| `[video] race_timer_60ths` | `off` | **Race timer** in the Enhancements tab: `on` shows the race and challenge timers as minutes:seconds:60ths. |
| `[video] draw_distance` | `original` | **Draw distance** in the Enhancements tab: `original`, `1.5x`, `2x`, `3x`, `4x` or `far`. How far away things are drawn; the picture only (`docs/RENDERING.md`). The 3DS uses `1.5x` at most. |
| `[camera] frogfish_cam_off`, `dennis1_cam_off`, `dennis2_cam_off`, `neptune_cam_off` | `off` | **Camera** in the Enhancements tab: `on` keeps your own camera in that boss fight. |
| `[input] dpad_move_off` | `off` | **Turn off D-pad movement** in the Controls tab: `on` and the D-pad no longer moves you. |
| `[game] patrick_air_spin` | `off` | **Patrick spins in midair** in Enhancements > Gameplay changes: `on` lets the attack button spin in the air (once a jump, then belly flop, unless `patrick_flop_button` is `r`). |
| `[game] patrick_flop_button` | `attack` | **Belly flop button** in Enhancements > Gameplay changes, with the spin on: `attack` (after the spin) or `r` (RT, the mod kit's R, belly flops; the attack button then spins again each time a spin ends). |
| `[game] springboard_boost` | `0` | **Springboard bounce** in Enhancements > Gameplay changes: 5 to 50, the percent higher a straight-up springboard bounces you when jump is pressed or held from hitting it until you can jump again (at least a fifth of a second). `0` is off. |
| `[game] bash_momentum` | `off` | **Bash: Keep momentum into bash** in Enhancements > Gameplay changes: `on` and SpongeBob's bash keeps his speed while it rises, instead of stopping dead. In co-op the host decides. |
| `[game] spongebob_air_bash` | `off` | **SpongeBob's bash: Bash in midair** in Enhancements > Gameplay changes: `on` and the bash starts in the air too (after a jump, a double jump, a fall or a springboard), the same bash, once until he lands; his double jump, if unused, still follows it; a springboard's sideways throw stops with it unless `bash_momentum` is on. In co-op the host decides. |
| `[game] spongebowl_instant` | `off` | **SpongeBowl: Instant bowling** in Enhancements > Gameplay changes: `on` and the ball leaves the moment the button is let go (or the wind-up is full), with that moment's power and aim, the rest of the wind-up and the toss skipped. In co-op the host decides. |
| `[game] spongebowl_multiple` | `off` | **SpongeBowl: Multiple bowling balls** in Enhancements > Gameplay changes: `on` and SpongeBob can bowl while a ball is out; the one out rolls on to its own end, with no limit of the port's (none can be copied, no memory: no bowl while one is out). The button follows the upgrade: with the upgraded SpongeBowl it still sets the rolling ball off, as in the original (`kMultiBowlUpgradedPressThrows`, `iPlayerMoves.h`); only the newest ball has its lightning. In co-op the host decides, and each player sees the other's balls (`docs/MULTIPLAYER.md` 22). |
| `[game] patrick_smash_cancel` | `off` | **Patrick's smash: Cancel Patrick's smash with jump** in Enhancements > Gameplay changes: `on` and jump during Patrick's smash, before it lands, stops it; he falls on with air control, with no jump from the press, his double jump if he had not used it before the smash, one Star Spin on the way down, and no second smash until he lands. In co-op the host decides. |
| `[cheats] no_damage`, `fly`, `unlock_extras` | `off` | the port's cheats, from the Cheats tab (`docs/CHEATS.md`) |
| `[cheats]` 0.9.9: `infinite_health` ... `teleport_box`, `no_hans`, `player_speed` (`off`, `double`), `spin_stall`, `nitro_limit`, `character_switch` | `off` (`nitro_limit` `0`) | **More port cheats** in the Cheats tab, under seven folding headings, one row and a (?) note each (`docs/CHEATS.md`); `quick_death_button` (`lrz`) and `character_switch_button` (`lb`) choose their buttons, the D-pad only while `[input] dpad_move_off` is on |
| `[codes] enabled`, `file` | `off`, `codes.ini` | **Use codes** in the Codes tab, and the codes file beside `config.ini` (`docs/CODES.md`) |
| `[gameplay] manliness_max`, `slide_drive_health` | `off` | **Gameplay changes** in the Enhancements tab, above |
| `[gameplay] fogger_size` | `1` | **Fogger size** in Enhancements > Player options: 0.25 to 4, the Foggers' drawn size; `1` is the original. In co-op the host decides. |
| `[gameplay] hold_dash`, `dash_button` | `off`, `back` | **Hold to dash** and **Dash button** in Enhancements > Player options: `on` doubles the top running speed while `back`, `lb` or `rb` is held; a tap of Back still opens the upgrade window, and `lb` and `rb` reach the game while held. No dash on `lb` while the character switch cheat is on LB. In co-op the host decides whether it is on. |
| `[upgrades] karate_spin_off`, `bash_off`, `spongebowl_off`, `sonic_wave_off`, `star_spin_off`, `cartwheel_off`, `smash_off`, `throw_off` | `off` | the move rows of Enhancements > Player options: `on` plays that move as before its upgrade was bought; the save is unchanged. In co-op the host decides. |
| `[upgrades] menu_button` | `off` | **Upgrades button beside Resume** in Enhancements > Player options: an overlay button that opens the game's own upgrade window. |
| `[ghost] time_trial` | `off` | **Time trial ghost** in Enhancements > Time trials: `on` records Mindy's challenges and draws the best run as a see-through ghost (`docs/GHOST.md`). |
| `[ghost] coop` | `fastest` | **Co-op ghost** in Enhancements > Time trials: `fastest` (both players see the faster player's ghost) or `mine` (each their own); the host's choice is the session's. |
| `[gameplay] popper_sneak`, `spinner_dizzy` | `off` | **Poppers** and **Spinners** in Enhancements > Gameplay changes, above: `on` and a Popper does not notice SpongeBob sneaking behind it; `on` and a Spinner gets dizzy after spinning for `spinner_dizzy_seconds` |
| `[gameplay] spinner_dizzy_seconds` | `10` | **Seconds spinning** under **Spinners**, above: 1 to 60, tenths count; read only while `spinner_dizzy` is on |
| `[gameplay] enemy_clouds` | `same_size` | **Enemy clouds** in Settings > Display, above: `original` (once a frame, as the original game: the clouds shrink above 60), `same_size` or `gamecube`. A `[gameplay]` key, though the row is under the frame-rate cap, because it changes where the clouds reach and so whether they hit. Each game's own in 0.9.10: in co-op the host's decides the hits. |
| `[rings] next_rings` | `1` | **Rings shown at once** in Enhancements > Challenges: 1 to 5; a hand-typed value above 5 is used as 5 |
| `[rings] checkpoints`, `no_time_limit`, `[time] show_both`, `both_tokens` | `off` | **Challenges** in the Enhancements tab, above |
| `[replay] tasks` | `off` | **Replay** in the Enhancements tab, above: `on` starts a finished task fresh when it is chosen in the pause menu (`docs/REPLAY.md`). |
| `[developer] super_guitar`, `always_portal`, `character_switch`, `safe_area` | `off` | the **Developer** tab, above: the developers' own switches. `character_switch` may break a level. In co-op the host's first three are in force for a joiner. |
| `[audio] master_volume`, `music_volume`, `sfx_volume`, `movie_volume` | `100` | 0 to 100. At 100 the sound is exactly what it would be without them. They count in a build without the overlay too. See "Panels other modules fill" below. |

`auto` scale takes the display's own scaling (150%, 200%), raises it for a big window so the text can be
read from a sofa, and lowers it to fit a small one.

## For developers

### Files

All of the GUI is under `src/SB/Core/pc/gui/` and is port-only. The table below describes each file;
`src/SB/Core/pc/PORTING.md` lists them too.

| File | What |
|---|---|
| `iGui.h` | the interface for the rest of the platform layer: the launcher, the overlay's init, shutdown and open state, `iGuiFilterPad`, panel and audio registration |
| `iGui.cpp` | the overlay's ImGui context, toggling, the SDL event watch, the input filter and the window with its tabs |
| `iGuiRender.h/.cpp` | the renderer: the ImGui backend for the running librw device, and the hook on librw's present |
| `iGuiLauncher.cpp` | the launcher, on SDL_Renderer, with every tab of the list |
| `iGuiSettings.cpp` | the Settings tab (in the launcher, Game files first), the Enhancements tab and the Developer tab (`iDevExtras.h`) |
| `iGuiControls.cpp` | the Controls tab, on the input layer's binding API (`iPadControls.h`) |
| `iGuiSaves.cpp` | the Saves tab, on the save store (`iSaveStore.h`): GameCube saves and, as folders, Xbox ones (import whatever the signature; export signed for Cxbx-Reloaded and other copies of the port, or for a real Xbox or xemu with the player's own `keys.bin`; `docs/SAVES.md` section 7), and PlayStation 2 ones (import from a `.psu`, `.max`, `.psv`, a card file (a PS3's `.VM2` too) or PCSX2's folder card; export to a `.psu`, a card file or a folder card; section 8), and a PlayStation 3's `.psv` (export with the stand-in signature, or with the PS3's own from the player's key file, `[game] psv_keys`, not yet confirmed on a PS3; section 9) |
| `iGuiMods.cpp` | the Mods tab, on the mod system (`iMod.h`) |
| `iGuiCoop.cpp` | the Co-op tab and the co-op HUD layer (name tag, notices), on the co-op service (`iCoop.h`). The HUD layer is drawn at every present while co-op is on: with the overlay closed, `iGui.cpp` builds an ImGui frame for it alone without the SDL backend (no input, no cursor change) |
| `iGuiTabs.cpp` | the list of tabs the overlay and the launcher both show (`iGui::TabAt`; a new tab, such as co-op's or a Cheats tab, is a row there), and the About tab |
| `iGuiCheats.cpp` | the Cheats tab, on `iCheats.h` |
| `iGuiCodes.cpp` | the Codes tab, on `iCodesState.h` (the list, My codes, the request file) |
| `iGuiTabs.cpp` | the list of tabs the overlay and the launcher both show (`iGui::TabAt`; a new tab, such as co-op's, is a row there), and the About tab |
| `iGuiPad.cpp` | the on-screen keyboard for every text field ("Typing"): `iGui::TextField`, `IntField`, `FloatField` (ImGui's own fields on a computer), `PadOpen`, `PadHere` (the pad under its field's row), `SliderFlags`, and `TSSM_GUI_PAD_TEST` |
| `iGuiUtil.cpp` | the look, scaling, the system's folder and file dialogs, whole-file reads and writes through SDL, the asset-folder check and the PNG writer |
| `iGuiFilePicker.h/.cpp` | the built-in file browser, for where the system has no file dialog (the Switch, the 3DS) |
| `iGuiSelfTest.cpp` | `TSSM_GUI_SELFTEST` |
| `iGuiNull.cpp` | the whole interface as no-ops, built with `TSSM_GUI=OFF`, except that config.ini's volumes still reach the audio listener |

Four existing port files call into it:

- `iSystem.cpp`:
  - `iGuiLauncherRun()` right after `iConfigLoad()`, before anything takes a setting the launcher can
    change.
  - `iGuiInit()` once RenderWare has started and before the first present.
  - `iGuiShutdown()` in `iSystemExit`.
- `iPad.cpp`: `host = iGuiFilterPad(port, host)` after the host poll.
- `iConfigTable.cpp`: the `[gui]` and `[audio]` rows.
- `CMakeLists.txt`: the `tssm_imgui` library, the GUI sources, the generated notices file, and SDL's
  renderer and dialogs turned on in the vendored SDL.

No shared decomp source changes, and the GameCube build is untouched.

### Drawing the overlay: the present hook

The game renders into a virtual screen at the render size. Each librw device stretches that into the
window's back buffer as the first half of presenting it. The overlay is drawn **after the stretch and
before the flip**, for two reasons:

- It is drawn at the window's own resolution, so text is sharp even at a 640x480 render size on a 4K
  screen.
- It can use the black bars beside a 4:3 picture.

Only librw's GL3 and Vulkan devices have a hook at that point (`setPresentOverlay`). So `iGuiRender.cpp`
takes over the one function pointer every present goes through, `rw::engine->device.showRaster`. librw
itself is not modified. While the overlay is closed, the hook calls librw's own present and returns,
which is the closed overlay's whole cost.

While the overlay is open, each backend does the following:

- **GL3:** sets librw's `setPresentOverlay` to ImGui's OpenGL 3 renderer for this one present, lets
  librw present, and then puts the touch controls' hook back (`iTouchOverlayInstall`). Under the open
  overlay the touch controls are not drawn, and the game is not taking input anyway.
  - The GLSL version comes from the context librw actually got (`gl3Caps`). On Android, ImGui is built
    with `IMGUI_IMPL_OPENGL_ES3`.
- **D3D9:** does the stretch itself, as librw does: `resolveVirtualScreen`, then `StretchRect` into the
  back buffer letterboxed. Then it draws the overlay with ImGui's DX9 renderer and calls `Present`.
- **D3D11:** puts the game's picture into ImGui's background draw list: a view of
  `virtualScreenTexture()`, drawn with blending off and placed with librw's letterbox arithmetic. ImGui's
  DX11 renderer then draws it and the overlay into the back buffer, and the hook calls `Present` with
  the same vsync flag librw would have used.
- **C3D (the 3DS):** the overlay has the bottom screen to itself, which shows nothing of the game's
  (`3ds/c3d/c3doverlay.cpp`, `rwc3d.h`'s overlay calls).
  - **Where:** a 240x320 RGBA8 target of its own in VRAM (300 KB), made once in `iGuiInit` while
    VRAM is still free, its output the bottom screen. RGBA8 like the screen's own buffer, so the
    transfer never widens 16-bit colour. No depth (`TSSM_3DS_GUI_DEPTH=1` adds a D16 buffer).
  - **How:** the device's own 2D program (`vs_im2d`) and vertex format: ImGui's vertices are turned
    into `rw::c3d::Im2DVertex` on the CPU, straight into the frame ring, with the indices after
    them; one combiner stage (the vertex colour, its alpha times texture 0's); blending, no depth
    test, no culling; each command's clip rectangle as the scissor, turned into the sideways target's
    pixels the way the top screen's viewport is. Texture units 1 and 2 are not touched.
  - **Textures:** `ImGuiBackendFlags_RendererHasTextures` with ImGui's atlas in `ImTextureFormat_Alpha8`:
    an A8 texture in linear memory (512x128 is 64 KB), written by the CPU in place at the present
    (the frame before was waited for when this one opened) and freed only after the GPU is done.
  - **When:** at the present, inside the game's frame, before librw's present: one `C3D_FrameEnd`
    sends both screens. Room in the frame ring and the command buffer is taken first
    (`overlayBegin`), so no split of the frame can land inside the overlay; the hard split and the
    read-backs keep the bottom screen's output off. A frame whose draw data hashes the same as the
    last one drawn draws nothing at all, and the screen keeps its picture: most open frames.
    `TSSM_3DS_GUI_ALWAYS=1` draws every one, for measuring.
  - **Closed:** the bottom screen shows one line, drawn at start-up, when the overlay closes and after
    the HOME menu or sleep (the APT hook's count, `i3DSResumeCount`); no other frame costs anything.
  - **Open and idle:** an ImGui frame is built only from an input until four frames after it (and
    every frame while a button is held), otherwise every two seconds (`iGui.cpp`, `Frame`): a built
    frame costs the 3DS's CPU several milliseconds.
  - **Errors:** the error box shuts citro3d down (the target and the textures with it) and takes the
    bottom screen with libctru's console, as before.
- **Vulkan:** uses ImGui's Vulkan renderer through the same present hook as GL3. It records after
  librw's scaling blit, in the single-sample swapchain pass, using the Vulkan device already loaded
  by volk. It recreates the pipeline if the swapchain's color format changes.

Keeping librw's state cache valid:

- Each ImGui renderer saves and restores the device state it changes: a D3D9 state block, and a full
  save and restore in the D3D11 and GL3 renderers.
- The render target and depth surface the hook binds are put back to the ones librw had bound.
- Under GL3, librw is also told to forget its GL state cache.

**D3D9 device resets.** librw resets the device in two cases:

- when the window's client area stops matching the back buffer (`beginUpdate`)
- when the device is lost (`showRaster`)

A reset fails while anything in `D3DPOOL_DEFAULT` is still alive, and ImGui's DX9 vertex buffers and
font texture live there. So they are released wherever a reset can follow: the overlay closing, any
window size, display or fullscreen change (the event watch), and a lost device. ImGui makes them again
on the next frame it draws. A lost device is always left to the present behind the hook.

That present is `rw/devicereset.cpp`'s (`iDeviceReset.h`), in front of librw's: it decides when librw
may reset at all, and has a lost device reset at the next camera update once it can be. The event
watch alone is not enough either: a window restored from another process changes before its events are
pumped, and the reset can come first. So that file also calls `iGuiRenderReleaseVolatile`, through
`iDeviceResetSetReleaseHook`, right before every reset it lets through and whenever it holds one back
from a window that is not minimised (librw reads the window again, and a size that arrives in between
still resets). See `docs/RENDERING.md`, "Direct3D 9 device resets".

### Events and input

SDL has one event queue per process, and it already has two readers. `iWindowPump` takes the window's
range of events and `iPadHostPoll` takes the controllers' range. The GUI does not read the queue: it
watches it with `SDL_AddEventWatch`, which sees every event as it is queued, during whichever
`SDL_PumpEvents` queued it. The queue is left untouched for its owners. Only events on the main thread
are handled.

- **The toggle key, three-finger tap and window changes** are seen by the watch.
- **ImGui's events** (keys, text, mouse, touch-as-mouse) are passed to `ImGui_ImplSDL3_ProcessEvent`
  only while the overlay is open.
- **Controllers.** ImGui's SDL3 backend runs in manual gamepad mode. It is handed the controllers the
  input backend already has open, so it neither opens nor closes devices itself.
- **The game's input.** `iGuiFilterPad` runs inside `iPadUpdate`:
  - It notices the physical Back+Start, not the bindings, so rebinding Start cannot make the overlay
    unreachable.
  - While the overlay is open, it answers a connected pad with nothing pressed. The game sees no
    input, and does not see a missing controller either.
  - After the overlay closes, it masks the buttons that were held at that moment until each one is
    released.
  - On the 3DS, START or SELECT going down alone is held back from the game for up to 120 ms
    (`TSSM_3DS_COMBO_MS`): the game acts on each press by itself (pause, the upgrade window), and the
    other button may follow. If it does, the overlay opens and the game sees neither; if not, the
    button reaches the game late, or for one frame when it was a tap already let go. The game bits
    held back are the ones the `start` and `back` bindings set, so a rebinding is followed.
- **The 3DS's bottom screen.** SDL gets a window there (`iWindow3DS.cpp`) for ImGui's SDL3 backend;
  SDL's 3DS driver makes no framebuffer for it. SDL's touch-to-mouse is off, and the event watch hands
  the bottom screen's finger events to ImGui as touch input itself. ImGui's IME hook is cleared, so
  nothing can call `SDL_StartTextInput`, which opens the system keyboard there.

### Scale and touch

- `iGui::AutoScale` takes `SDL_GetWindowDisplayScale` over the pixel density, raises it to at least
  `window height / 1080`, and caps it so a window of about 900x620 units fits. The result is rounded to
  eighths. `[gui] scale` overrides it.
- The overlay's font is ImGui's scalable default (`AddFontDefaultVector`) at 16 px times the scale.
- On Android, `ImGuiConfigFlags_IsTouchScreen` and larger touch padding are set. `TSSM_GUI_TOUCH=1`
  sets it on a computer too, with the phone's on-screen keyboard for every field
  (`iGui::PadFirst`), so tests and captures see the phone's layout.
- On the 3DS the scale is 0.8125 (13-pixel text on the 320x240 screen), with tighter padding, no
  rounding, a 14-pixel scroll bar, and every line of a tab wrapped at the screen's edge. `[gui]
  scale` goes from 0.625 to 1 there.
- **Text fields** go through `iGui::TextField` (and `IntField` / `FloatField` for numbers), never
  `ImGui::InputText` directly: on a computer it is that call, unchanged; with `PadFirst()` the field
  is drawn `ImGuiInputTextFlags_ReadOnly`, so ImGui never asks the SDL backend for text input
  (`ImGui_ImplSDL3_PlatformSetImeData` starts it only for an editable active field), its activation
  opens the pad instead (`ClearActiveID` in the same frame), and the small Keyboard button makes it
  editable and focuses it. The caller puts `iGui::PadHere()` where the row after the field begins.
  The pad reads which keys to light from the field's own character filter (`PadSpec::keys`
  overrides it) and writes into the field's buffer at its end; an active field (the real keyboard
  on a computer) takes the new text through `ReloadUserBufAndMoveToEnd`. Sliders take
  `iGui::SliderFlags(...)` (`ImGuiSliderFlags_NoInput` with `PadFirst()`; on the 3DS and the
  Switch every slider also has `iGui::kSliderFlags`' `NoInput`).

### Panels other modules fill

The Controls, Saves and Mods tabs belong to the modules that own those things. A module replaces the
built-in panel with its own:

```cpp
#include "gui/iGui.h"

static void DrawSavesPanel(void*) { /* any ImGui calls */ }
...
iGuiSetPanel(IGUI_PANEL_SAVES, DrawSavesPanel, NULL);
```

The draw function runs inside the tab, between `ImGui::NewFrame` and `ImGui::Render`. Passing NULL puts
the placeholder back.

The built-in panels are the real ones, each on its module's interface:

- **Controls** on `iPadControls.h`: rows, get/set/add/remove/reset, capture, labels, who uses an
  input, the `[input]` settings checked against the settings table, live state. `iGui.cpp` calls
  `iPadControlsSetMouseCapture(false)` while the overlay is open (`iMouseLookAllow`).
- **Saves** on `iSaveStore.h`: `iSaveStoreList`, a look-only `iSaveStoreImportData` pass to fill the
  import dialog and one call per save (`pick`) to import, `iSaveStoreExportGCIData`,
  `iSaveStoreExportZipData`, `iSaveStoreExportFolder`, `iSaveStoreBackups`, `iSaveStoreRestore`,
  `iSaveStoreDelete` and `iSaveStoreAutoSaveSlot` (the slot the game autosaves to, from the game's
  own autosave cache). Files go in and out through SDL's streams, so a path the system's dialog
  answers with works whatever it is (an Android `content://` URI included). An export adds `.zip`
  or `.gci` to a file name typed without one, but never to a URI: the dialog has made that exact
  document, and a URI with an extension added names another one, which the game may not write.
- **Mods** on `iMod.h`: `iModCount`/`iModGet`, `iModSetEnabled`, `iModMove`, `iModSaveList`,
  `iModRescan`, `iModInit` (again, for the global switch), the conflicts and the log.

The audio sliders are stored in `[audio]` and handed to the sound system through
`iGuiSetAudioListener(fn)`. The function is called once when it is registered and again whenever a
slider moves, with volumes from 0 to 1. `iSnd.cpp` registers it at `iSndInit`, before any movie can play:

- The mixer (`iSndHostSDL.cpp`) has a level per group of voices (`iSndHostSetGroupGain`): music (the
  game's sound category 3), movies (category 4, a cutscene's track) and effects (the rest), each set
  to that slider times Master. The reverb's bus takes the effects level after the reverb, so its tail
  follows the slider at once.
- The levels are atomics. The game thread sets one and the mixer reads it once a block, so neither
  waits for the other. The mixer moves to a new level by itself, full scale in 20 ms at most,
  whatever the size of its blocks, so a jump cannot click. A voice stays where it would be: silent
  voices still advance and still end when they should.
- A movie's sound (`iFMVAudioSDL.cpp`) is scaled on the way into its stream, on the game thread, by
  Movies times Master and the same 20 ms ramp. A change is heard once what is already queued has
  played, at most 160 ms.
- The game's own volumes sit above all that, untouched: `xSndMgr` still gives each voice its level
  times its category's (`iApplyMix`), and a movie starts at `xFMVGetBinkCompliantVolume`, the
  console's level for it.
- At 100 all of this multiplies by exactly 1, which leaves every sample as it was.

### The launcher

The launcher runs before the game has a window or a device, so it opens its own window and draws with
SDL's renderer through ImGui's SDL_Renderer backend. SDL picks the renderer: Direct3D 11 or 12 on
Windows, OpenGL or Vulkan elsewhere, OpenGL ES on Android. The launcher is taken down completely before
`iSystemInit` continues, including `SDL_QuitSubSystem` of the video and gamepad subsystems it started.

Its tabs are the overlay's (`iGui::TabCount`, `iGui::TabAt`). Each tab's `notBeforeGame` says, in
one line, what keeps it from working before the game runs, or nothing; the launcher greys such a tab
and shows the line. So that each tab works before the game:

- The input layer is brought up for the launcher: `iPadHostInit`, then `iPadHostPollDevices` once a
  pass, which opens and closes controllers as they come and go without reading anything for the
  game. The Controls tab then names the controllers and its bindings take a key, a mouse button or a
  controller button (`iPadHostCaptureKey`, `iPadHostCaptureButton`). `iPadHostExit` takes it down
  before the game brings it up again in `xPadInit`. The input layer's event watches are added once
  per process, and SDL's event subsystem is kept up from the launcher to the end of the process
  (`SDL_InitSubSystem(SDL_INIT_EVENTS)`), so they survive the launcher's video going down. What the
  launcher left queued is flushed, and `iPadHostExit` throws away the mouse's movement, clicks and
  wheel counted meanwhile (`iPadKeyboardForgetMouse`). Mouse look (`iMouseLookUpdate`) and the menu
  pointer (`iMenuMouseUpdate`) run only from the game's own poll, so neither acts in the launcher.
- The Mods tab reads the mods folder (`iModRescan`) when it is first shown; `iFileInit` reads it
  again.
- The Saves tab uses the save folder `[game] save_folder` names (`iSaveStoreSetConfigRoot`, as
  `ApplyConfig` sets it), and is greyed while another running copy holds that folder
  (`iSaveStoreFolderHolder`, which asks `iHostInstanceHeld` without claiming it).
- ImGui's SDL3 backend reads the controllers the input layer has open (manual mode,
  `iGui::UseOpenGamepads`), as the overlay's does.

The folder picker is `SDL_ShowOpenFolderDialog`. Its answer can arrive on another thread, and it is
handed to the frame under a mutex.

The folder check is `iGui::CheckAssetFolder`:

- `boot.HIP` and `font.HIP` must be present, in any letter case.
- The `PLAT` id in `boot.HIP` must be the Xbox's (`BX`), the GameCube's (`GC`) or the PS2's
  (`PS2`); any other is refused with the reason. The check's line names the release ("Found
  boot.HIP and font.HIP from the PlayStation 2 release.").
- A GameCube disc extracted with Dolphin (`files\` and `sys\`) is accepted at either level: the
  game reads the `files\` folder of it (`iFileAssetRoot`).
- The folder above the game's files, and disc images, are recognised and explained.

If `TSSM_ASSETS` is set but points at the wrong folder while `[assets] path` is right, **Play** drops
the variable for that run.

### Build

- `TSSM_GUI` (ON by default) builds the GUI. OFF builds `iGuiNull.cpp` instead, and nothing else
  changes.
- `tssm_imgui` builds the ImGui core plus these backends:
  - `sdl3` and `sdlrenderer3`, always
  - `dx9` for `D3D9`
  - `dx11` for `D3D11` (links `d3dcompiler`)
  - `opengl3` for `GL3`
  - `vulkan` for `VULKAN` (uses the same volk loader as librw)
- The vendored SDL is built with `SDL_RENDER` and `SDL_DIALOG` on. An installed SDL3 normally has both.
- The About tab's version line is the branch and `git describe` at configure time, or `TSSM_VERSION_LINE` when
  given (a release build's version). Its heading, the overlay's title, the launcher's heading and both windows'
  titles are `TSSM_PC_TITLE` ("TSSM Dehydrated" by default; src/SB/Core/pc/README.md) until the game's files are
  accepted -- the launcher's check of the folder Play would use, or the game's start-up check -- and then, for the
  default name only, the long name "The SpongeBob SquarePants Movie: Dehydrated" (`iHostDisplayTitle`, iHost.h).
  The launcher's window is retitled the frame its folder is found good (and back if it is lost); the game's window
  opens after the check. The overlay keeps its ImGui id (`###tssm_overlay`), so it stays the same window when the
  name changes. Message boxes, `config.ini`'s first line and `tssm.exe`'s version information keep `TSSM_PC_TITLE`.
  `tssm_titletest` checks the names; `tools/title_test.py` reads the real windows' titles.
- The About tab's notices are generated at configure time into `gui/iGuiNotices.inc` in the build directory, from each
  component's own license file: this repository's `LICENSE` (CC0), ImGui, SDL, librw, FFmpeg's
  `copyright` from vcpkg, and Vulkan's when that backend is built.

### Debug switches

All of these are environment variables.

| Variable | What it does |
|---|---|
| `TSSM_GUI_OPEN=1` | open the overlay at the first frame |
| `TSSM_GUI_TAB=<settings\|enhancements\|controls\|saves\|mods\|coop\|cheats\|codes\|developer\|files\|about\|all>` | bring that tab to the front. `all` steps through every tab, one capture each; a list (`saves,mods`) steps through those. With `TSSM_GUI_CAPTURE`, the launcher does the same with its tabs first, as `launcher_<tab>`. |
| `TSSM_GUI_OPEN_AT=<n>` | open the overlay at the n-th present instead of at startup, so a capture shows it over the game (with `TSSM_INPUT` to get there) |
| `TSSM_GUI_IMPORT=<file>` | open the Saves tab's import dialog for that file the first time the tab is drawn, as if it had been picked |
| `TSSM_GUI_SAVES_SCROLL=<0..1>` | keep the Saves tab scrolled that far down (1 is the bottom), so a capture shows the sections below the first screenful |
| `TSSM_GUI_SCROLL_TO=spinners` | keep the Enhancements tab scrolled to the Spinners rows of Gameplay changes, for a capture of them; `enemy_clouds` keeps the Settings tab scrolled to the Enemy clouds row of Display |
| `TSSM_GUI_ENHANCEMENTS_SCROLL=<0..1>` | the same for the Enhancements tab (its Gameplay changes and Challenges rows are below the first screenful) |
| `TSSM_GUI_CODES_OPEN=1` | open every heading of the Codes tab's list, for a capture |
| `TSSM_GUI_CODES_SCROLL=<0..1>` | the same as `TSSM_GUI_SAVES_SCROLL`, for the Codes tab |
| `TSSM_GUI_CLICK=<n>:<label>[,...]` | from the n-th present on, a real left click on the overlay button with that label (the Upgrades button beside Resume, the Cheats tab's Give points and group headings; its switches by the code's or the Extras item's name, a port cheat's config word such as `infinite_health`, a button choice's key such as `cheats.quick_death_button` and then the choice's own words, such as `D-pad down`; at most 8): SDL's mouse events pushed into the queue as a mouse's are, at the button's middle, once it is drawn (scrolled into view first). The log names each click, and a button not drawn within 120 presents of its time (`tools/player_opts_runs.py`) |
| `TSSM_GUI_TOUCH=1` | a phone's layout on a computer: touch sizes and words, and the on-screen keyboard for every text field, with the Keyboard buttons ("Typing"; `tools/pad_test.py`, `coop_test.py --phone`) |
| `TSSM_GUI_PAD_TEST=<n>:<action>[;...]` | from the n-th present on, in order (`gui/iGuiPad.cpp`): `tap=<target>` (SDL's touch-mouse events at a field by its label, `kbd:<label>` its Keyboard button, `key:<c>` a key of the pad, `key:Shift` / `Symbols` / `Space` / `Delete` / `Clear` / `Enter` / `Keyboard` / `Done`; brought into view first), `type=<text>` (taps on the pad's keys, Shift and the symbols' page as needed; `\|` is Enter; no key is logged), `vpad=<a.b.x.y.start.back.up.down.left.right, name*N>` (a virtual controller, 4 presents down, 4 up), `check=<label>` (the field's length, its text unless it is a password or a join code, whether the pad is open for it, whether it is typed in, whether the system keyboard is on, whether the overlay asks for it and whether the window has the keyboard focus), `match=<label>\|<text>` (whether it reads that text, neither logged), `view` (whether the pad and its field are all in view, the pad under it; the keys' height and the shortest allowed; a box's lines), `typed` (the keys the pad typed since the last), `shift=<pixels>` / `shiftdown=<pixels>` (the space above the open pad's field becomes that tall on the frame the next typed key's release, or press, reaches the overlay), `shot=<name>`, `close`. Each key `type` taps is checked to have typed its character (logged when it did not), and a tap waits a frame after one in which what is above the pad moved |
| `TSSM_GUI_CAPTURE=<file.png>` | write the window's back buffer, with the game's picture and the overlay exactly as presented, after the overlay has been open for N frames. A `%s` in the name becomes the tab's name, or `launcher` (`launcher_<tab>` with `TSSM_GUI_TAB`). Also opens the overlay. |
| `TSSM_GUI_CAPTURE_FRAMES=<n>` | N for the capture above. Default 30. |
| `TSSM_GUI_HUD_CAPTURE=<n>:<file.png>` | write the window at present n with the overlay closed: the game's picture and the co-op HUD layer (name tag, notices) exactly as presented. Only while co-op is on (the HUD layer is what draws then). |
| `TSSM_GUI_EXIT=1` | exit with code 0 once the captures are written |
| `TSSM_GUI_CLOSE=1` | close the overlay once the captures are written, so the game goes on in view (`tools/coop_test.py`) |
| `TSSM_GUI_SELFTEST=<frames>` | right after `iGuiInit`, present that many frames of a test picture through `RwCameraShowRaster` with the overlay open, then exit |
| `TSSM_GUI_SELFTEST_RESIZE=<w>x<h>` | resize the window a third of the way into the selftest. Under D3D9 this is a device reset with the overlay open; with a different shape it shows the letterbox. |
| `TSSM_GUI_SELFTEST_PAD=1` | attach an SDL virtual controller and play a scripted set of presses through the input backend and `iGuiFilterPad`, logging what the game would see |
| `TSSM_GUI_SELFTEST_CONTINUE=1` | go on into the game after the selftest instead of exiting |
| `TSSM_GUI_LAUNCHER=<auto\|always\|never>` | override `[gui] launcher` |
| `TSSM_GUI_LAUNCHER_PLAY=<n>` | press Play after n frames, if the folder is good (and the launcher's tab captures are written) |
| `TSSM_FILE_PICKER=<auto\|system\|builtin>` | override `[gui] file_picker` |
| `TSSM_FILE_PICKER_DIR=<folder>` | the folder holding `import/` and `export/` for the built-in file browser |
| `TSSM_GUI_SCRIPT=<steps>` | play input into the open overlay: steps apart by spaces or commas, each `<frame>:<action>`, the frame counted from the overlay opening. Actions: `a b x y` (face buttons by position, `a` the bottom one), `up down left right`, `l r`, `enter esc backspace tab space kup kdown`, `click:X:Y`, `drag:X:Y:X2:Y2`, `wheel:X:Y:N`, `tab:<name>`, `shot:<name>`, `quit`. With `TSSM_GUI_SELFTEST` this drives a tab without a game running. |
| `TSSM_GUI_SCRIPT_SHOTS=<file.png>` | where `shot:<name>` writes; `%s` becomes the name |
| `TSSM_GUI_PAD_HINTS=<xbox\|playstation\|switch>` | the built-in file browser's button hints for that controller, with none plugged in (for a capture) |
| `TSSM_PAD_LABELS=switch` | (PC only) every label as the Switch build shows it: the game's prompts, the Controls tab, the hints (docs/SWITCH.md, Controls) |
| `TSSM_PAD_LABELS=3ds` | (PC only) the same for the 3DS's letters, and the combo named START + SELECT |
| `TSSM_3DS_COMBO_MS=<ms>` | (3DS) how long START or SELECT alone is held back from the game; 0 turns the hold-back off. Default 120. |
| `TSSM_3DS_GUI_ALWAYS=1` | (3DS) draw the bottom screen every open frame, not only when its picture changed |
| `TSSM_3DS_GUI_DEPTH=1` | (3DS) give the bottom screen's target a depth buffer |
| `TSSM_C3D_STATS=1` | (3DS) also a line a second while the overlay draws: ImGui's time a frame, the conversion's, frames drawn and unchanged, draws, indices, ring bytes, textures |

On the 3DS `TSSM_GUI_CAPTURE` and `shot:` write one 400x480 picture of both screens as the console
shows them: the top one above, the bottom one centred below it. `[gui] overlay = off` in config.ini
turns the overlay off there.

Example: every tab on OpenGL, letterboxed, written into a scratch folder:

```
set TSSM_GUI_SELFTEST=500
set TSSM_GUI_SELFTEST_RESIZE=1280x720
set TSSM_GUI_TAB=all
set TSSM_GUI_CAPTURE=C:\scratch\gl3_%s.png
set TSSM_GUI_EXIT=1
tssm.exe          (with [video] backend = gl3, width = 640, height = 480, mode = windowed)
```

### Known limits

- Vulkan overlay captures with `TSSM_GUI_CAPTURE` require a swapchain that supports transfer reads
  and an 8-bit RGBA or BGRA color format. The swapchain is made readable only once a capture is
  asked for, and librw rebuilds it then.
- **Android has not been built or tested yet.** The CMake arm (GLES 3) is written. These still need a
  device:
  - the launcher (Android has one window, and the launcher closes it before the game opens its own)
  - the folder picker
  - the three-finger tap
- **Only the game's input is paused, not the game.** Opening the overlay mid-level leaves the level
  running, with SpongeBob standing still. Pausing the game itself would need a call into the game's
  pause path.
- **The file dialogs** are SDL's, or the built-in browser where SDL has none (the Switch). On Android
  the folder export (GCI folder) needs a folder path the system's picker may not give; the zip and
  `.gci` exports and every import go through SDL's streams and do not. The built-in browser cannot
  type a file name: it saves under a name it makes.
- A debug build's Direct3D 11 device asks for the D3D11 debug layer (`D3D11_CREATE_DEVICE_DEBUG` in
  librw), which fails on a machine without the Windows "Graphics Tools" feature. A release build is not
  affected. This is librw's behaviour, not the GUI's.
