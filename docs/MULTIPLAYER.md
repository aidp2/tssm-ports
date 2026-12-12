# Online co-op (two players)

Protocol 13 (0.9.9, sections 17 and 18) shares the host's cheats, Developer switches, gameplay
changes and challenge options with the guest while joined. Leaving restores the guest's own choices, including the points
multiplier. Both players need matching builds.

This document is the design for two-player online co-op in the PC port. One
player hosts, the other joins by IP address and port, and both play in the
same level at the same time. It covers the architecture, the milestones, the
exact scope of the first milestone, the security rules every milestone keeps,
and what the two players need.

Status: M1 (ghost buddy), M2 (shared enemies and objects, with stall
tolerance: 5.11), M3 (combat, damage and death for both, and the host's
pickups: section 6), M4 (playing through together: level changes,
cutscenes, saving, characters, costumes; section 7) and M5 (polish: the join
flow, joining again after a drop, the connection on screen, the guides
`docs/HOSTING.txt` and `docs/JOINING.txt`; section 8) are implemented on
branch `port/coop`, which is built on the port's 0.8. Branch `port/coop.09`
is the same co-op on 0.9, with the fix for King Neptune's dizzy sound after
the ending, the SpongeBall kept at full speed on a slow PC, and protocol
version 6 (8.12). Branch `port/coop.10` adds local co-op: two copies of the
game on one PC that join each other by themselves (section 12; its first
part, without split windows, controllers or sound rules yet). Branch
`port/fix14.coop` fixes what the first played session found (hits and boxes
that came and went, the combat arenas, tokens and moves per save) with
protocol version 7 (section 13). Branch `port/lan` is the home-network work:
one co-op version on every device, protocol version 8 (section 14). Branch
`port/coopsync` makes the two games one world: the guest's game loads every
level from the host's level block, copies the host's switches while both
play (the level's state table), shared platforms and breakables are solid as
on the host, a button the guest presses is pressed on the host's game too,
and a guest at its title can join the host's level with no save of its own
(Join level), protocol version 9 (section 15; its review fixes in 15.11).
The networking core (sockets, handshake, crypto, message parsing, rate limits) was written and fuzzed as a standalone prototype before
this document, and M1 imports it.

Contents

1. What co-op is, for the players
2. Architecture
3. Milestones
4. M1 in detail
5. M2 in detail
6. M3 in detail
7. M4 in detail
8. M5 in detail
9. Security requirements (every milestone)
10. What the two players need
11. Open decisions
12. Local co-op: two copies on one PC
13. Playing as one game: hits that land, and one progress (protocol version 7)
14. Co-op on the home network, across devices (protocol version 8)
15. One world for host and guest (protocol version 9)

---

## 1. What co-op is, for the players

- One player is the **host**. They start the game, open the overlay (F1),
  go to the **Co-op** tab and press **Host**. The game shows a join code.
- The other player is the **guest**. They open the Co-op tab, type the host's
  address (for example `203.0.113.7:2171`) and the join code, and press
  **Join**.
- Each player runs their own copy of the game with their own game files and
  their own controller. Only game state and input travel between the two
  games. No game files, textures, sounds, saves or anything else from the game
  discs are ever sent.
- The host's game is in charge of the world: enemies, objects, progress,
  level changes and cutscenes. The guest's game shows that world and plays
  its own character in it. When the host leaves a level, the guest goes
  along, and both start the next one together.
- Each player plays the character they like, and can switch at any time
  (a tap of LB, or the Co-op tab): by default the guest takes the other
  character than the host's, but both may be SpongeBob, or both Patrick.
  Each can also wear a costume their own save has unlocked (section 7).

Co-op is off unless a player turns it on. With co-op off the game is exactly
the single-player game: no socket is opened and no co-op code runs.

---

## 2. Architecture

### 2.1 The choice: a host-authoritative listen server with one guest

The host's game is both a player and the server. It accepts exactly one
guest. There is no separate server program, no relay and no third-party
service; the guest connects straight to the host through a forwarded UDP port
(like a Minecraft server).

The host is the authority for everything that is shared:

- enemies (AI, position, animation, health, death),
- world objects (moving platforms, buttons, doors, destructibles),
- pickups, triggers, tasks and level progress,
- level changes and cutscenes,
- the save.

Each game is the authority for **its own player's movement**. The guest's
character runs on the guest's machine with the game's own, unchanged player
code, so jumping and running feel exactly like single-player with zero input
delay. The guest tells the host where it is; the host checks that this is
plausible (speed and teleport limits) but does not re-simulate it.

### 2.2 Why each game simulates its own player

The game was written for one player, and that assumption is everywhere:

- there is one player entity (`xglobals->___player_ent_dont_use_directly`),
  and one `globals.player` (about 7.7 KB of state: health, the three
  character settings, carry, lasso, bubble, checkpoint, inventory);
- about 200 file-scope variables in `zEntPlayer.cpp`, plus singletons for
  bungee, cruise bubble and out-of-bounds, plus statics in the lasso, thrown
  object and camera code;
- about 2,000 reads of `globals.player.` and about 680 uses of the player
  pointer across the game code, and about 180 reads of `globals.pad0`.

Two ways to get a second player were considered:

- **(a) Puppets (chosen).** Each machine runs its own player exactly as
  single-player does, and draws the other player as a *puppet*: a model whose
  position and animation come from the network. Shared things are owned by the
  host and replicated.
- **(b) Two real players in one simulation (rejected).** The host would run
  the guest's player too, which means saving and restoring all of the state
  above around a second player update every frame, and redirecting every pad
  read. It touches a large share of the game code (much of it byte-matched to
  the GameCube game), and the guest would feel the full network round trip on
  every jump. It would only make sense for split-screen on one PC, which is
  out of scope.

Lockstep or rollback (both machines simulating everything from shared inputs)
is also rejected: the game runs with a variable frame time and was never
written to be deterministic across machines, and an input delay would ruin
platforming.

The same split is what the successful decomp-based co-op projects use (the
local player stays the game's one player; remote players are driven from the
network), and each of them reached "see the other player" first, then shared
progress, then shared enemies.

### 2.3 The puppet

(M4 replaced the model choice below with a model of the partner's own: 7.5.
The driving of the puppet is unchanged.)

On each machine the partner is drawn with a **model that is already loaded
and not in use**. In the levels that load both characters (BB02, BB03, DE01,
TT01, TR02, TR03, JK01, JK02, PT01 in `sb04.ini`'s `ScenePlayerMapping`), the
game builds both SpongeBob's and Patrick's model chains with their full
animation tables, and only draws the active one. So if the host plays
SpongeBob, the host draws the guest with its own idle Patrick model, and the
guest draws the host with its own idle SpongeBob model. Each machine renders
from its own files.

How the puppet is driven, without running any of the player's game logic:

- The model's animation is set with `xAnimTableGetStateID` +
  `xAnimPlaySetState` (state ID from the network) and its time is written
  directly. The puppet's animation is **never** updated with
  `xAnimPlayUpdate` / `xModelUpdate`, so no transitions, state callbacks or
  animation effects (sounds, particles) run for it. `xAnimPlaySetState`
  leaves `LastTime` at -1, so stopping effects does nothing either.
- The pose is computed with `xModelEval`. During that call the puppet's
  `BeforeAnimMatrices` callbacks (the animation's own and its state's) are
  set to NULL and restored afterwards, because the player's callbacks read
  `globals.player`.
- Its matrix is built from the network position and yaw. (Protocol 19: from
  the partner's whole orientation, and its animation gets the partner's two
  blend weights: 23.)
- It is drawn with `xModelRender` (model buckets) next to the local player.

From M2 on, the host also lets its enemies see the partner. There is no second
player entity: while one enemy updates, the host's own player entity is moved
to where the guest is (the *stand-in*, 5.4) if the guest is the nearer player,
and put back right after. On the guest, host-owned enemies and objects become
puppets in the same way as the partner (5.5).

### 2.4 What the guest simulates locally, by milestone

| Thing | M1 | M2 | M3 | M4 |
|---|---|---|---|---|
| Guest's own player (movement, animation, camera, HUD) | guest | guest | guest | guest |
| Enemies | each its own copy | host; guest shows puppets | host | host |
| Moving platforms, doors, buttons, destructibles | each its own copy | host | host | host |
| Destructibles (crates, barrels) | each its own copy | host's breaks shown; guest's own stay local | host | host (the guest's hits claimed since protocol 7, 13.2) |
| Guest's attacks on enemies | own copy | no effect yet | sent to host, host decides | host |
| Damage to the guest | own copy | none yet (enemies' attacks run only on the host, and miss the stand-in) | host decides, guest applies (touching an enemy: the guest's own collision) | host |
| Guest's death | own game | own game | respawn next to host, no reset | same |
| Pickups | each its own | each its own | host decides, counts them | host decides |
| Triggers, tasks | each its own | each its own | each its own | host decides |
| A level's saved switches as it starts (dispatchers, buttons, triggers, timers, counters) | each its own save's | same | same | same; since protocol 9 the host's, at every load (15.2) |
| Switches while both play (buttons, triggers, dispatchers, scripts' and timers' on, hidden walls' collision) | each its own | same | same | same; since protocol 9 the host's changes copied (15.4), but what a camera's trigger shows or hides stays each game's own, and a generator the host's game switched runs as on the host |
| A button the guest presses | each its own | same | same | same; since protocol 9 pressed on the host too, without the host's player taking its camera show (15.5); one the host refuses goes back up on the guest |
| Level changes, cutscenes | each its own | guest follows host's level | same | host-driven, synced |
| Saving | each its own save | guest does not autosave in co-op | same | host's save only; since protocol 9 a guest can join from its title with no save at all, playing with the host's progress (Join level, 15.6) |

M1 is deliberately a "ghost buddy": both players are in the same level and
see each other move and animate, but each fights their own copy of the
world. It proves the whole pipeline (connection, security, port forwarding,
puppet animation) and is already fun.

### 2.5 Identity: what both games must agree on

Both games must give the same identifier to the same thing.

- **Build.** The handshake carries a build ID: the first 16 bytes of
  SHA-256 over a fingerprint of the code both games share and the protocol
  version. Up to protocol 7 the fingerprint was the git commit; from 8 it is
  the git object IDs of the game code and the co-op and protocol files, so
  the PC, Android and Switch branches of one co-op release give the same ID
  (14.1). Different builds are refused with a "different version" message.
  x86 and x64 builds of the same code can play together, because nothing is
  sent as a raw struct. The protocol version
  goes up when the messages change, and also when the game under them does
  in a way the two must not mix: version 6 is the move to the port's 0.9
  (8.12), so a 0.8 co-op copy and a 0.9 one refuse each other by version
  before anything else is compared, in both directions.
- **Game files.** The handshake carries an asset hash: SHA-256 over the
  sorted list of (lower-case relative path, size, SHA-256 of the content) of
  every file the game reads under the asset folder, plus the hashes of the
  enabled mods. It is cached in the save folder by (path, size, modified
  time), so it costs a few seconds once. Different files (another region,
  another release, different mods) are refused with a "game files differ"
  message. Only the hash is sent, never a file.
- **Things in a level.** From M2 on, shared things are named by a *net ID*:
  an index into a table the host and the guest both build from the level's
  own entity order. The tables match because the files match; each level
  change also re-checks that level's file hash. Net IDs are never pointers
  and never used as addresses; an unknown or out-of-range ID is rejected.
- **Animation states** are named by the game's own `xAnimState::ID`, looked
  up in the receiver's animation table. An ID that is not in the table is
  ignored (the puppet keeps its last pose).
- **Levels** are named by the game's 4-character scene ID (`BB02`).

### 2.6 Code layout and rules

- Network and co-op code lives in `src/SB/Core/pc` (files `iNet*` and
  `iCoop*`) and `src/SB/Core/pc/gui/iGuiCoop.cpp`.
- The game code is touched only at a few choke points, each inside
  `#ifdef PLATFORM_PC` and each a single call into `iCoop*` that returns at
  once when co-op is off:
  - M1: after the player update in the game loop (`zGame.cpp`), and after
    the player render in `zSceneRender` (`zScene.cpp`).
  - M2: the enemy update loops (`zMODEnemy::Timestep` / `PostTimestep` in
    `zNMECommon.cpp`), enemy damage (`zNMECommon::Damage`,
    `zNMETiki::Damage`), the scene's update loop (`zSceneUpdate`, for
    platforms), the update cull (`xUpdateCull_DistanceSquaredCB`), the
    player's damage and event entry points (`zEntPlayer.cpp`) and the
    autosave (`zSaveLoadAutoSaveUpdate`). Section 5.8 lists them.
  - M3: the enemy damage functions (`zNMECommon::Damage`,
    `zNMETiki::Damage`, which every player attack ends in),
    `zEntPlayer_PowerupLevel`, the player's damage functions and event
    handler, the hazard update loop, the end of the player's defeat, the
    pickup check. Section 6.6 lists them.
  - M4: the level's start (`zGameUpdateMode`), the portal callback, the
    cutscene manager and the camera fly-through, the save by hand, the
    costume rule, the player's packs and model info. Section 7.7 lists them.
- The GameCube build must stay byte-identical: `main.dol` sha1
  `f772db7f38b9b55e27169822ed17184fa2dc2574`. Every hook is a `PLATFORM_PC`
  block that adds nothing to the GameCube code path. Rebuild the GameCube
  target and check the sha1 after every change to a game file.
- With co-op off, single-player behaviour is unchanged and
  `tools/regress.py` passes.
- A build without co-op (`-DTSSM_COOP=OFF`, always the 3DS, which has no
  co-op) leaves out every `iNet*` and `iCoop*` file and `gui/iGuiCoop.cpp`.
  `iCoopNull.cpp` and `gui/iGuiCoopNull.cpp` take their place: each call the
  shared code makes gives co-op's "off" answer, and there is no Co-op tab.
  `iGameplayShared.cpp` is not a co-op file and stays in every build (the
  Gameplay changes and the cheats read through it). A new hook in shared code
  needs its "off" answer in `iCoopNull.cpp` too; the PC build with
  `-DTSSM_COOP=OFF` shows a missing one as a link error.
- Sockets are the operating system's own (Winsock2 on Windows, POSIX on
  Linux/Android, libnx's BSD sockets on the Switch, IPv4 only there) behind a
  small `iNetSock` interface. The random source is the system's too:
  `BCryptGenRandom`, `arc4random_buf` on Android, csrng (then the kernel's
  generator) on the Switch, `getrandom` or `/dev/urandom` elsewhere.
  No networking library is used. On Windows the only additions to the link
  are `ws2_32`, `bcrypt` and `iphlpapi` (the interface list for finding
  games on the home network, 14.2), all part of Windows.
- Commits on branch `port/coop` are titled `port/coop: ...`.

### 2.7 Threading

Level loads block the game thread for seconds. So the socket and the session
live on their own I/O thread that keeps answering keepalives during loads. The
game thread and the I/O thread exchange messages through two small fixed-size
mailboxes (latest partner state, plus a bounded queue for events), protected by
a mutex. The game thread never touches the socket and the I/O thread never
touches game state.

---

## 3. Milestones

Each milestone is playable on its own and has a test that two copies on one
PC can run. Estimates are rough engineering time.

### M1: Ghost buddy (about 1-2 weeks)

Both players in the same level see each other run, jump and animate, with
the guest playing the other character. Each has their own enemies and items.
Includes the whole network core with full security, the Co-op tab, config and
command-line options, and the two-copy test. Section 4 has the details.

Done when: the two-copy test passes, wrong password / wrong version / wrong
files are refused with a clear message, the network unit test and fuzz loop
pass, regress passes with co-op off, and the GameCube sha1 is unchanged.

### M2: Shared enemies and objects (about 3-5 weeks)

Section 5 has the details as built; the plan was:

- **Follow the host's level.** When the host is in another level, the guest
  gets a "Go to host's level" button (and an auto-follow option): the guest
  loads the host's scene at the host's position, through a PC-owned portal
  whose scene and marker come from the host (not from the guest's own unlock
  state, which can differ).
- **Host snapshots.** The host sends a snapshot 30 times a second: for each
  enemy and each shared object, its net ID, position, yaw, animation state and
  time, and flags (active, visible, dead). Snapshots are deltas against the
  newest one the guest acknowledged, limited to 1,200 bytes, with the nearest
  things first and the rest rotated into later packets. They are unreliable
  (the newest wins); the guest draws them about 100 ms in the past and
  interpolates.
- **Guest side.** In the NPC update loop, enemies owned by the host skip
  their AI on the guest and take their pose from the snapshot (same puppet
  rules as 2.3). Moving platforms move by host time, so the guest can ride
  them.
- **Host side.** The partner gets a proxy entity with a bound. In the NPC
  loop, each enemy's "player" is set to the nearer of the host's player and
  the proxy, then restored, so enemies chase whoever is closer. The update
  cull also counts the proxy's position, so enemies near the guest do not
  freeze.
- Not yet: the guest's attacks do nothing to shared enemies.

Done when: in BB02 and DE01, the same enemy is in the same place with the same
animation on both screens (logged positions within 0.25 units at the same host
frame), enemies chase the nearer player, and the guest can ride a moving
platform (shown in PT01, whose lava pillars slide by themselves: 5.9). Added
during M2: either game can stop for up to a minute (its window held, a hitch,
a load) without the session dropping, and both are back in step within about
a second after (5.11).

### M3: Combat, damage and death for both (about 2-4 weeks)

Section 6 has the details as built (with the host's pickups, planned for M4,
brought forward); the plan was:

- **Guest attacks.** The guest's attack paths send a hit claim (net ID,
  attack kind, the guest's position) instead of applying the hit. The guest
  plays the hit effect at once. The host checks the claim (target exists and
  is alive, within reach of that attack plus a margin, attack allowed for that
  character, rate limit) and applies it with the player pointer temporarily
  set to the proxy, so knockback and credit are right. Enemy deaths come only
  from the host, so there are never duplicate or ghost enemies.
- **Damage to the guest.** Enemy hits on the proxy are sent to the guest as a
  damage event, and the guest's game applies it to its own player with the
  game's own damage function. The guest's local contact damage from
  host-owned enemies is turned off, so a hit is never counted twice.
- **Death.** The guest's death never resets anything. The guest respawns in
  a bubble next to the host after a few seconds. The host's death behaves as
  in single-player (lives, level reset), and the guest is moved to the host's
  respawn point afterwards. Lives belong to the host.
- Later (M5): the host keeps a short history of enemy positions and checks
  the guest's hits as of the guest's ping.

Done when: the guest can defeat an enemy and the host sees it die once; an
enemy hit on the guest lowers the guest's health once; guest death and
respawn work without a reset on either side.
Done (6.7): all three, also through stalls of either game, a held window,
a lossy link and a 32-bit guest.

### M4: Level changes, cutscenes and progress (about 3-4 weeks)

Section 7 has the details as built (with characters, costumes and the
partner's own model added, and triggers left for later); the plan was:

- **Level changes are host-driven.** The host's portal sends the scene,
  marker and the level's file hash. The guest loads it and says when it is
  ready; the host waits up to 10 seconds before resuming, showing a loading
  message.
- **Cutscenes.** Cutscenes started on the host play on both games; the host
  skips for both. The guest's player is frozen and the puppet hidden while one
  plays.
- **Pickups and triggers.** The guest sends "pickup ID" and "trigger ID
  enter / exit / action"; the host checks them (exists, not already taken,
  guest is within reach, rate limit) and fires them with the proxy as the
  sender. SpongeBob-only and Patrick-only triggers use the character of the
  player who entered.
- **Progress.** The host's save is the only one written. At level entry the
  host sends the level's state (collected items, opened doors, task states)
  as a list of IDs, and changes as reliable events; resending is harmless, so
  a reconnect is just a resync. The guest's game does not autosave in co-op
  and its own save is not changed.
- **Special levels.** A compatibility table marks each level as shared or
  spectate. Bosses, slide levels, driving levels and Spongeball start as
  spectate: the guest's player is hidden and frozen and the guest's camera
  follows the host.

Done when: the two players can go from BB02 into another level together and
back, watch a cutscene together, and the host's save has the items either
player collected.
Done (7.8): from BB01 into DE01 and on to DE02 together, both starting each
level at once; DE01's fly-through and a cutscene on both, skipped by the host
only; the pickups count on the host (6.5) and only the host's game saves.
Triggers and tasks stay each game's own (7.9).

### M5: Polish

(Built as section 8 describes: the join flow and its guides, joining again
after a drop, the connection on screen, settings kept, 32/64-bit together,
the cost per frame. The rest of this list stays a plan.)

- Reconnect within 60 seconds without losing the session; full resync.
- HUD: partner health, an arrow towards an off-screen partner, a
  "teleport to partner" button, ping graph. Quick emotes only; no free-text
  chat (it would be a new string surface).
- Hit rewind for the guest's attacks; interpolation tuning.
- An optional "Ask my router to open the port" button on Windows (UPnP via
  the NATUPnP COM API that ships with Windows; explicit button, off by
  default, mapping removed when hosting stops).
- Android: touch-friendly Co-op tab, close the socket when the app is
  suspended, check the INTERNET permission in our manifest.
- Switch: libnx BSD sockets and its random number source behind the same
  `iNetSock` / random interfaces.
- One-character levels: done in M4 instead (both play that level's
  character, 7.5).
- A costume put on in the middle of a level (7.4); triggers and tasks shared
  (7.9).

---

## 4. M1 in detail

### 4.1 Scope

In:

- The network core: `iNetSock` (Winsock2 and POSIX), bounded wire reader and
  writer, SHA-256 / HMAC-SHA256 / PBKDF2 / HKDF / constant-time compare /
  OS random, the handshake, sealed data packets with replay protection, rate
  limits, lockouts, timeouts.
- The co-op service: I/O thread, mailboxes, build ID and asset hash, status
  for the UI.
- The puppet: sending the local player's state 30 times a second, drawing the
  partner with the idle character model, interpolation, name tag.
- The guest playing the other character.
- The Co-op tab, the config section, the command-line options, the test
  environment variables.
- `tssm_nettest` (unit, loopback, hostile and fuzz-loop tests) and
  `tools/coop_test.py` (two copies on one PC).

Out (later milestones): any shared enemy, object, pickup, damage, death,
level change or cutscene; player-to-player collision; one-character levels
(the partner shows as a name tag only); UPnP; reconnect; Android and Switch
testing (the code must compile for Android, as the prototype does).

### 4.2 Game behaviour in M1

- **Co-op off:** the hooks return on their first line. No socket, no thread,
  no allocation.
- **Hosting / joining** can start at any time. The puppet appears when both
  games are in gameplay in the same scene.
- **Characters.** (M4 changed this: 7.4.) The host never switches automatically. The guest, when
  connected, in the same scene as the host, in a level that has both
  characters loaded, and not in a special mode, switches its own player to the
  other character by sending its player the game's own
  `eEventPlrSwitchCharacter`. This also covers the host using a bus stop: the
  guest follows. While both players are the same character, the puppet is
  hidden (the idle model would be the wrong body).
- **One-character levels** (bosses, slides, driving): no idle model exists,
  so the partner is shown only as a name tag at their position.
- **Hidden partner.** The puppet is not drawn when the partner reports
  "not visible" or a special mode (bungee, cruise bubble, out of bounds,
  slide, car, Spongeball, boulder), when either game is in a cutscene, or when
  no state has arrived for 3 seconds.
- **Pause.** Each game pauses on its own. A paused partner stands still.
- **Saves.** M1 does not touch saving; each player keeps playing their own
  save.
- **Interpolation.** The partner is drawn 100 ms in the past, interpolating
  between the two surrounding states (position, yaw, and animation time when
  the state is the same). After the newest state it extrapolates with the
  velocity for at most 100 ms, then holds. A jump of more than 10 units
  between two states snaps instead of sliding.
- **Disconnect.** After 10 seconds without packets, or a DISCONNECT, the
  puppet is removed and a short notice says the partner left.

### 4.3 Files

New (all PC-only):

| File | What it holds |
|---|---|
| `src/SB/Core/pc/iNetSock.h`, `iNetSockCommon.cpp`, `iNetSockWin32.cpp`, `iNetSockPosix.cpp` | UDP socket interface: init, open (dual-stack any-address or loopback), wait, receive (drops anything over 1,200 bytes or truncated), send, close, numeric-only address parse/format. Windows: `SIO_UDP_CONNRESET` off. |
| `src/SB/Core/pc/iNetWire.h` | Bounded little-endian Reader/Writer with sticky failure. |
| `src/SB/Core/pc/iNetCrypto.h`, `iNetCrypto.cpp` | SHA-256, HMAC-SHA256, PBKDF2, HKDF, constant-time compare, OS random (BCryptGenRandom / getrandom). |
| `src/SB/Core/pc/iNetProto.h`, `iNetProto.cpp` | Handshake packets and M1 payload messages: encode, strict parse, validate. |
| `src/SB/Core/pc/iNetSession.h`, `iNetSession.cpp` | Host and Client state machines: cookies, proofs, session keys, seal/open, replay window, reliable layer (kept for M2+, not accepted on the wire in M1), rate limits, lockouts, timeouts. |
| `src/SB/Core/pc/iCoop.h`, `iCoop.cpp`, `iCoopInternal.h` | The co-op service: settings (config, env, command line), I/O thread, mailboxes, build ID, status for the UI, `iCoopInit` / `iCoopShutdown` / `iCoopFrame` / `iCoopRenderPartner`. `iCoopInternal.h` is the seam between the platform half and the game-side half. |
| `src/SB/Core/pc/iCoopAssets.cpp` | The asset hash and its cache. |
| `src/SB/Core/pc/iCoopPuppet.cpp` | Reading the local player into PLAYER_STATE; driving, evaluating and drawing the partner model; the guest's character rule; the name-tag position. |
| `src/SB/Core/pc/gui/iGuiCoop.cpp` | The Co-op tab and the always-on co-op HUD layer (name tag, connect/disconnect notices). |
| `src/SB/Core/pc/tests/nettest.cpp` | `tssm_nettest`: crypto known-answer tests, wire tests, loopback sessions with simulated loss, hostile scenarios, a fixed-seed mutation fuzz loop. |
| `src/SB/Core/pc/tests/netfuzzcore.h`, `netfuzzcore.cpp` | The fuzz targets and their invariants, shared by `tssm_nettest`'s loop and the libFuzzer target. |
| `src/SB/Core/pc/tests/netfuzz.cpp` | Optional libFuzzer target (`TSSM_NETFUZZ=ON`; not part of regress). |
| `tools/coop_test.py` | Two copies on one PC through 127.0.0.1 (4.7). |
| `tools/coop_files_test.py` | Quitting while the game files are checked (2.5): no file changes. |
| `docs/MULTIPLAYER.md` | This document. |

Changed:

| File | Change |
|---|---|
| `src/SB/Game/zGame.cpp` | One `PLATFORM_PC` block after the player update in the game loop: `iCoopFrame(sTimeElapsed, isPaused);` (runs paused or not). |
| `src/SB/Game/zScene.cpp` | One `PLATFORM_PC` block right after the player render in `zSceneRender`, inside the model-bucket pass and with the player's light kit still on: `iCoopRenderPartner();` |
| `src/SB/Core/pc/gui/iGui.cpp`, `iGuiInternal.h` | A "Co-op" tab (`TAB_COOP`, between Mods and About). A HUD layer drawn every frame even when the overlay is closed, with ImGui's foreground draw list; it never takes input. |
| `src/SB/Core/pc/iConfigTable.cpp` | A `[coop]` section (4.6). |
| `src/SB/Core/pc/iSystem.cpp` | Call `iCoopInit` once the config is read and the asset and save folders are settled (it parses `--host`, `--join`, `--coop-name` through `iHostCommandLine`), and `iCoopShutdown` in `iSystemExit` (also registered with `atexit`, so `TSSM_EXIT_AFTER` and a quit say goodbye to the partner). |
| `CMakeLists.txt` | Add the sources; link `ws2_32` and `bcrypt` on Windows; add `tssm_nettest`. |
| `tools/regress.py` | Run `tssm_nettest` with the other unit tests. |
| `src/SB/Core/pc/README.md`, `PORTING.md`, `docs/GUI.md` | List the new files, the environment variables and the tab. |

### 4.4 Network messages in M1

All multi-byte fields are little-endian. Nothing is sent as a struct.

**Before the session (handshake).** Every packet starts with magic `TSCP`
(4 bytes), protocol version (u16) and type (u8). The version and HELLO's
nonce are at fixed offsets in every version, so any version can answer
"update your game".

| Packet | Direction | Body |
|---|---|---|
| HELLO (1) | guest to host | client_nonce[16], build_id[16], asset_hash[32], zero padding to exactly 1,200 bytes. Any other size gets no answer. |
| CHALLENGE (2) | host to guest | client_nonce echo, cookie[32], cookie_time u32, salt[16], iterations u32, host_nonce[16]. The host stores nothing: the cookie is HMAC(host secret, address, port, 10-second bucket, client_nonce). |
| AUTH (3) | guest to host | both nonces, cookie, cookie_time, build_id, asset_hash, name (u8 length + 1-16 chars of `A-Z a-z 0-9 space _ . -`), proof[32]. |
| WELCOME (4) | host to guest | session_id u32 (random), slot u8 (1), host name, host proof[32]. |
| REJECT (5) | host to guest | client_nonce echo, reason u8: VERSION, BUILD, ASSETS, FULL, PASSWORD, BLOCKED, BUSY. |

Password proof:

- K = PBKDF2-HMAC-SHA256(password, salt, iterations); 100,000 iterations by
  default. The guest refuses iteration counts outside 10,000-1,000,000, and
  derives K at most once per join attempt: a later CHALLENGE with another
  salt or count is ignored, so a fake host cannot keep it busy in PBKDF2.
- th = SHA-256("TSSM-coop/1" || build_id || asset_hash || client_nonce ||
  host_nonce || salt || iterations || name).
- Guest proof = HMAC(K, "client" || th). Host proof = HMAC(K, "host" || th ||
  session_id || slot). The guest checks the host's proof, so a fake host
  cannot pretend to be the real one. The password never crosses the wire.
- Session keys: HKDF(salt = client_nonce || host_nonce, key = K) with labels
  "tssm-coop c2h" and "tssm-coop h2c".

**In the session.** Every packet is
`[0x80][session u32][seq u32][ack u32][ack_bits u32][payload][tag 16]`, where
the tag is HMAC-SHA256 of everything before it with the sender's direction
key, cut to 16 bytes. The receiver checks, in order: the header, the session
ID, the sender's address, a quick replay pre-check, the tag (constant time),
the 64-packet replay window, the rate limit, and only then parses the payload.

The payload is a list of messages `[type u8][len u16][body]`, types in
ascending order, each at most once, no trailing bytes. M1 accepts only these
types; any other type (including those reserved for later milestones) is a
protocol violation:

| Type | Direction | Body |
|---|---|---|
| PLAYER_STATE (2) | both, 30 per second | 42 bytes, below |
| PING (7) | both, 1 per second | id u32 |
| PONG (8) | both | id u32 (echo) |
| DISCONNECT (9) | both | reason u8: 1 quit, 2 kicked, 3 timeout, 4 protocol error |

PLAYER_STATE (42 bytes in M1-M3; 43 from M4; 53 from protocol 19):

| Offset | Field | Type | Rule (otherwise the message is rejected) |
|---|---|---|---|
| 0 | slot | u8 | 0 = host, 1 = guest; must equal the sender's slot |
| 1 | frame | u32 | sender's frame counter; not newer than the last accepted one (serial-number compare) means "drop, newest wins" |
| 5 | scene | u32 | scene ID; each of the 4 bytes in `A-Z 0-9` |
| 9 | character | u8 | 0 SpongeBob, 1 Patrick |
| 10 | flags | u8 | bit 0 visible, bit 1 special mode, bit 2 paused, bit 3 in cutscene, bit 4 dead or respawning; bit 5 at the title (protocol 9, alone, scene 0); bit 6 the host's talk the guest sees runs (protocol 20, `PS_TALK`, from the host only; 29); bit 7 zero |
| 11 | position | f32 x 3 | finite, each within +-100,000 |
| 23 | yaw | u16 | 65,536 = full turn |
| 25 | velocity | i16 x 3 | hundredths of a unit per second |
| 31 | anim state | u32 | an `xAnimState::ID`; looked up in the receiver's table for that character; not found: keep the last pose (logged once) |
| 35 | anim time | f32 | finite, 0 to 600 |
| 39 | health | u8 | at most 32 |
| 40 | parts | u16 | bit i: the i-th model in the character's model chain is visible (so held items and accessories match) |
| 42 | model | u8 | M4: which of the game's 27 player models the player is drawn with (the game's own order), or 255 unknown; anything else rejected (7.5) |
| 43 | rot | i16 x 4 | protocol 19: the model's orientation, a quaternion (x, y, z, w) scaled to 32,767 as a snapshot's `SE_ROT`; no part -32,768; all zero: none (drawn upright, turned by `yaw`) (23) |
| 51 | lean | u8 x 2 | protocol 19: the root animation's two blend weights (`xAnimSingle::BilinearLerp`) in 64ths, 0 to 3.98; any value (23) |

Bandwidth: about 76 bytes per packet plus 28 bytes of UDP/IP headers, 30
times a second: about 3 KB/s each way.

Session timers: keepalive (PING) every second; partner hidden after 3 seconds
of silence; session closed after 10 seconds; the guest resends HELLO/AUTH
every 250 ms and gives up after 10 seconds. The keepalives come from the I/O
thread, so a game whose own thread stops (a held window, a load) keeps its
session; M2 adds `STALL` and a one-minute limit for that (5.11).

### 4.5 The Co-op tab and the HUD layer

The tab (overlay, F1 or the pad combo):

- **Mode:** Off / Host / Join.
- **Your name:** 1-16 characters (letters, digits, space, `_ . -`).
- **Host:**
  - Port (default 2171).
  - Password: by default a generated join code of 12 characters shown as
    `K7QX-M2PD-9TRW`, with "New code" and "Copy" buttons; or a password the
    host types, with a warning when it is short. (**Host on this network**
    makes a shorter one of 8, `K7QX-M2PD`: 14.3.)
  - **Start hosting** / **Stop**.
  - While hosting: "Listening on UDP port 2171", this PC's local
    addresses ("forward UDP 2171 on your router to 192.168.1.23"), and a
    reminder that the guest needs the public address, which the router's
    status page shows. The game does not contact any service to find it.
  - "Wrong password attempts: N", **Kick** (ends the session and blocks that
    address until hosting stops).
- **Join:** address (`IP` or `IP:port`; numbers only, IPv4 or IPv6, no host
  names), password, **Join** / **Leave**.
- **Status:** Off / Waiting for a player / Connecting / Checking password /
  Connected / Refused: (reason in plain words) / No answer from the host.
- **Partner:** name, ping in ms (green under 100, yellow under 250, red
  above), character, level name (`zSceneGetLevelName`), "in your level" or
  "in another level".
- "Show partner name tag" checkbox.
- A note: "Co-op sends game state only. Each player uses their own game
  files. Traffic is protected against tampering but not encrypted."

Passwords and join codes ignore spaces and dashes and are not case-sensitive
(both sides normalise them the same way before the proof), so a code read out
over the phone works however it is typed. The ping shown is the round trip of
the once-a-second PING; only the echo of the newest PING counts.

The HUD layer, drawn when the overlay is closed and co-op is on:

- the partner's name above their head (projected with the game camera), or at
  the screen edge when off-screen;
- a short notice when the partner joins, leaves or the connection is bad.

The name is the only network string. It is drawn with
`ImGui::TextUnformatted` / `AddText` only, never used as a format string, a
path or a log format.

### 4.6 Config, environment and command line

`config.ini`, section `[coop]` (in `iConfigTable.cpp`):

| Key | Kind | Default | Meaning |
|---|---|---|---|
| `mode` | off / host / join | off | Start hosting or joining when the game starts. |
| `port` | int 1024-65535 | 2171 | UDP port to host on, and the default port when joining. |
| `address` | string | (empty) | Address to join (numeric). |
| `name` | string | (empty: "Player") | Your name. |
| `bind` | any / loopback | any | Host on every network, or only on this PC (tests). |
| `nametag` | bool | on | Show the partner's name tag. |
| `follow` | bool | on | When joining, go to the host's level by yourself (M2, 5.6). |
| `reconnect` | bool | on | When joining, join again by yourself for a minute after the connection drops (M5, 8.3). |
| `quality` | bool | on | The connection-quality dot and ping on the HUD (M5, 8.4). |
| `lan_visible` | bool | on | When hosting from the start (`mode = host`, `--host`), answer the questions of devices on the same home network (14.2). The tab's two host buttons set it for their hosting (14.3). |
| `show_code` | bool | on | While a host visible on the home network waits for a player, its join code at the bottom right of the picture (14.3). |

The password is **not** stored in `config.ini`. It is typed in the Co-op tab
for that session. When `mode` is `host`, the game generates a join code and
shows it in the tab; when `mode` is `join` and no password is set, the overlay
opens on the Co-op tab to ask.

Environment variables (they override the config; mainly for tests):

| Variable | Meaning |
|---|---|
| `TSSM_COOP` | off / host / join |
| `TSSM_COOP_PORT` | port |
| `TSSM_COOP_ADDR` | address to join |
| `TSSM_COOP_NAME` | name |
| `TSSM_COOP_PASSWORD` | password (tests and scripts) |
| `TSSM_COOP_BIND` | any / loopback |
| `TSSM_COOP_LOG` | log the local and partner state every N frames; with M2 also the shared world (5.9) and the traffic every 5 s |
| `TSSM_COOP_FOLLOW` | 0 / 1: `[coop] follow` |
| `TSSM_COOP_RECONNECT` | 0 / 1: `[coop] reconnect` (M5) |
| `TSSM_COOP_SYNC_CAPTURE` | `every_ms:count`: tests; capture a frame at the same moments of the host's clock on both copies (5.9) |
| `TSSM_COOP_NETSIM` | `delay_ms,jitter_ms,loss_pct`: simulate a bad connection (loopback only; ignored otherwise) |
| `TSSM_COOP_LAN_PORT`, `TSSM_COOP_LAN_TARGET` | tests: the home network's discovery on 127.0.0.1 only (14.2) |
| `TSSM_TEST_COOP_CODE` | tests: the 8 or 12 symbols every new join code is (`iCoopNewJoinCode`, whichever length it was asked for), so a test can type what "Host on this network" shows (14.3); only in the loopback test mode (`TSSM_COOP_LAN_PORT`); the log says once that a test code is in use, never the code |

Command line:

- `tssm --host` or `tssm --host=2171`
- `tssm --join=203.0.113.7:2171`
- `--coop-name=NAME`

There is no password option on the command line, because other programs on
the PC can read command lines.

### 4.7 Test plan

Rules for runs: a run that starts the game takes the GPU lock first; two
copies for a co-op test count as one locked run. Each copy gets its own copy
of a save folder (`TSSM_SAVE_DIR`), its own `TSSM_LOG` and `TSSM_CONFIG`.
Tests never use the players' own saves or play builds.

1. **Unit test, no GPU** (`tssm_nettest`, also run by `tools/regress.py`):
   - Crypto known-answer tests: SHA-256 (FIPS 180-4), HMAC-SHA256 (RFC 4231),
     PBKDF2-HMAC-SHA256, HKDF (RFC 5869).
   - Wire: numeric-only address parser, name rules, exact HELLO size, non-zero
     padding refused, every PLAYER_STATE rule above (NaN, out-of-range,
     reserved bits, wrong slot, bad scene byte, unknown character), unknown
     and later-milestone message types refused.
   - Real UDP on 127.0.0.1 with 10% loss each way: handshake completes,
     PLAYER_STATE flows both ways, newest wins.
   - Hostile cases: wrong password refused and then blocked while the right
     password still works; third player gets FULL; wrong build, files or
     version get the right refusal; forged cookie, oversized HELLO, replayed,
     tampered and wrong-address packets get silence or are dropped; HELLO
     floods from one and from many addresses stay within the caps; no reply
     before the session is larger than its request; a flood from one address
     does not starve other joiners; a fake host asking for too many
     iterations, or for a second key derivation in one join, or without a
     valid proof is ignored; a silent guest times out and the slot is reused.
   - A fixed-seed mutation fuzz loop over every parser and over live host and
     client sessions, checking that accepted input re-encodes byte for byte.
   - Once per milestone, by hand: the same test built with ASan + UBSan, and
     the libFuzzer target for a few minutes.

2. **Single-player unchanged:** `tools/regress.py` passes on both widths with
   co-op off, the run's logs contain no `coop:` lines, and the GameCube
   `main.dol` sha1 is `f772db7f38b9b55e27169822ed17184fa2dc2574`.

3. **Two copies on one PC** (`tools/coop_test.py`, one locked run):
   - Both copies boot straight into BB02 with the same boot mod regress uses
     (`TSSM_MOD`: `BOOT=BB02`, `ShowMenuOnBoot=0`), with `TSSM_COOP_BIND=loopback`
     and a fixed test port.
   - Host: `TSSM_COOP=host`. Guest: `TSSM_COOP=join`,
     `TSSM_COOP_ADDR=127.0.0.1:<port>`. Both: `TSSM_COOP_PASSWORD` set to a
     value the script generates for that run, `TSSM_COOP_LOG=10`.
   - Scripted input (`TSSM_INPUT`, which replaces the controllers, so the
     copy behind the other still moves): the host stands still, then walks
     and jumps; the guest walks a circle and jumps.
   - `TSSM_CAPTURE_FRAMES` at fixed frames on both, and `TSSM_EXIT_AFTER`.
   - Automatic checks from the logs:
     - both report "connected" within 5 seconds of gameplay;
     - the guest switched to Patrick;
     - for every partner sample a copy logged, the other copy's own logged
       state for that frame number is within 0.05 units, with the same
       animation state ID (what each shows is what the other did);
     - no "unknown animation state" line, no protocol violation, no timeout;
     - both exited by themselves at the exit frame.
   - Frames: on the host's frames Patrick stands where the guest walked, and on
     the guest's frames SpongeBob stands where the host walked, each with a name
     tag. The first good set is reviewed by eye and stored as reference frames;
     later runs compare with the same perceptual check regress uses.
   - Variants of the same run:
     - `TSSM_COOP_NETSIM=80,20,5`: the puppet never jumps more than the
       snap distance except after a gap, and partner samples are never older
       than 300 ms;
     - wrong password on the guest: both logs show the refusal, and no puppet
       appears.

4. **By the players (no automation):** two PCs on the same home network
   (join by the LAN address), then over the internet through the forwarded
   port.

### 4.8 What M1 delivered

- `tssm_nettest`: 126 checks, about 4 s, run by `tools/regress.py`.
- `tools/coop_test.py`: the normal run, `--variant netsim` (80 ms, 20 ms
  jitter, 5% loss: about 190 ms ping in the Co-op tab) and
  `--variant wrong-password` pass. In the normal run each copy logs about 85
  partner states and every one is exactly the state the other copy logged as
  sent; the host draws the guest as Patrick and the guest draws the host as
  SpongeBob, each with the other's own idle model.
- The frame captures (`TSSM_CAPTURE_FRAMES`) are the game's render target,
  taken before the overlay is drawn, so the HUD layer's name tag is not in
  them. `tools/coop_test.py` also writes the window with the HUD layer
  (`TSSM_GUI_HUD_CAPTURE`, `hud.png`: the partner's name above their head, or
  at the picture's edge when they are behind the camera) and the Co-op tab
  (`TSSM_GUI_CAPTURE`, `coop_tab.png`); `TSSM_COOP_LOG` also logs the tag's
  place ("tag frame N at x y").
- Not in M1, as planned: shared enemies, objects, pickups, damage, death,
  level changes and cutscenes; player-to-player collision; reconnect; UPnP;
  testing on Android and Switch (the network code compiles for Android with
  the NDK; the port's Android manifest still needs the INTERNET permission,
  an M5 item).

---

## 5. M2 in detail

### 5.1 Scope

In:

- Enemies, moving platforms (with pendulums) and destructible objects are the
  host's whenever both players are in the same level. The host sends their
  state; the guest's copies stop simulating and show it, death effects
  included.
- Enemies chase the nearer player: on the host, an enemy whose nearer player is
  the guest updates with the host's player entity standing in at the guest's
  place.
- The host keeps enemies near the guest awake (the update cull).
- The guest follows the host's level.
- The guest does not autosave while joined.
- `SNAPSHOT` and `SNAP_ACK` on the wire (protocol version 2), with parsers,
  tests and fuzz targets.
- Stall tolerance (5.11; protocol version 3: `STALL` and the disconnect
  reason 5): either game's thread may stop for a while (its window held or
  dragged, minimised, a hitch, a load) and both come back in step within a
  second, with the session up.

Out (M3 and later): the guest's attacks and grabs reaching host-owned enemies,
enemy attacks reaching the guest, projectiles, hazards (fire, electric and
other damaging volumes, which are triggers), pickups, buttons and triggers,
platforms that the local player's weight or hits set off (falling, breakaway,
paddles: 5.2), cutscenes started by the host, bosses and other one-character
levels (5.10 lists what this means in play). The first M2 goal also named
hazards, pickups and interactive objects as the host's; they are left to M3
and M4 because each one changes what the guest's game does (a hit, an item, a
door), which needs the guest's actions to reach the host first.

### 5.2 Shared things and their net IDs

When a level is set up, each game makes the same table of shared things from
the level's own entities:

| Kind | Entities | What is shared |
|---|---|---|
| Enemy | the scene's NPCs of the enemy types (Tikis, critters, turrets, the robots: `NME_TYPE_TIKI` to `NME_TYPE_TIKI_STONE` and `NME_TYPE_CRITTER` to `NME_TYPE_BUCKOTRON_V7`) | position, rotation, animation state and time, shown / enabled, death effects |
| Mover | platforms, except the ones whose motion comes from the local player standing on or hitting them (teeter-totters, conveyor belts, springboards, falling and breakaway platforms, paddles), and pendulums | position, rotation, animation, shown / enabled, broken |
| Breakable | static objects with a destructible attached (crates, barrels) | broken |

Bosses, the hint-giving NPCs (Mindy and the SpongeBob / Patrick NPCs) and
everything else stay each game's own. A platform left to each game moves on
each screen by that player's own weight or hits (a falling platform falls under
the guest on the guest's screen only). In the test levels: BB02 shares 130
things (79 enemies, 49 movers, 2 breakables), DE01 245, TT01 538, PT01 288.

The table is sorted by the entity's asset ID (then kind), and the net ID is
the index in it. Its hash (FNV-1a over the kinds and IDs) and its length are
in every snapshot; a guest whose table differs ignores the snapshot and logs
it once. A net ID is only ever an index checked against the table's length,
never a pointer.

### 5.3 Snapshots

The host sends one `SNAPSHOT` with each of its `PLAYER_STATE`s (30 a second)
while the guest is in the host's level, in the same datagram. The guest
answers with `SNAP_ACK` (the newest snapshot it applied) in its own next
`PLAYER_STATE` datagram.

`SNAPSHOT` (type 3, host to guest only):

| Field | Type | Rule |
|---|---|---|
| scene | u32 | as in `PLAYER_STATE` |
| table | u32 | the table's hash |
| count of things | u16 | 1-1,024: the table's length |
| seq | u32 | not 0; it runs on through a session, level changes included |
| base | u32 | 0 (no base), or a seq before this one by at most 64 |
| host time | u32 | the host's clock in ms |
| flags | u8 | bit 0: complete (nothing that changed was left out); bits 1-7 zero |
| entries | u8 | 0-96 |
| entry | ... | ascending net IDs, each below the count of things |

Each entry is `id u16`, `mask u8` (not 0; bits 5-7 zero), then the fields the
mask names, in this order:

| Bit | Field | Rule |
|---|---|---|
| 0 | position f32 x 3 | finite, within +-100,000 |
| 1 | rotation i16 x 4 | a quaternion scaled to 32,767; no component -32,768; not all zero |
| 2 | animation u32 + time f32 | an `xAnimState::ID` (looked up, unknown ignored); time 0-600 |
| 3 | flags u8 | bit 0 shown, bit 1 enabled, bit 2 broken, bit 3 still (the animation is not running), bits 4-5 the death effects played (modulo 4); bits 6-7 zero |
| 4 | fade u8 | the model's alpha, 0-255 (on the wire, not sent yet: a model's alpha is mostly the camera's distance fade, each game's own) |

`SNAP_ACK` (type 6, guest to host only): `seq u32`, not 0.

`STALL` (type 10, either side; 5.11): `ms u16`, 1-65,535 (saturated): how long
the sender's game thread has run no frame. Sent by the sender's I/O thread
only. DISCONNECT gains reason 5, `STALLED`: the sender's game ran no frame for
a minute.

The rotation is the model matrix's rows with their lengths (the scale) taken
out; the receiver puts its own copy's scale back, and flips the first row for
a mirrored model as its own copy is.

**Deltas.** Both sides keep the last 32 snapshots as "what the guest
believes" about every thing. The host makes each snapshot against the newest
one the guest acknowledged (`base`), and puts in only what differs from it,
field by field. A thing the guest has never had in full (after joining, or
after a level change) is sent with all its fields. A thing sent since the base
and not yet acknowledged is sent again when it is anywhere else than that
sent value, even when it is back where the base had it, so the guest never
keeps showing a newer value that is no longer true. A guest that does not
have the base drops the snapshot and keeps acknowledging its newest; the host
then falls back to an older base or to none.

**Animation times.** An animation's time runs on by its state's own speed,
looping or stopping as the state does (`xAnimState` flags), on both sides
alike, so the time goes out only with a new state or when the guest's running
time would be off by more than 0.05 s (3 frames). A thing whose animation is
not running on the host (not updated because it is far, or stopped) carries the
"still" flag, so the guest holds it too.

**Room and rate.** A snapshot gets the room left in the datagram after the
`PLAYER_STATE` and a `PING` / `PONG` (1,100 bytes, 96 entries at most). Things
go in nearest to either player first, the ones that have waited longer moving
up; a thing more than 70 units from both players (the game's own update
distance) goes out every second snapshot, more than 140 units every fourth
(the guest draws it between what arrives), and what the guest has never had
and breaks go at once. The guest
moves only the things a snapshot carried.

**Bandwidth** (measured, `tools/coop_test.py`, the host's datagrams without
UDP/IP headers): the first snapshots carry the whole table in a few dozen
packets; after that the host sends 8-12 KB/s on average in BB02, DE01 and TT01
(538 things), 17 KB/s at most, a little more with packet loss (deltas against
older bases); PT01, whose many platforms all move at once, 18 KB/s on average
and 27 KB/s at most. The guest sends 2.5 KB/s. The ceiling is 1,200-byte
datagrams 30 times a second (36 KB/s).

### 5.4 The host

- **The stand-in.** Each frame, for each enemy about to update, the host picks
  its target: the nearer of its own player and the guest (by the guest's
  newest state). An enemy keeps the player it has unless the other one is at
  least 20% and 2 units nearer, so a fight is not dropped for a step.
  When the target is the guest, the host moves its own player entity (model
  matrix with its bones, frame, bound) to the guest's place for that one
  update, and puts it back exactly afterwards; the player's health, damage
  timer and movement prediction are the guest's for that update too. Damage
  and events that reach the host's player during a stand-in are dropped (M3
  turns them into hits on the guest). The guest is a target only while it is
  in the host's level, fresh (a state in the last 0.5 s), alive, visible and
  not in a special mode, a cutscene or the pause menu.
- **Culling.** An entity within its update distance of the guest stays awake,
  as it would near the host's camera.
- **Checking the guest.** The guest's positions are used only for targeting,
  culling and choosing what to send first, and only after a speed check: a move
  faster than 60 units a second (a running player does about 10) is a
  teleport, and at most one teleport in 2 seconds is believed; otherwise the
  host ignores the guest's position (no targeting, no culling near it) for 2
  seconds.
- **Death effects.** `zNMECommon::DeathFXKick` counts each enemy's death
  effects; the count goes out in the enemy's flags.

### 5.5 The guest

- While the host is in the same level and its snapshots match this level's
  table, every enemy and mover in the table skips its own update (its AI, its
  motion, its post-update) and becomes a puppet: position and rotation come
  from the snapshots, drawn 100 ms in the past between the two snapshots
  around that moment by the host's clock (the clock's offset is the smallest
  delay seen over the last 64 snapshots; positions in a line, rotations along
  the short arc, no slide across a jump of more than 10 units, or of more
  than a unit at over 35 units a second, such as a defeated enemy put back at
  its spawn point or every enemy put back by the host's level reset after its
  defeat (2 units in 49 ms); the fastest shared things measured over every
  M5 run move at 28 (BB02's platforms); nor across a
  death, a break, or a thing shown or hidden between the two snapshots, since
  a defeated enemy can be put back less than 2 units away, slowly enough to
  pass for a step). A snapshot
  that leaves a thing out says it had not changed: within 60 units of a
  player (where a thing goes out in every snapshot it changes in) the thing is
  held at its last place until the moment of the snapshot before the one it
  moves in, so it does not slide from its previous sample (which can be a
  second old, such as an enemy's wind-up animation before a lunge) and get
  ahead of the host; farther off, where things go out only every second or
  fourth snapshot, after 400 ms without one. Its animation
  state is set and its time written as for the partner (2.3), and the bound,
  the collision models and the collision grid follow (`xEntEndUpdate`). A
  platform's frame keeps its last place too, so the guest's player rides it
  with the game's own code. While the guest's game is paused, its copies keep
  still, also in the frame a pause ends (the scene's update took the pause at
  its start and runs nothing else that frame).
- Things of each game's own that ride a shared thing (DE01's balloon boxes and
  their buttons, DE02's boulder dressing) move only by their carrier's
  movement, in the frames both update (`xEntMove`). Owner's test 2026-12-06:
  on the guest they drifted off their balloons, up to 9 units. So the frame
  is posed at its own scale (an unscaled pose carried a rotation-attached
  child by the change of scale too: a third of its offset; the row lengths,
  frame's and model's, are those of its first pose, kept: measured again from
  each pose they crept by up to a few percent on a thing held still for long,
  `tssm_poserowstest`), the guest marks
  every shared thing that carries one and keeps it updated whatever the
  camera's distance (base flag 0x80 while it poses the host's things, and so
  its update group with it), and holds such a carrier still while its group
  is culled (the first frames, before the flag takes). With `TSSM_COOP_LOG`
  each game logs where every such child sits on its carrier (`carried`, and
  whether its group is culled); `tools/coop_test.py` compares them, the
  host's awake ones only (DE01 normal, DE02 follow, every variant that logs).
- The guest shows the host's world only once it has a state from the host for
  every thing in the table (the first snapshots carry all of it in a few
  packets: 0.1-0.7 s, 538 things included), or 2 seconds after the first
  snapshot whatever is missing; until then every copy is the guest's own, so
  none is drawn at its own place among the host's and then jumps. A thing still
  without a state then keeps still (logged).
- Shown and enabled are copied. When the host's enemy plays its death effect
  (shrapnel, sound, bubbles), the guest's copy plays its own at the moment it
  is drawn. When the host breaks a destructible, the guest's copy gets the
  game's own destroy event (its break effect plays once), also again after the
  guest's own level reset; when the host's one comes back (a respawn or a
  level reset), the guest's copy is reset too. Since protocol 7 the guest's
  hits on a destructible are claims too (13.2): it breaks by the host's word,
  on both screens.
  A death effect, break or respawn plays at most once in 2 seconds per thing,
  whatever a host's snapshots flip.
- Damage the guest's own player deals to a host-owned enemy does nothing
  (`zNMECommon::Damage`, `zNMETiki::Damage` return), and the guest's Patrick
  does not pick one up (`SetCarryState` refuses the attempt), so the guest's
  copy never dies, drops anything or leaves its place on its own.
- When the host is in another level, or the session ends, the guest's world
  runs as single-player again from where it stands.

### 5.6 Following the host's level

- The guest's game loads the host's level when the host has been in another
  story level for 1.5 seconds (the scene must be a level of the game's own
  world table, `zDispatcher_FindWorldTask`), once the guest is in plain play
  (not in a cutscene, paused, dead or already changing level). It goes through
  a PC-owned portal with the host's scene, as the game's own soak test does, so
  the guest's save (its unlocks) cannot send it somewhere else. "When joining,
  follow the host to their level" in the Co-op tab (`[coop] follow`, default
  on; `TSSM_COOP_FOLLOW`) turns this off and on; "Go to the host's level" does
  it once.
- Once there, after the guest's own opening of the level (its fly-through,
  which ends by putting the player at the level's start) and a second of plain
  play, the guest's player is put beside the host, facing the same way, with
  the camera behind it: a step (1.75 units) to the host's side, its other side,
  behind it or in front of it, the first with nothing in between and floor
  near the host's height; on the host's own spot when none has (the players do
  not collide).
- The scene ID comes from the network: it is checked (`A-Z 0-9`) by the parser
  and against the game's world table here; it is never a path.

### 5.7 Saving

The guest's game does not autosave while the session is up, nor afterwards in
a level it followed the host to, until it leaves that level (by a portal to
another level, to the title, or a game over; a lost chance keeps it in the
level). `zSaveLoadAutoSaveUpdate` returns and drops the pending autosave, and
`zSaveLoad_TriggerAutoSave` skips one asked for in the same frame as its
pickup. So the guest's checkpoints and token pickups in the host's levels do
not write the guest's save. (M4: saving by hand is refused too, 7.6.) Once the
guest leaves the followed level its own saves come back. The host saves as usual. `tools/coop_test.py --variant
follow` checks this with a save slot (`TSSM_TEST_AUTOSAVE`): the host's autosave
writes its save, the guest's is skipped during the session and again after the
host has left, and the guest's save folder stays empty.

### 5.8 Game hooks (all `PLATFORM_PC`, each a call that returns at once when co-op is off)

| File | Where | Call |
|---|---|---|
| `zNMECommon.cpp` | `zMODEnemy::Timestep`, per enemy | guest: `iCoopWorldGuestPose` (pose and skip); host: `iCoopStandInBegin` / `iCoopStandInEnd` around the update |
| `zNMECommon.cpp` | `zMODEnemy::PostTimestep`, per enemy | guest: `iCoopWorldGuestOwns` (skip) |
| `zNMECommon.cpp`, `zNMETypeTiki.cpp` | `Damage` | guest: `iCoopWorldNoDamage` (return) |
| `zNMECommon.cpp` | `DeathFXKick` | host: `iCoopWorldDeathFx` (count it) |
| `zNMETypeStandard.cpp`, `zNMETypeTiki.cpp` | `SetCarryState` | guest: refuse a pick-up attempt of a host-owned enemy |
| `zScene.cpp` | `zSceneUpdate`'s loop over entities | guest: `iCoopWorldGuestPose` for host-owned movers |
| `zScene.cpp` | `zSceneExit` | `iCoopWorldSceneExit` (the table goes) |
| `xUpdateCull.cpp` | `xUpdateCull_DistanceSquaredCB` | host: `iCoopCullNearPartner` |
| `zEntPlayer.cpp` | `zEntPlayer_Damage` (which the knockback variants call first), `zEntPlayerEventCB` | host: nothing during a stand-in |
| `zSaveLoad.cpp` | `zSaveLoadAutoSaveUpdate`, `zSaveLoad_TriggerAutoSave` | guest: `iCoopNoAutoSave` |

And one platform call (not game code): `iPadHostPoll` (`iPadHostSDL.cpp`,
`iPadHostNull.cpp`), which runs every frame in play, menus and movies, calls
`iCoopGameBeat`, the game thread's heartbeat for 5.11.

The game-side code is `iCoopWorld.cpp` (table, snapshots, stand-in, puppets,
level following); `iCoop.cpp` carries the snapshots and acknowledgements
between the threads and measures the traffic.

### 5.9 Tests

- `tssm_nettest` (189 checks): every `SNAPSHOT`, `SNAP_ACK` and `STALL` rule above (each
  header field out of range, reserved bits, unsorted or repeated IDs, an ID past
  the count, too many entries, a count past the end, trailing bytes, the wrong
  direction in the parser, the encoder and a live session), the round trip of
  every mask combination, the largest snapshot the builder makes beside a
  state, a ping and a pong, snapshots and acknowledgements over the lossy
  loopback session, `STALL` both ways over a live session, the `STALLED`
  goodbye both ways, a peer that reports a stall past 75 s given up on (both
  ways, and a state of its own in between restarting the count), and all three messages in the fuzz seeds and the sealed
  hostile-peer targets. Once for M2: the ASan + UBSan build passed, and the
  libFuzzer target ran 17 million inputs in 3 minutes with no finding.
- `tools/coop_test.py --scene BB02|DE01|TT01|PT01 [--variant netsim|wrong-password|follow|stay|stall-host|stall-guest|drag-host|drag-guest] [--stall S] [--guest-exe ...] [--all] [--stall-all] [--drag-all]`
  (`--all` runs the first five variants over the scenes, 11 runs, with a
  summary; `--stall-all` and `--drag-all` the stall and drag variants, 5.11):
  - after the level's opening each copy closes Mindy's talk and the level's
    task screen (B in `TSSM_INPUT`), then both are put in each other's view
    (`TSSM_TEST_PLACE`, `TSSM_TEST_PLACE_CAMERA=reset`): in DE01 the guest
    stands by a robot while the host is 60 units off, then the host comes
    over and defeats the robot (`TSSM_TEST_KILL`); in TT01 the guest stands by
    the spinning robots and the host a few steps off; in PT01 each is put on
    one of the two pillars that slide over the lava by themselves
    (`TSSM_TEST_PLACE_ON`), so the guest rides a platform the host owns;
  - both write a frame at the same moments of the host's clock
    (`TSSM_COOP_SYNC_CAPTURE`: `frames/sync_<host ms>.png` on both) and log
    where every enemy and mover near the players is in it; the guest only for
    frames posed from the host's world, and neither for a moment that went by
    while it was not shown (a level load);
  - the host stays 200 frames longer than the guest, so the guest's Co-op tab
    (`frames/coop_tab.png`) shows the session up, with the shared-world and
    traffic lines;
  - checks: the same table on both; the guest showed the host's world only
    once it had every thing; at every same-moment capture each thing within
    0.25 units on both (allowing for its speed over the frames' small
    difference; the raw worst is printed too); everything the guest drew
    within 0.25 units of where the host had it at that moment (interpolated
    between the host's 30-a-second `world sent` lines); the guest posing the
    host's things without a gap of a few frames (`posing ... on/off` lines),
    nothing posed outside its samples and nothing moving a posed thing
    afterwards (`pose` lines); in
    DE01 and TT01 an enemy targets the guest and closes in on it, and in DE01
    the enemy the host defeats blows up on the guest's screen too; in PT01 the
    guest stays on the host's moving pillar at every capture and moves with
    it; traffic under the ceiling; with netsim the guest draws the world at
    most 300 ms back; plus every M1 check;
  - follow: both boot into BB02, the host goes to the scene (`TSSM_TEST_SCENE`;
    DE01 for BB02), and the guest must follow by itself, be put beside the host
    (1-3 units from it) and stay apart from it; then both games ask for an
    autosave (`TSSM_TEST_AUTOSAVE`): the host's is written, the guest's is
    skipped; the host leaves, the guest asks again in the level it followed
    the host to, and that one is skipped too (the guest's save folder stays
    empty);
  - stay: as follow with following off (`TSSM_COOP_FOLLOW=0`): the guest stays
    in BB02, its Co-op tab offers "Go to the host's level" (captured, then
    closed: `TSSM_GUI_CLOSE`), and a press of it (`TSSM_TEST_COOP_GO`) takes it
    to the host, beside it;
  - stall-host, stall-guest, drag-host, drag-guest: 5.11.
- Results (x64 Debug, both copies on one PC, 2026-10-29): `--all` 11 of 11,
  `--stall-all` 8 of 8 and `--drag-all` 6 of 6 pass, and with the guest on the
  32-bit build DE01 (three runs), BB02, TT01, PT01, TT01 follow, stall-guest
  5 s, drag-guest 5 s and drag-host 1 s pass (64-bit and 32-bit games of the
  same commit play together). At the same moments every thing is within
  0.012 units on both (0.27 before the speed allowance, a fast BB02 platform);
  what the guest drew is within 0.03 of the host's truth. DE01's robot goes
  from 6.9 to 3.3 units from the guest (1.1-2.0 in the longer stall runs),
  TT01's from 24.8 to 1.0; the robot the host defeats blows up on both
  screens once. In PT01 the guest stays on the host's lava pillar at every
  capture (18 of 18) and goes 7.3 units with it. With netsim the guest draws
  the host's world 183-190 ms back. The host sends 8-13 KB/s on average,
  17 KB/s at most (PT01 18 and 27). Following: the guest is put 1.75 units
  beside the host; the host's autosave writes its save, the guest's two are
  skipped and its save folder stays empty. In TT01 the guest shows the host's
  world once it knows all 538 things (about 0.5 s after the first snapshot).
  Stalls and held windows of 1, 5 and 20 s: the session stays up, the other
  game says it waits, and both show the same places again 20-614 ms after the
  game runs again; at 65 s the stalled game closes the session with `STALLED`
  and both say why. `tools/regress.py --quick` (x64 and x86): 20 of 20.

### 5.10 What M2 delivered, and its limits

Delivered as above. What the players will notice that is not shared yet:

- **The guest cannot hurt or grab enemies** (by design until M3): the
  guest's hits do nothing to them and Patrick cannot pick them up. (M3: the
  hits count, 6.2; the grab still does nothing.)
- **Enemies cannot hurt the guest**: their attacks run on the host, against
  the stand-in, and are dropped there. (M3 sends them to the guest, 6.4.)
- **Projectiles and enemy sounds**: what enemies throw or shoot, and the
  sounds and particles of their own update (footsteps, attack yells), are not
  shown or played on the guest; the death effect is.
- **Enemies the host has not woken**: an enemy far from both players keeps
  still on the guest as on the host.
- **Decorative animated scenery** (for example the balloon crates by the
  windmill in DE01) is not in the table: it runs on each game's own clock, so
  it can be at another point of its loop on the two screens.
- **Hazards, pickups, buttons, triggers, hint NPCs and cutscenes** stay each
  game's own (M3/M4): fire, electricity and other damaging volumes hurt each
  player on that player's own screen; each player picks up their own copies; a
  button the guest presses moves nothing (platforms are the host's), and talk
  boxes come up on each screen on its own. This is less than the first M2
  goal, which named hazards, pickups and interactive objects too.
- **Falling and breakaway platforms, paddles, teeter-totters, conveyor belts
  and springboards** are each game's own: each moves by its own player's
  weight or hits on that player's screen, so a platform that falls under the
  guest falls on the guest's screen only, and the host's copy stays up
  (M3/M4 can send the guest's weight to the host).
- **One-character levels and bosses**: the guest follows the host there too,
  but bosses are each game's own and the partner shows as a name tag (M4/M5).
- **Riding a moving platform** works through the game's own driver code with
  the posed platform: in PT01 the guest stands on a lava pillar the host owns,
  stays on it and goes back and forth with it (7 units), on both screens.
  Platforms in other levels have not each been tried.
- **The guest's player is put beside the host only on arrival**; afterwards
  the two players can walk through each other (they do not collide).
- **Stalls** (5.11): a game whose window is held stops, as single-player does;
  the other player sees its world (the host's) or its player hold still with
  "waiting for NAME's game", and both are back in step within a second after.
  A stall of more than a minute ends the session. A level load counts as a
  stall too (the other game waits for it).
- Not tested yet: two PCs, a LAN, the internet through a forwarded port.

### 5.11 Stalls: a game that stops for a while

On Windows, holding or dragging a game's window stops its game thread for as
long as it is held (Windows runs its own move loop inside the game's event
pump); minimising, a hitch, a slow disk or a level load can do the same. Either
player's game may stop for anything from a fraction of a second to half a
minute, and when it runs again both games must be back in step at once.

**The session stays up.** The socket lives on the I/O thread (2.7), which
keeps answering keepalives and acknowledgements while the game thread is
stopped, so a stopped game is never taken for a gone one. The game thread's
heartbeat is `iCoopGameBeat` (every frame from the pad poll, in play and
menus; a movie that holds the game thread counts as a stall, section 19.1). Once
it has run no frame for 250 ms, the I/O thread says so to the
other side with `STALL` (its length so far) 4 times a second. After a minute
without a frame it ends the session itself, with the disconnect reason
`STALLED`, and both Co-op tabs say why ("this game stopped for over a minute"
/ "the other player's game stopped for over a minute"). A minute is long
enough for any window drag or load, and short enough that a hung game does not
keep its partner waiting forever. A partner whose `STALL` reports go on for
75 seconds with no state of its own in between (one that never ends the
session itself) is given up on by the session layer (`kPeerStallLimit`): the
other side says goodbye and its Co-op tab says the other player's game stopped
for too long. A partner's stall is over at its next state, or once its `STALL`
reports have stopped for 2 seconds (`kPeerStallQuiet`), state or not: a game
that runs again inside a movie sends no state until the movie ends. (Before
8.12, only a state ended it, so the short stall when a story movie opens,
followed by a story movie longer than 75 s, ended the session: 8.12.)

**The other game waits.** While the partner's game reports a stall:

- its puppet stands at its newest state (no extrapolation), and stays drawn
  past the usual 3 seconds;
- from 2 seconds on, the HUD shows "Co-op: waiting for NAME's game (N s)..."
  and the Co-op tab "their game is not running; waiting"; when it runs again,
  a notice says so;
- on the guest, a stalled host's enemies and platforms hold where they are,
  their animations too (they are not running on the host either), instead of
  going back to the guest's own AI after 3 seconds;
- on the host, a stalled guest's snapshots pause after 0.5 s without a state
  from it, without forgetting what it acknowledged, so the first one after the
  stall is a small delta against the guest's last acknowledged snapshot.

Without `STALL` reports (the partner's game is at the title screen, or the link
is gone) the old rules apply: hidden after 3 seconds, the guest's world its own
again, the session closed after 10 seconds of silence.

**Back in step.** When a stalled game runs again:

- its first frame uses the game's own frame-time clamp (0.1 s), as after any
  hitch in single-player: no catch-up;
- the guest shows the host's newest snapshot at once. Snapshots more than
  400 ms apart in the host's time had a stall between them: whatever the newer
  one carries is shown right away rather than slid to from where it was before
  the gap, and after the host's own stall the held animations go on from where
  they stopped (the host then sends the animation times anew). The guest's
  clock offset is unaffected (it is measured from the host's wall clock as the
  I/O thread stamps each arrival), and the snapshots that queued up during the
  guest's own stall are all applied in one frame, not one per frame;
- what the I/O thread took in while this game's thread was stopped counts as
  arriving at this game's first frame after the stall, so a guest that comes
  back after 20 seconds does not throw the host's world away as stale. Only
  what arrived during the stall: what came before it ages through it as
  usual, so a stall while nothing comes in (the guest's own hitch while its
  connection is out) never makes the host's last snapshot fresh again and
  never puts the guest back on the host's frozen world (M5 fix round 1; the
  game remembers its last 8 stalls, each as when it began and when it ran
  again);
- the puppet shows the partner's newest state at once: two states more than
  400 ms apart in arrival are not slid between;
- nothing happens twice: death effects, breaks and respawns come from counters
  and states in the snapshots (each at most once in 2 seconds per thing), the
  level the guest follows the host to and the character switch from the newest
  state only, and the guest's arrival placement is once per level. M2 has no
  queued events on the wire; M3's reliable events (6.3) wait in their queue
  through a stall.

**Tests.** Two ways to stop one game once both players are in view (DE01 by
default), with the same checks:

- `TSSM_TEST_STALL=<frame>:<seconds>` sleeps the game thread at the end of
  that frame (after it is shown) for that long, while the I/O thread runs on:
  `tools/coop_test.py --variant stall-host|stall-guest --stall S`, and
  `--stall-all` for host and guest at 1, 5, 20 and 65 seconds;
- a real held window: `--variant drag-host|drag-guest --stall S` (and
  `--drag-all`: host and guest at 1, 5 and 20 seconds) posts the game's window
  the window menu's Move (`WM_SYSCOMMAND` / `SC_MOVE`), which puts it in
  Windows' own move loop exactly as holding the title bar does (the game
  thread stops inside the pad poll's event pump), and an Escape `S` seconds
  later, which ends the loop and puts the window back. Windows moves the mouse
  pointer onto the window meanwhile (the script puts it back after), so these
  are not part of `--all`.

The checks: the game stopped for the whole time (for a drag, by its own
"ran no frame" line); the session stayed up (one join, no disconnect, no
timeout); the stalled game said `STALL` and the other said it was waiting (from
2.5 s) and saw it run again; the guest never stopped posing the host's things;
same-moment captures four times a second, each thing within 0.25 units on both,
from at most a second after the stall on (and everywhere outside the stall and
that second); everything else of the normal run (the chase, the defeated
robot's death effect on both); nothing twice (character switch, world shown,
death effects). The other game's HUD is captured during a stall of 3 seconds
or more. Past the limit (65 s), instead: the stalled game closed the session
with `STALLED`, the first disconnect on each side says that ("this game
stopped..." / "the other player's game stopped..."), and neither timed out.

**Not done: ticking through the window's move loop.** SDL can deliver events
while Windows' move loop runs, and the game could draw frames from there, but
the game's loop is not re-entrant (a frame would run inside the pad read of
the frame before), so a held window still stops the game as in single-player;
the network side copes with that as with any other stall.

---

## 6. M3 in detail

### 6.1 Scope

In, while both players are in the same level (the shared world of section 5
is up):

- **The guest's attacks reach the host's enemies.** Every attack that ends in
  the game's own enemy damage (`zNMECommon::Damage`, `zNMETiki::Damage`) is a
  claim the guest sends to the host: Karate Spin, Bash, SpongeBowl, the cruise
  bubble, Star Spin and belly, Smash, Cartwheel, a thrown object, a slide. The
  host checks the claim and applies it with the game's own damage; the
  enemy's reaction and death reach the guest with the snapshots (5.5).
- **Enemy attacks reach the guest.** An enemy's attack on the guest (its
  swing, slam, tongue or zap during the stand-in of 5.4) and a projectile that
  flies at the guest are worked out on the host and sent to the guest, whose
  game applies them to its own player with the game's own damage functions:
  health, the HUD's Krabby Patties, knockback, the hit animation, defeat.
- **The guest's defeat** plays out as in single-player, then the guest comes
  back beside the host in a burst of bubbles with full health. Nothing is
  reset on either side and no life is lost.
- **The host's defeat** keeps the game's own rules (6.4).
- **Pickups are the host's**: shiny objects, health, Goofy Goober tokens and
  treasure chests (6.5).
- On the wire (protocol version 4): `EVENT` and `REL_ACK` (the reliable layer
  kept since M1, now on), and `PICKUPS`.

Out (later): triggers, buttons, hazard volumes (fire, electricity), tasks and
level progress beyond the pickups' own counters, cutscenes, level changes
the host starts (M4); bosses and one-character levels; hit rewind (M5).

### 6.2 The guest's hits (claims)

On the guest, the enemy damage functions of a host-owned enemy no longer
just return (5.5): when the damage is one of the player's own attacks, the
hook sends `EV_HIT` and plays the enemy's "ouch" at once; the guest's copy of
the enemy is not changed (its reaction comes from the host, about a round trip
later). Anything else that damages a host-owned copy on the guest (a trigger,
an explosion of the guest's own) does nothing, as in M2. One claim per enemy
per 0.3 s (an attack touches an enemy on several frames).

`EV_HIT` carries the level and the table's hash, the enemy's net ID, the
attack (`ATK_*`, the wire's own codes, mapped from the game's damage types on
each side), the attack's power-up level on the guest (its own save's upgrade),
the hit's direction, and where the guest drew the enemy.

The host checks, in order, and logs a refusal with its reason:

- the claim is for this level and this table, the net ID is in the table and
  is an enemy;
- the guest is in this level, its position is believable (the speed check of
  5.4) and it is not defeated, paused or in a cutscene;
- the host's own game is not paused, in a cutscene or defeated: the
  single-player game never has its player hit an enemy then (an enemy hurt in
  the middle of a cutscene would be a state the game never meets);
- the attack is one the guest's character has (SpongeBowl and the cruise bubble
  are SpongeBob's, a throw and the Cartwheel Patrick's; the others either's);
- reach: where the guest drew the enemy is within 8 units of where the host
  has it (the guest draws the host's world 100 ms back and the claim takes a
  trip), and the guest is within the attack's reach of that point (7 units for
  the melee attacks, 45 for a throw, 60 for the SpongeBowl, 150 for the cruise
  bubble);
- the enemy is there (`IsPresent`: not defeated, not hidden);
- timing: one hit on the same enemy every 0.15 s at most, and 12 claims a
  second at most (a token bucket).

Then the host applies it as the guest's own game would have: the damage
amount from the game's own table for that attack, the guest's character and
the claimed power-up level (`DmgAmtForPlayerAttack`), the hit's direction made
unit length whatever the claim's length (`hit_dir_unit`), with the host's player
standing in at the guest's place (5.4) so the enemy is knocked away from the
guest, and with `zEntPlayer_PowerupLevel` answering the guest's level while it
runs (a stone tiki needs the upgraded SpongeBowl: the guest's upgrade counts).
Enemy deaths come only from the host, once; the guest sees the death effect
when its snapshot says so (5.5), so there are never duplicate or ghost
enemies.

### 6.3 On the wire (protocol version 4)

Three message types join M2's (their parsers, rules and fuzz targets are in
`iNetProto.cpp`; `tssm_nettest` 2c):

`EVENT` (type 4, either side): `first u16`, `count u8` (1-8), then `count`
events, the n-th with the reliable id `first + n`. Each event is `type u8`,
`scene u32` (`A-Z 0-9` bytes), then the type's own fields:

| Event | From | Fields after the scene | Rules |
|---|---|---|---|
| `EV_HIT` (1), 31 bytes | guest | table u32, net ID u16, attack u8, level u8, direction i16 x 3, position f32 x 3 | ID below 1,024; attack 1-8; level 1-3; no -32,768 in the direction; position finite, within +-100,000 |
| `EV_DAMAGE` (2), 22 bytes | host | net ID u16, kind u8, damage u8, sub-kind u8, point f32 x 3 | ID below 1,024 or 65,535 (no enemy); kind 0 plain (sub-kind and point zero), 1 from a point (sub-kind 0-3: the game's `ePlayerNMEDamage`; point within the world), 2 a knockback velocity (each axis within +-200, sub-kind zero); damage 1-32 |
| `EV_PICKUP` (3), 11 bytes | guest | table u32, pickup ID u16 | ID below 1,024 |
| `EV_GRANT` (4), 12 bytes | host | table u32, pickup ID u16, result u8 | ID below 1,024; result 1 (yours) or 2 (no) |

An event of the wrong side, an unknown type, a count of 0 or more than 8, a
field out of its range or a byte too many or too few is a protocol violation.

`REL_ACK` (type 5, either side): `next u16`, the next event id the sender
expects (every one before it arrived).

`PICKUPS` (type 11, host only): `scene u32`, `table u32` (the pickup table's
hash), `count u16` (1-1,024), then `(count + 7) / 8` bytes of bits, bit *i* set
while the host's pickup *i* is taken; the bits past the count must be zero.

The reliable layer is the one kept since M1 (`ReliableOut` / `ReliableIn`,
`iNetSession.h`), run by the I/O thread (`iCoop.cpp`): the game thread queues
an event (at most 64 waiting), the I/O thread puts the oldest unacknowledged
ones (up to 8, as many as fit) in every datagram it sends, the state's and the
`STALL` reports' alike, until the other side's `REL_ACK` covers them. The
receiving I/O thread delivers each event once and in order into an inbox the
game thread empties every frame; it takes a message's events only while the
inbox (136 slots) has room for the most one message can complete (a whole
window waiting behind a gap plus the message's other 7: 71,
`kRelMaxDelivered`), so neither a stalled game nor a hostile peer ever makes
it drop one it acknowledges: what it cannot take is not acknowledged and comes
again. An
acknowledgement of events never sent, or an event past the window, changes
nothing (logged). So nothing is lost and nothing happens twice through loss,
reordering or a stall of either game (5.11): the events wait in the queue.

`PICKUPS` is state, not an event: the host sends it when a pickup is taken or
comes back, and once a second anyway, and the guest takes only the one that
came with the host's newest state. The host's snapshot builder leaves room in
the datagram for the events waiting and for `PICKUPS` (`kSnapBodyMax` is now
1,095 bytes, which leaves room for a `REL_ACK` and a `STALL` too).

### 6.4 Damage, defeat and respawn

**Hits on the guest.** On the host, the player's damage functions
(`zEntPlayer_Damage`, its knockback overload, `zEntPlayer_DamageNPCKnockBack`)
and its event handler (a hit or a negative "give health" event) are, during a
stand-in, the guest's: instead of touching the host's player they queue
`EV_DAMAGE` with the enemy's net ID, the damage, and the knockback (the
enemy's position, or the velocity), and answer as if the hit landed. A hazard
(a projectile, a lobbed ball) updates with the stand-in too when the guest is
nearer it than the host, so what an enemy fires at the guest can hit the
guest. The host keeps the guest's safe time after each hit it sends (the
game's own `DamageTimeHit`), so it never sends a second hit the guest's game
would ignore, and its enemies see that safe time while they target the guest.
On the guest, `EV_DAMAGE` calls the same game function the host's enemy
called, on the guest's own player, with the guest's copy of the enemy as the
source; the game's own rules apply (its safe time, a bus stop, a teleport box).
At most 10 a second are applied, and none while the guest is defeated (its
defeat plays out once), paused or in a cutscene, when the single-player game
never hurts its player either. Two kinds of enemy damage stay apart this
way: an enemy's own strike (a slam, a spinner's blades, a tongue, a zap) is
the enemy's update, so the host's, with the stand-in, and arrives as
`EV_DAMAGE`; touching an enemy that hurts on contact is the player's own
update (`zEntPlayer_Update`'s collision), so on the guest it is the guest's
own game against what its screen shows. The host's player update never runs
for the guest, so nothing is counted twice.

**The guest's defeat.** The guest's game plays the defeat as in single-player
(the animation, the fade to black). Where the game would then lose a chance
and reset the level (`zEntPlayer_Update`: `zGameStateSwitch(LoseChance)`), a
guest in the host's level instead comes back: its player is reset as the
game's own level reset resets it (`zPlayer::Reset`: animation, camera, the
fade back in), shown again, with full health, put beside the host as on
arrival (5.6), safe from hits for 2 s, in a burst of bubbles. No life is lost
and nothing of the level is reset, on either side. The host's game sees the
guest's "defeated" flag (it stops targeting the guest meanwhile) and logs it;
nothing of the host's changes. A guest whose host has gone (the session
ended, the host in another level) loses a chance as in single-player.

**The Patty Wagon and the out-of-bounds hand** (0.9.9's review). A guest's wrecked car
(`zEntPlayerCarUpdateHealth`, where the game would lose a chance) comes back the same way: the
player's reset puts the car back together (`zCar::Reset`: whole, its health full) and it is put
beside the host's. A guest the hand takes out of bounds (`zEntPlayerOOBState.cpp`, where the grab
would lose a chance) is not put back by a level reset either: the screen stays dark until co-op has
put it beside the host (`iCoopGuestRespawns`), and the hand lowers it there instead of at its own
checkpoint; its health is not refilled (it was not defeated). Without a host to come back to
(none, or in another level) both lose a chance as in single-player. `tools/coop_test.py --variant
car-wreck` and `--variant oob`.

**Sliding and driving health** (0.9.9's review). The car's hit points and the slide's health are
the game's own only where it resets them (a level's start, a lost chance); co-op changes what they
come from in the middle of a level (the host's "Full health on sliding and driving levels" and its
health upgrades as a guest takes them, its own back as it leaves). While this game is a guest, and
for 2 s after, `zEntPlayerPcCoopHealthFrame` (after `iCoopFrame`) puts them to the count those give,
the hit points already lost kept: joining a host with six from three loses nothing, and leaving with
two of six lost leaves one of three, never a refill and never a wreck. The host's are never changed
by co-op: a change of its own setting takes effect at its next full health, as in single-player.
`tools/coop_test.py --variant car-health`.

**The host's defeat** keeps the game's own rules: the host loses a life, its
level resets to its checkpoint (its enemies and pickups as at the checkpoint),
or the game ends. The guest is not touched while the host is defeated (its
enemies are still the host's and hold where they are); once the host plays
again, the guest is put beside it (after a second of the guest's own plain
play), so the two start again together. Lives are the host's; the guest has
none to lose in co-op.

### 6.5 Pickups

Both games make the same table of the level's pickups (shiny objects of all
five colours, health, Goofy Goober tokens, treasure chests; not the car's
nitro), sorted by asset ID, with an FNV-1a hash over the IDs and kinds.
While the guest shows the host's world:

- the host's `PICKUPS` says which are taken; a guest copy that is taken on the
  host is hidden (without any reward), and one that is not taken on the host
  but was taken on the guest (in its own save, or before the host's level
  reset brought it back) is shown again;
- the guest's game never takes a shared pickup itself: when its player
  touches one (`CheckPickupAgainstPlayer`), it asks the host (`EV_PICKUP`, at
  most once a second per pickup; health only when the guest is hurt, as the
  game's own check);
- the host checks the claim: this level and table, the guest playing in this
  level with a believable position within 6 units of the pickup, the host's
  own game not paused, in a cutscene or defeated (no token's autosave in the
  middle of the host's defeat), the pickup still there, 15 a second at most. It then counts the pickup for its own
  progress (the shiny objects' value, a Goofy Goober token with the game's
  autosave, a treasure chest) and fires the pickup's own links, as when the
  host's player takes one, but without anything of the host's player (no
  sound, no reward animation, no health). It answers `EV_GRANT`: yours, or no;
- on "yours" the guest's game plays the pickup as its own (it flies to the
  guest's player, the sound, the reward animation; health goes to the guest).

So everything the guest collects counts on the host, whose save is the only
one written in co-op (5.7). The guest's own counters go up too as its game
plays the pickup, but the guest's game does not save in the host's levels.

### 6.6 Game hooks (all `PLATFORM_PC`, each a call that returns at once when co-op is off)

| File | Where | Call |
|---|---|---|
| `zNMECommon.cpp`, `zNMETypeTiki.cpp` | `Damage` of a host-owned enemy (the tiki's after its stone check) | guest: `iCoopGuestHit` (the claim; the "ouch") |
| `zEntPlayer.cpp` | `zEntPlayer_PowerupLevel` | host: `iCoopClaimPowerup` (the guest's level while its hit is applied) |
| `zEntPlayer.cpp` | `zEntPlayer_Damage` (both), `zEntPlayer_DamageNPCKnockBack` | host, during a stand-in: `iCoopStandInHit` (`EV_DAMAGE`) |
| `zEntPlayer.cpp` | `zEntPlayerEventCB` | host, during a stand-in: `iCoopStandInEvent` (hit events to the guest, the rest dropped) |
| `zEntPlayer.cpp` | `zEntPlayer_Update`, the end of a defeat | guest: `iCoopGuestRespawn` (instead of the lost chance) |
| `zNMEHazard.cpp` | `zMODHazard::Timestep`, around each hazard's update | host: `iCoopStandInNear` / `iCoopStandInEnd` |
| `zEntPickup.cpp` | `CheckPickupAgainstPlayer` | guest: `iCoopPickupTouch` (asked of the host) |

The code is `iCoopCombat.cpp` (claims and their checks, damage to the guest,
the respawn, pickups), with `iCoopWorldInternal.h` as its seam to
`iCoopWorld.cpp`.

### 6.7 Tests

- `tssm_nettest` (255 checks since the review: 244 from M3, then 9 for the
  hit direction made unit length and 2 for the most one `EVENT` message can
  complete): every rule of 6.3 (each event type round-trips
  from its own side and is refused from the other, by the parser and the
  encoder; every field out of range; counts of 0 and 9; a count past what is
  there; a trailing byte; an event cut short; `REL_ACK` from either side and
  in order; `PICKUPS` from the host only, counts of 0 and 1,025, bits past the
  count, cut short, 1,024 pickups), the fullest datagram the host builds (a
  state, the snapshot budget less the room for 8 events and 1,024 pickups, a
  ping, a pong and a `STALL`) under the ceiling, the reliable layer in memory
  with 30% loss, and events both ways over the live sessions with 10% loss
  (300 each way, each delivered once and in order, both queues emptied).
  The fuzz loop has all three messages in its seeds and runs a hostile
  peer's events and acknowledgements through the reliable queues as the I/O
  thread does (nothing past the window, nothing delivered twice).
- `tools/coop_test.py --scene DE01 --variant combat|respawn|host-death|host-paused`, and
  `--fight NAME` to run a stall, drag or netsim variant over a
  fight (`--stall-frame N` puts the stall where the fight is):
  - combat: the robot by the guest goes for it and hits it; from frame 1450 the
    guest is put a step from the robot and facing it every 30 frames
    (`TSSM_TEST_FACE`) and spins (X) until the robot is defeated. Checks: every
    hit the host sent arrived once and took exactly its damage off the guest's
    health; the guest's claims were applied on the host; the robot the guest
    defeated died once on the host and blew up on the guest's screen; the
    shiny objects the guest touched were asked of the host, counted there once
    and played on the guest once;
  - respawn: the guest has one health left (`TSSM_TEST_HEALTH`); the robot
    defeats it. Checks: it came back beside the host (1-3 units) with full
    health, no life lost, its level not loaded again, the host never defeated
    and told of it;
  - host-death: the host stands by the robot with one health left. Checks: the
    host was defeated and its game kept its rules, the guest was put beside the
    host once it played again, and lost nothing itself;
  - bowl (TT01, where the level starts as Patrick, so the guest is SpongeBob):
    the guest is put 7 units from a spinning robot, facing it, and bowls at
    it. Checks: the SpongeBowl's claims (from afar, against its own reach)
    were applied on the host;
  - host-paused (added by the review): the combat fight with the host's pause
    menu open (START) from frame 1400 to 1700. Checks: the host's own states
    said paused, the guest's claims meanwhile were refused for it and none was
    applied before the last of those refusals; then the later ones were
    applied, the robot died once on both screens and the pickups were the
    host's as in combat;
  - plus every M2 check of the run (the same places at the same moments, the
    traffic, no protocol error).

Results (2026-10-30, two copies on one PC, x64 unless said):

- `tssm_nettest`: 244 of 244.
- combat: 26 of 26. The robot hit the guest once (health 3 to 2, the HUD's
  Krabby Patties with it); the guest's two spins were claimed and applied (1
  damage each) and the robot died once on the host and blew up on the guest's
  screen; the four shiny objects the guest ran through were asked of the
  host, counted there once each and flew to the guest. respawn: 25 of 25 (the
  guest went from 1 to 0, played its defeat and fade, and came back 1.76 units
  beside the host with health 3, no level loaded again). host-death: 24 of 24
  (the host lost a chance and its level reset; the guest was put 1.75 units
  beside it once it played again). bowl: 25 of 25 (four SpongeBowl claims from
  7 units applied, 3 damage each; the robot died on both screens).
- Over a fight: a 5 s stall of the guest and of the host during combat (32 of
  32 each) and during the guest's defeat and respawn (31 of 31 each, the host's
  both before the hit and while the guest lay defeated), a 5 s window drag of
  the guest during combat (32 of 32) and the netsim link during combat (27 of
  27). Nothing was lost or applied twice: the events waited in their queues.
- With the guest on the 32-bit build: combat 26 of 26, respawn 25 of 25.
- `--all`: 9 of 11 at first. DE01 normal and netsim failed only the chase
  check: the robot by the guest now hits it three times, so the guest is
  defeated and comes back beside the host, far off, and the check measured the
  chase past that. It now stops at the guest's defeat (and counts a landed hit
  as having closed in); DE01 normal 23 of 23 and netsim 24 of 24 after.
  `--stall-all`: 8 of 8 after the same fix (before it, only that row failed).
- `tools/regress.py --quick`: 20 of 20 on x64 and x86. The GameCube build is
  unchanged (`main.dol` sha1 `f772db7f38b9b55e27169822ed17184fa2dc2574`).

Frames looked at: the guest's spin at the robot with two Krabby Patties left on
its HUD, the robot's bucket flying off on both screens a moment later, the
SpongeBowl rolling into the spinning robot in TT01 (the host's Patrick
watching, the guest in the host's view), the guest's defeat, its fade back in
and then the guest beside the host in a cloud of bubbles with three patties.

After the security review (2026-10-30): `tssm_nettest` 255 of 255 on x64 and
x86. With the review's claim and damage rules in: host-paused 26 of 26 (4
claims refused while the host's pause menu was open, 0 applied during it, 2
applied after, the robot dead on both screens; the frame of that moment shows
the host's pause menu and the guest spinning at the intact robot), also with
the 32-bit guest; combat 26, respawn 25, host-death 24, bowl 25, a host stall
while the guest lay defeated 31, netsim combat 27, x86 combat 26, DE01 normal
23, all passing; `regress --quick` 20 of 20 on x64 and x86. With the final
review build (the inbox bound and the cut-off respawn added): host-paused,
combat, respawn, host-death and bowl passed again; the GameCube build is
unchanged (no GameCube-compiled file was touched).

### 6.8 What M3 delivered, and its limits

Delivered as above. What the players will notice that is not shared yet:

- **Patrick cannot pick up enemies** (a stunned enemy to throw): the guest's
  grab does nothing to the host's enemies, as in M2. Thrown objects that are
  not enemies (and what Patrick throws) do count as hits (`ATK_TOSS`).
- **What enemies fire is not shown on the guest** (5.10), but since M3 it can
  hit the guest: a projectile the host's enemy throws at the guest hurts the
  guest without the guest having seen it fly. The hit itself (the health, the
  knockback away from where it came from) is right.
- **Enemy particle attacks are not shown on the guest**: gas clouds, fog
  breath, sparks, plasma and exhaust (`zNMEParFX*`) are made only on the host.
  Since protocol 7 they hurt the guest (13.1); before, they checked only the
  host's player. The exhaust, spark and orient kinds hurt the guest only while
  the particle is in the host's view (their own alpha is worked out there).
- **Hits are checked against where the host has the enemy now**, not where it
  was when the guest swung (no rewind yet, M5): the 8-unit slack covers the
  100 ms the guest draws behind and an ordinary ping; a fast enemy over a slow
  link can have a hit refused (logged on the host).
- **Moves and power-up levels**: since protocol 7 they are the host's save's on
  both games (13.3); the host applies a hit with its own level for that attack
  (the claim's level is only compared).
- **Hazards, triggers, buttons, tasks and level progress** other than the
  pickups' own counters stay each game's own (M4): fire and electricity hurt
  each player on that player's own screen.
- **Enemies' "kill" events and the game's "666" damage** (one hit that ignores
  the safe time) arrive on the guest as ordinary damage, so the guest's safe
  time after a hit can stop them. No enemy of the game sends either to the
  player; level hazards do, and those are each game's own.
- **Goofy Goober tokens**: the host counts the guest's token but plays no
  reward animation of its own; the guest's game plays it. Since protocol 7 the
  host's autosave and the level's own "token taken" signal (a main task's
  token ends the level) come when the guest's reward animation is over (13.3).
- **Upgraded moves of the guest not yet claimed** (13.5): the upgraded Bubble
  Bash's delayed blast and the upgraded Belly Flop's stun ring do nothing to
  the host's enemies. The upgraded SpongeBowl's lightning does (attack 10).
- **Patrick's slam down a stack of crates** (not reproduced): the guest's own
  copy of a crate never breaks by itself, so the guest may stop on top of a
  stack instead of falling through it; each crate takes its own slam.
- **No partner health on the HUD** yet (M5); each player sees their own.
- **Bosses and one-character levels** are each game's own (M4/M5).
- Not tested yet: two PCs, a LAN, the internet through a forwarded port.

---

## 7. M4 in detail

### 7.1 Scope

In (as built):

- **Level changes led by the host** (7.2): the host's portal takes the guest
  along at once, and both games start the new level together.
- **Cutscenes and fly-throughs on both** (7.3), started and ended by the
  host; only the host skips the ones it started. Talk boxes stay each
  player's own.
- **Characters** (7.4): either player switches between SpongeBob and Patrick
  at any time, in any level that has both, from the Co-op tab or with a tap of
  LB (Z on the keyboard). Both may be the same character. The guest takes the
  other character than the host's only as a default.
- **Costumes** (7.4): each player picks a costume for each character from the
  ones their own save has unlocked; the choice is kept in config.ini.
- **The partner's own model** (7.5): each game draws the partner with a
  second copy of the very model the partner's game uses (its outfit, its
  costume, the Patty Wagon, the slide sled), so two of the same character,
  costumes and the one-character levels all work.
- **Saving is the host's** (7.6): the guest's game writes no save while a
  guest, by hand or by itself.

Out (still each game's own, or later): triggers, buttons, tasks and level
progress other than the pickups (each game runs its own copy of the level's
scripts; 7.9); spectating; bosses' fights shared (7.5); a costume changed in
the middle of a level is worn from the next level (7.4).

### 7.2 Level changes

- **The host leads.** When the host's game leaves a level through a portal
  (`zSceneExit` with a pending portal to a level of the game's world table),
  it sends **EV_LEVEL** with the destination. The guest's game goes there at
  once through the same PC-owned portal as M2's following (5.6), without M2's
  1.5-second wait, as soon as it is in plain play. A cutscene or fly-through
  playing on the guest when the host leaves ends there (as a skip would), so
  the guest can go along. With following turned off in the Co-op tab
  (`[coop] follow`), the guest stays.
- **Both start together.** Between a level's load and its start (between
  `zGameInit` and `zGameSetup` in `zGameUpdateMode`), the host waits until the
  guest has loaded the same level (**EV_READY**) and then both start it
  (**EV_GO**). Each waits at most 10 seconds, keeping its window answering
  (the window's event pump runs every 16 ms); a guest that never comes is not
  waited for longer, and the host's HUD says so. The wait only happens when
  the guest was in the host's level when the host left; a guest that will
  not go along (following off) says so at once (an EV_READY naming the level
  it stays in), so the host does not wait for it. A host that did not wait
  (the guest was elsewhere: still on its way, or stalled) still sends EV_GO
  at once, since the guest's game follows the EV_LEVEL all the same and
  would otherwise wait its 10 s for it; and an EV_LEVEL to a level forgets an
  EV_GO for that level from an earlier visit, so a trip there waits for its
  own (`iNet::LevelSignals`; both added by M4's review). These two signals are
  kept apart from the event inbox on the receiving I/O thread (the game
  thread is between levels while it waits), and events go out on their own
  within 30 ms when no state is being sent (between levels).
- **The guest's own portals.** A portal the guest walks into while the host
  is in its level does nothing (`zPortalEventCB`; a same-level teleport still
  works), and a notice says the host leads the way. The guest is not left
  behind: the host's exit takes it along. (A "the guest asks the host" message
  was considered and left out: the host would need a prompt to answer it, and
  walking to the exit together is simpler.)
- **Challenge and level pads** (owner's test 2026-12-06). A pad's prompt is a
  talk box whose R runs a warp timer: the timer takes the player's control
  at once (ControlOff, `CONTROL_OWNER_EVENT`) and sends it through a portal
  into another level half a second later, counting on the level change to
  give control back. The guest's portal was refused, so the guest was left
  frozen on the pad. Now a guest's button press on a talk box in the host's
  level (`trigger_pads`, a `PLATFORM_PC` block in `zTalkBox.cpp`) is
  dropped when the talk box's links for that button lead, within four steps
  through timers, scripts, groups, dispatchers, counters, conditions and
  talk or task boxes, to a TeleportPlayer to a portal into another level
  (`iCoopRefusePadPress`); a notice says the host starts challenges and
  other levels. As a backstop, a refused portal gives back the control an
  event took (`CONTROL_OWNER_EVENT`), so a trip started some other way never
  leaves the guest frozen. Test: `coop_test.py --variant pad` (DE01's
  floating-block pad: R refused, the guest walks; then the warp's timer run
  by itself: portal refused, control back, the guest walks).
- **The same level again.** A portal of the host's to the level it is in (a
  task's transport, a replay, a forced reload) is a new visit: the host sends
  EV_LEVEL naming that level and waits as for any other, and a guest in it loads
  it again too, through the barrier (the host's block, EV_READY, EV_GO), and is
  placed beside the host (`iCoopFlowHostReloads`; section 19.1). A guest with
  following off answers at once and stays as it is.
- **Placing.** Once there, after a second of plain play, the guest is put
  beside the host as in M2 (5.6).

### 7.3 Cutscenes, fly-throughs and talk boxes

- Each level has a **show table**: its cutscene managers and camera
  fly-throughs in the level's own entity order, with a hash both games check.
- When a cutscene starts on the host (`zCutsceneMgrEventCB`, its start event)
  or ends (`zCutsceneMgrUpdate`, played out or skipped), and when a
  fly-through starts (`zCameraFlyEventCB`) or stops (`zCameraFlyStop`), the
  host sends **EV_SHOW** (the show's index, start or end, and for a cutscene
  how it was started) while the guest is in its level, or arriving with it.
- The guest's game starts its own copy with the game's own start event (the
  same music pause and loading), and ends it as the game's own skip does. Its
  own copy's ending runs the level's own links (doors, tasks), as on the host.
  A level's opening fly-through already plays on both, since both start the
  level together; the host's start then finds it playing.
- **Skipping is the host's.** While the guest watches the host's show (the
  host said it started it, and that same one plays here; a level's opening,
  which both games start together, counts once the host's word on it has
  come), the guest's skip buttons do nothing (a log line says so); the host's
  skip ends it on both. A show the guest's game started a moment ago while the
  host watches one too counts as the host's for 1.5 s, until the host's word
  on it comes. A cutscene or fly-through that only the guest's own trigger
  started is the guest's to skip, whatever the host is watching (the host's
  skip would not end it: the host's end only ends the same show).
- The guest forgets that a show is the host's as soon as it is over: when the
  host's end for it comes, when it ends here, and at the first frame it no
  longer plays here. So a later replay of the same cutscene that the guest's
  own trigger starts (a level's cutscenes can play again) is the guest's to
  skip.
- A host's show can end on the host without its end: a level reset (the
  host's player defeated, as DE01's flinger cutscene can do when the level
  plays it again) ends a cutscene past the hook that sends the end. The guest
  cannot skip the host's show, so it would watch it to its end alone. Once
  the host's own state, fresh (a stalled host's goes stale, and this waits),
  has said for a second that it is in no cutscene or fly-through, the guest's
  copy ends as the host's end would end it, with a log line.
- **Talk boxes** (Mindy, the task screen, hints) were each player's own: each
  read at their own pace, while the other played on; the host's world goes on
  for both. Since protocol 16 a talk box that runs on both follows the host's
  pace on the guest (21.3), and since protocol 20 a host's talk that does
  something is shown on the guest whatever the distance (29). This was chosen over pausing both: in this game a talk box opens
  from the player's own position and buttons, and pausing the other player
  for someone else's reading would be worse than each reading their own.

### 7.4 Characters and costumes

- **Switching.** Either player switches at any time where the level has both
  characters loaded: the Co-op tab's **Customize** section, or a tap of **LB**
  (the "white" button; **Z** on the keyboard; it does nothing else in play).
  The switch is the game's own (`eEventPlrSwitchCharacter`, as a bus stop
  sends), done as soon as the player is in plain control (within 3 seconds;
  otherwise a notice says it will apply when the next level starts). A
  one-character level (7.5) says so.
- **The setting.** `[coop] character = auto | spongebob | patrick`. **auto**
  (the default): a guest takes the other character than the host's when it
  joins and when a level both are in starts; the host keeps the level's own.
  The guest goes by the host's EV_LOOK from that level, and only while the
  host's PLAYER_STATE agrees with it. Each game sends its look only once its
  own start-of-level choice is made, so a host whose `[coop] character`
  switches it when the level starts is never taken for the character it is
  about to leave (a guest on auto once became the same character as such a
  host that way).
  A chosen character is taken whenever a level with both starts. A switch
  with LB or the tab saves the choice. Both players may be the same
  character: the partner is drawn with its own model (7.5).
- **Costumes.** The game has eight costumes besides the levels' own outfits:
  for SpongeBob, Mermaid Man and Plain Sponge (from the extras screen) and
  Caveman and Ripped Shorts (from cheats); for Patrick, Disco and Plain
  Patrick (extras) and Caveman and Goofy Goober (cheats). Each player picks
  one per character, or **the game's own** (the level's outfit, or what the
  extras menu put on): `[coop] costume_spongebob = game | mermaidman | plain |
  caveman | rippedshorts`, `costume_patrick = game | disco | plain | caveman |
  goofygoober`. A hold of LB (0.6 s) steps to the next costume of the
  character being played. With none of that character's costumes unlocked in
  the player's save, a hold says so ("no costumes for Patrick are unlocked in
  your save") and changes and writes nothing.
  An LB press with black, Back, Y, LT or RT down at any moment of it (the
  cheats' combinations, the fly cheat's white+black) is neither a switch nor a
  costume change, and with hold to dash on LB a long press is the dash's
  (0.9.9 review fix, 19.2).
- **Which are offered: the player's own unlocks.** An extras costume is
  offered when the player's own save has found its treasure chests (as the
  extras screen decides), a cheat costume while its cheat is on in the
  player's game. The host's unlocks do not apply to the guest: each game loads
  the costume from its own files anyway, so this is only about fairness, and
  "what you earned in your game" is the simplest rule to explain. Neither
  save's unlocks are ever changed: co-op only asks the game's costume rule
  (`zConfig_getAlternateCostume`) for the chosen one while co-op is on.
- **When a costume is worn.** A costume is a model pack the game loads with a
  level (`PLS?`, `PLP?`), so a new choice is worn **from the next level**, as
  with the game's own extras menu. The tab and a notice say so. (Changing it
  in place would mean rebuilding the player's model chain under the running
  player code, which keeps model, tag and lasso pointers into it.)
- **On the wire.** **EV_LOOK** (reliable, either side, sent when it changes
  and when a level starts): the character and the costume each character gets
  when the next level loads. PLAYER_STATE carries the model being drawn now.
  The receiver keeps every look it gets, the newest replacing the one before:
  a look is sent only when it changes, so after a stall (a held window, a long
  load, a burst after loss) the newest of a backlog is the one that counts,
  however many came at once (7.7).

### 7.5 The partner's model, and one-character levels

- **A model of its own.** M1 drew the partner with the character model this
  game had loaded and was not using, which allowed only different characters.
  Now the partner is drawn with a second instance built per level, apart from
  this player's own, with `zEntRecurseModelInfo` from the MINF of the model
  the partner's game uses (PLAYER_STATE's `model`: one of the game's 27 player
  models, from SpongeBob's eleven outfits to the Patty Wagon), allocated as the
  player's own (static, from the level's memory) and gone with the level: it is
  dropped at `zSceneExit` (M4's review), since the title menu draws its scene,
  and with it co-op's partner hook, without co-op's frame that picks the model
  for the next level. It is
  driven as the M1 puppet was (2.3): animation state and time from the network,
  no game logic. SpongeBob's eleventh part gets the player init's own fix-up.
- **The partner's outfit loads with the level.** When a level loads while a
  partner is connected and its EV_LOOK is known, the partner's outfit pack of
  each character the level has is loaded too (at most two more packs, in the
  player's own pack list, unloaded with it). With two outfits of one character
  loaded, this player's own model is taken by name (`iCoopLocalModelInfo`),
  since the game takes the first outfit it finds.
- **The first level of every session shows the partner's costume wrong.** A
  costume pack can only load with a level, and only when this game already
  knows the partner's look when it loads the level. In the usual start (both
  players are in a level, then they connect) neither knows the other's look
  then, so until the next level loads each draws the partner in an outfit of
  the same character this level has (the level's own, or one of this
  player's own costumes): the two screens can disagree about costumes there,
  for example the host draws the guest's plain Patrick as Disco when the host
  wears Disco itself. A log line says so ("the partner's model 11 is not
  loaded here; drawn as model 19"), and the Co-op tab's Customize section
  says "NAME's costume shows here from the next level". The same holds after
  a costume change in the middle of a level. From the next level both
  screens agree. (Loading a pack in the middle of a level would mean reading
  a level's worth of files during play.) The outfit drawn shows the partner's
  parts by what they are, not by their place in the chain
  (`iCoopLookPartsFor`): SpongeBob's Caveman, Ripped Shorts and Plain Sponge
  order their chains otherwise than the others, and a partner in one of them
  drawn in another outfit used to show a pair of shoes or a red shape instead
  of a body.
- **One-character levels: both play that level's character.** The game loads
  only that level's player (the Patty Wagon in the driving levels, the
  SpongeBob-and-Patrick sled in the slides, SpongeBob or Patrick alone in some
  levels and bosses), and both games load the same, so each player plays it
  and draws the other as a second one: two Patty Wagons in BB01, two sleds in
  DE02 (7.8). LB says the level has one character. The shared world (M2/M3)
  applies there as anywhere: the host's things, pickups and hits. Not
  covered: the bosses' own fight logic is each game's own (they are not
  shared enemies), and Spongeball (a ball, not a plain model) hides the
  partner, as before. No level needed the spectating fallback.

### 7.6 Saving

The host's save is the only one written. While a guest is joined, and in a
level it followed the host to until it leaves it, the guest's game neither
autosaves (5.7) nor saves by hand: its save screen (the pause menu's Save
Game) closes at once, back to play, with a co-op notice ("in co-op only the
host's game saves; your save was not written"). (The game's own failure prompt
was the first way, but its text blames the memory card: "Unable to save game!
Your Xbox doesn't have enough free blocks". It is still what a guest sees if a
session is joined while its save screen is open.) Progress the guest makes counts where it is shared: the host's
pickups (6.5) and the host's level. The guest's own save stays as it was
before the session.

### 7.7 On the wire (protocol version 5) and game hooks

| Event | From | Fields | Checks on arrival |
|---|---|---|---|
| EV_LEVEL | host | scene | a level of the game's own world table; at most 4 a second |
| EV_READY | guest | scene | names the level the host waits for |
| EV_GO | host | scene | names the level the guest waits for; an EV_LEVEL to that level forgets one from an earlier visit (`iNet::LevelSignals`) |
| EV_SHOW | host | scene, show table hash, index (< 256), start/end of a cutscene or fly-through, a cutscene's start flags | the guest's level and table hash; the index in its own table; the kind matches the thing; at most 20 a second |
| EV_LOOK | either | character, a costume number (< 5) per character; scene or 0 | only indexes this file's own tables of five; every look is taken, the newest replacing the one before (`iNet::LookInbox`), since a look is state and the sender sends one only when it changes: a receiver back from a stall drains a whole backlog in one frame and must end on the newest. Looks past 8 a second (the sender sends at most 4) are only counted, with one log line every 10 s; the log lines about the partner's look and model are rationed (ten, then one a second), and the newest look is logged once the ration allows |

PLAYER_STATE (43 bytes) adds `model`: below 27 or 0xFF; the receiver only
looks it up in its own table of the game's 27 model names. Each event's
fields are parsed strictly and range-checked by `iNetProto` and are in the
fuzz loop; delivered looks also go through the receiver's inbox there
(`tssm_nettest`: 305 checks, with a backlog of 20 looks drained at once, and
the level signals, which the fuzz loop's delivered events also go through).

Game hooks, all `PLATFORM_PC` blocks that return at once with co-op off:

| File | Where | Call |
|---|---|---|
| `zGame.cpp` | `zGameUpdateMode`, between the level's load and start | `iCoopLevelStartBarrier` |
| `zPortal.cpp` | `zPortalEventCB`, eEventTeleportPlayer | `iCoopRefusePortal` |
| `zCutsceneMgr.cpp` | start event, end of play, the skip buttons | `iCoopShowCutsceneStart`, `iCoopShowCutsceneEnd`, `iCoopMaySkipShow` |
| `zCameraFly.cpp`, `zCamera.cpp` | eEventRun, `zCameraFlyStop`, the skip buttons; `zCameraFlyFinishPC` (the skip, for the guest) | `iCoopShowFlyStart`, `iCoopShowFlyStop`, `iCoopMaySkipShow` |
| `zSaveLoad.cpp` | `zSaveLoad_SaveLoop` (a co-op guest's save screen goes straight to state 11, back to play, with a notice), `zSaveLoad_SaveGame` (a save that gets there anyway); `zSaveLoad_PcTestSaveByHand` (new: `TSSM_TEST_SAVE`'s entry point, the next save screen saves into that slot) | `iCoopNoSave` |
| `zConfig.cpp` | `zConfig_getAlternateCostume` | `iCoopCostumeOverride` |
| `zPlayerBase.cpp` | `zPlayerLoadMultipleHIPs` | `iCoopExtraPlayerPacks` |
| `zEntPlayer.cpp` | `zEntPlayer_SpongeBobInit`, `zEntPlayer_PatrickInit` | `iCoopLocalModelInfo` |
| `zMenuSB.cpp` | (new) `zMenuSB_PcCostumeUnlocked` | read by the costume list |

The code is `iCoopFlow.cpp` (levels, shows, saving) and `iCoopLook.cpp`
(characters, costumes, the partner's models); `iCoopPuppet.cpp` draws the
model `iCoopLook.cpp` gives it.

### 7.8 Tests

`tools/coop_test.py`:

- `--variant levels`: both boot into BB01 (a Patty Wagon level), the guest's
  wagon a few steps beside the host's. The host takes the level's own exit
  (`TSSM_TEST_EVENT` sends `PORTAL_TO_DE01` its own event); the guest goes
  along; both start DE01 together and its fly-through plays on both; the
  guest presses skip (nothing happens), the host does (it ends on both).
  Costumes (`TSSM_TEST_COSTUMES=all`, `TSSM_TEST_COOP_LOOK`): the host's
  SpongeBob as Mermaid Man, the guest's SpongeBob as Caveman and Patrick as
  Goofy Goober; each loads the other's with DE01. The guest takes Patrick by
  itself, then taps LB (two SpongeBobs, different costumes), then the host
  does (Patrick). The host starts the level's flinger cutscene: it plays on
  both, the guest's skip does nothing, the host's ends it. The cutscene starts
  again by the level's own script, and the host leaves for DE02 (a slide)
  during it: the guest's copy ends, it goes along, and each draws the other's
  sled; there LB switches nothing. The guest's save folder stays empty.
- `--variant look`: BB02, facing each other: the guest takes Patrick by
  itself, then each taps LB in turn (two SpongeBobs, then each the other's
  character, then two Patricks); each choice is kept in config.ini. Then the
  guest holds LB with no costume unlocked in its save: nothing changes and no
  costume is written.
- `--variant persist`: BB02, both started from config.ini files an earlier
  session left (the run's own `CONFIG` text added to each copy's config.ini):
  the host's `[coop] character = patrick`, `costume_patrick = disco`,
  `costume_spongebob = mermaidman`, the guest's `costume_spongebob = caveman`
  with its character automatic. The host takes Patrick in Disco; the guest
  hears the host's look and stays SpongeBob, in Caveman (the case where a
  guest on auto once became Patrick too); each draws the other in an outfit
  BB02 has (the first level of a session); each holds LB and the next costume
  is kept in config.ini.
- `--variant save`: BB02: both save by hand (`TSSM_TEST_SAVE`, the save
  screen straight into the first slot). The host's is written; the guest's is
  refused with the game's failure prompt, its save folder stays empty, and
  after A (the prompt), B (the save screen) and START (the pause menu) it
  plays on.
- `--variant own-show`: DE01: after the opening the guest's game starts the
  level's flinger cutscene by itself (as its trigger would) while the host
  plays on: the host sends nothing, and the guest's skip is taken.
- `--variant replay-show`: DE01: the host's game starts the flinger cutscene
  (it plays on both) and the host skips it (it ends on both); later the
  guest's own game starts the same cutscene again by itself, about 100 frames
  after the host's end. That replay is the guest's own: its skip is taken, not
  refused for the host. Later the level's own script plays the cutscene again
  on the host, which flings the host's player off and defeats it; the host's
  game leaves the cutscene with its level reset and sends no end, and the
  guest's copy must end too (the host is in no show).
- `--variant look-flood`: as persist, but the guest's game stops for 15 s
  (`TSSM_TEST_STALL=1280:15`) while the host holds LB 12 times (each the next
  costume), so the guest gets more than 8 looks in one frame when it runs
  again. It must end with the host's newest look (the host's last "look
  sent" is the guest's last "the partner's look"), and the session stays up.
- `--variant title` (M4's review): BB02, facing each other; right after
  drawing the host, the guest's game leaves for the title menu
  (`TSSM_TEST_QUIT`, the game's own exit event, as the pause menu's quit).
  The partner's model goes with the level ("the partner's model goes with the
  level"), and the title, which draws its scene without co-op's frame, runs
  on for ten seconds to the guest's own exit.
- The journey (`--variant levels`) also has the guest walk into BB01's exit
  itself (`TSSM_TEST_EVENT`, the portal's own event) while the host is still
  there: not taken, and the host's exit then takes it along.
- With `--fight levels`, the stall variants: `stall-guest --stall-frame 1290`
  stops the guest's game for 5 s across the level change (the host waits for
  it at the level's start), `stall-host --stall-frame 3150` stops the host's
  for 5 s during the cutscene, `stall-guest --stall-frame 3060` the guest's
  (the host ends the cutscene meanwhile; the guest's copy ends once it runs
  again). Same-moment captures up to a second after a game's own hitch (a
  level load, a cutscene loading at once) are not compared, as after a test's
  stall. Their own rows: the stalled game stopped and told the other; the
  session stayed up (one join each, no disconnect, no timeout); for the
  stalls during the cutscene, that the stall fell inside it, that the other
  game waited and saw it run again, and the cutscene's end: a stalled host
  ends it only after it runs again (and only then does the guest's copy end),
  while for a stalled guest the host ends it during the stall and the guest's
  copy ends when the guest runs again.

Results (`scratch/coop_m4`; `ct/*.txt` and the frames):

- `--variant levels`: 43 of 43 on the final build, and in two runs of the
  build before it; with the 32-bit guest 43 of 43 (twice). Both games start
  DE01 and DE02 within 6 to 35 ms of each other (the host waits 40 to 100 ms
  for the guest's load). Frames looked at: the two Patty Wagons in BB01 on
  both screens; DE01's fly-through, the same picture on both at the same
  frame; the host's SpongeBob as Mermaid Man and the guest's Patrick as Goofy
  Goober, alike on both screens; two SpongeBobs (Mermaid Man and Caveman)
  side by side on both; the flinger cutscene, the same picture on both; two
  sleds on DE02's slide.
- `--variant look`: 27 of 27; with the 32-bit guest 27 of 27. Frames: a
  SpongeBob and a Patrick, two SpongeBobs, then two Patricks, alike on both
  screens.
- Stalls: the guest stopped for 5 s across the level change (`stall-guest
  --fight levels --stall-frame 1290`): 44 of 44 (twice; the host waited
  4,879-4,995 ms and both started DE01 8-31 ms apart). The host stopped for
  5 s during the cutscene (`stall-host --stall-frame 3150`): 43 of 43
  (twice). The guest stopped for 5 s during it (`stall-guest --stall-frame
  3060`): 42 of 42.
- The earlier milestones' runs on M4's builds: `--all` first 9 of 11, and two
  fixes came from it (the first M4 build left scripted "FM" platforms to each
  game, which took PT01's sliding pillars out of the shared world: undone; DE01
  netsim had one position 0.283 off once, then 24 of 24); on the next build
  10 of 11, the miss being TT01 follow, whose host process ended by itself in
  the middle of the run with exit code 0 and its log cut mid-line while the PC
  was busy (26 of 26 when run again on the final build). `combat` 26 of 26,
  `respawn` 25 of 25; `stall-guest` 5 s 29 of 29; `stall-host` 5 s 29 of 29
  (once 27 of 29: the robot was defeated exactly at a same-moment capture);
  `follow` 26 of 26; `stay` 24 of 24 (the guest with following off tells the
  host it stays, so the host does not wait for it).
- `tssm_nettest` 294 of 294; `regress --quick` 20 of 20 on x64 and x86 on the
  final build (one run in between failed 17 of 20 on frame comparisons, on x64
  and x86 alike, with no single-player code changed; the next passed); the
  GameCube build's main.dol sha1 is f772db7f38b9b55e27169822ed17184fa2dc2574.

Results of the fix round (after a tester's review; scratch `coop/m4/fix1`,
`ct/*.txt` and the frames), on the final builds:

- The tester's case of a host with `[coop] character = patrick` and a guest
  on automatic (`--variant persist`): 27 of 27, also with the 32-bit guest.
  The guest heard the host's Patrick and stayed SpongeBob, in Caveman; the
  host plays Patrick in Disco; each draws the other in an outfit BB02 has, and
  the guest's Co-op tab says "Host's costume shows here from the next level"
  (frames looked at). Each LB hold stepped to the next costume and wrote it.
- `--variant look`: 28 of 28 (twice; and with the 32-bit guest), the last row
  being the guest's LB hold with no costume unlocked: "no costumes for Patrick
  are unlocked in your save", nothing written.
- `--variant save`: 25 of 25 (twice). The host's save by hand is written; the
  guest's save screen closes the frame after it opened (frame 1301), its save
  folder stays empty, and its HUD shows the notice with the host in view
  (frame looked at).
- `--variant own-show`: 22 of 22 (three runs; the first, 19 of 22, found
  that while the guest's game plays a show of its own it poses nothing, so the
  host's things hold still on it for that long: the moments from the show's
  start to a second after its end are now not compared, as after a stall).
  The host sent nothing and the guest's skip was taken.
- `--variant levels`: 44 of 44 (and with the 32-bit guest): the guest's own
  walk into BB01's exit is not taken; DE01's opening fly-through is the
  host's on the guest ("one already plays here", then the guest's skip is
  refused); the flinger cutscene likewise. Its stall variants: the guest
  stopped across the level change 45 of 45, the host during the cutscene 44
  of 44, the guest during it 43 of 43.
- The stall-host flake in DE01 (`--variant stall-host --scene DE01`, about 1
  run in 3 failing "everything the guest drew is where the host had it" with
  the robot 0.27-0.39 off): its cause was the guest's sliding, not a clock.
  The robot stood still, changed only its animation (a wind-up) about 300 ms
  before it lunged, and the guest slid it from that sample, 300 ms back,
  towards the first moving one, so it moved early (ahead of the host) at the
  lunge's start; the 400 ms rule for holding a still thing (5.5) did not cover
  that. With the hold rule of 5.5: 6 of 6 runs, worst 0.002 units, and the
  guest's drawn moment matches the host's (0 ms) before and after the stall.
  `--stall-all` (DE01: host and guest, 1, 5, 20 and 65 s): 8 of 8.
- `--all` 11 of 11; `combat` 26 of 26, `respawn` 25 of 25; `tssm_nettest`
  294 of 294 (no protocol change); `regress --quick` 20 of 20 on x64 and x86;
  the GameCube build's main.dol sha1 is f772db7f38b9b55e27169822ed17184fa2dc2574
  (zSaveLoad.cpp's changes are `PLATFORM_PC` only).

Results of the second fix round (a tester's review; scratch `coop/m4/fix2`,
runs and frames in `scratch/coop_m4/fix2`):

- **The newest look was dropped** after a stall (the receiver took 8 looks a
  second and dropped the rest, and the sender does not send again). Now every
  look is taken (7.4, 7.7). `--variant look-flood`: 26 of 26 on x64 and
  with the 32-bit guest (a first x64 run missed two rows of the test's own,
  which expected the guest to switch character as in the plain runs); the host sent 9 and 12 looks during the guest's
  15 s stop, and the guest ended on the host's last ("Patrick, costumes 1 3")
  where the build before ended on "1 4", as the tester saw. The guest's Co-op
  tab, captured soon after it ran again, reads "Host's costumes: SpongeBob
  Mermaid Man, Patrick Caveman" (frame looked at).
- **A replay of a show the host had played** could not be skipped by the
  guest (the reviewer's reading). The guest already forgot the host's show
  when it ended locally; it now also forgets it when the host's end comes.
  `--variant replay-show`: the guest's own replay was skipped (25 of 25 with
  the 32-bit guest and, with the longer run, on x64; a first x64 run, 24 of
  25, ended before the host's replay of the next point did).
- **Found by that test: a host's show that ended without its end.** DE01's
  level script plays the flinger cutscene again on the host, which flings the
  host's player off and defeats it; the level reset ends the cutscene past
  the hook that sends the end, and the guest's copy played on with no skip
  for the guest. Now it ends a second after the host's fresh state says it
  is in no show (7.3). Seen ending on the guest in both replay-show runs
  above.
- **The chase check** (`--stall-all`'s flake) passes on any targeting enemy
  that closes in or hits the guest; on the tester's two failing logs it now
  passes on robot 126, which hit the guest.
- **DE01 netsim's 0.570**: the guest slid the robot from its lunge to where
  its death put it (under 2 units, slowly enough to pass for a step). The
  guest no longer slides across a death, break, show or hide (5.5); the test
  leaves a thing out of a same-moment capture in the host's next sample after
  a jump, and treats a thing's first sample after a gap in the host's log as
  a possible jump (a 1290 stall run failed once on an enemy whose patrol
  started over while the host was not logging it).
- **The levels stall variants' own rows** (7.8): `stall-host --stall-frame
  3150` 49 of 49, `stall-guest --stall-frame 3060` 49 of 49, `stall-guest
  --stall-frame 1290` 47 of 47.
- Also on the final build: `--all` 11 of 11; `--stall-all` 8 of 8; `levels`
  44 of 44 on x64 and with the 32-bit guest (an earlier x64 run missed three rows because the
  guest's game booted 150 frames behind the host's instead of about 50, so
  its scripted presses came after the host's: the journey's script is in
  frames); `own-show` 22 of 22 (twice), `persist` 27 of 27, `look` 28 of 28,
  `save` 25 of 25, `combat` 26 of 26, `respawn` 25 of 25; `tssm_nettest` 299
  of 299 on x64 and x86; the GameCube build has nothing to rebuild and its
  main.dol sha1 is f772db7f38b9b55e27169822ed17184fa2dc2574.
- `regress --quick`: 17 of 20, the three frame rows (x64 7 of 12 frames, x86
  7 of 12, x64 against x86 8 of 12), as in the tester's runs of the build
  before. Every other row passes. Both runs logged "restarting the audio
  devices (a playback device was removed)" two and three times (a playback
  device was coming and going on the PC), and the game's timing moves with
  each restart, so the frames are of slightly different moments (the same
  scene, the car turned a little). The last clean 20 of 20 (20:59 the day
  before) had none. No single-player code changed in this round; a run on a
  quiet machine is still owed.
- **The freeze when a playback device goes during a movie** is the port's,
  not co-op's (iAudioSDL.cpp's restart, also on port/pc). It is being fixed
  on port/fix11.audio; co-op takes the fix when it reaches port/pc.

After the security review (2026-10-31; scratch `coop/m4/review`, runs in
`scratch/coop_m4/review`). Every line M4 added was read
for the guest's claims the host acts on, state-machine abuse, amplification
and denial of service. The new events are parsed strictly and range-checked,
each only from its own side; nothing from the network indexes memory
unchecked (show indexes against this level's own table and its hash, looks
and models against this file's own tables, a level against the game's own
world table); EV_SHOW and EV_LEVEL are rate-limited where they start
anything; no new event makes the receiver send anything back, so there is no
amplification; the partner's models are at most six per level and its
packs at most two. Found and fixed:

- **The title menu drew the last level's partner** (a use after free). The
  partner's model is built from the level's memory; the title menu draws its
  scene, and with it co-op's partner hook, without co-op's frame, which is
  what picks the model. A player who left a level for the title (the pause
  menu's quit, or a game over) while the partner was in view had the freed
  model drawn. Now it is dropped at `zSceneExit` (`iCoopPuppetSceneExit`,
  with the name tag). `--variant title` (new, with `TSSM_TEST_QUIT`): the
  build without the fix crashed at the title (an access violation; its
  stack, read against the fixed build's symbols, runs from `zMenuLoop`
  through `iCoopRenderPartner` into the animation table); with it, 10 of 10 on x64 and with the 32-bit guest, and the
  guest's frames show the host beside it, then the title screen.
- **A guest that followed from elsewhere waited 10 s at the load.** The host
  sent EV_GO only when it had waited for the guest (the guest was in its
  level when it left), but the guest's game follows every EV_LEVEL and then
  waits for EV_GO. The host now sends EV_GO at once when it did not wait.
  And an EV_GO from an earlier visit to a level no longer starts a later
  trip there early: an EV_LEVEL to that level forgets it
  (`iNet::LevelSignals`, in `tssm_nettest` and its fuzz loop: 305 checks).
- The "host left during a show" log line was once per process; now once per
  EV_LEVEL.

Accepted (by design, bounded): a guest that never says it has loaded holds
the host's level start for 10 s at each level change; a peer's chosen
costumes make the other load at most two more costume packs with a level
(the PC's 64 MB arena has the room); the host's EV_SHOW can start any of the
level's own cutscenes on the guest, at most 20 a second, as its own game
would. Not changed, for a later round: a host's cutscene that starts while
the guest's pause menu is open starts under it (the game itself never starts
one during a pause); no test covers it.

Results on the review build: `title` 10 of 10 (x64, and the 32-bit guest);
`levels` 44 of 44 (x64, and the 32-bit guest); `stall-guest --fight levels
--stall-frame 1290` 47 of 47 (also with an 8 s stall: 47 of 47, the host
waited 8052 ms); `stall-host --stall-frame 3150` 49 of 49; `replay-show` 25
of 25; `look` 28 of 28; DE01 `normal` 23 of 23; `tssm_nettest` 305 of 305
on x64 and x86. `regress --quick`: 16 of 20; the x64 boot run froze when a
playback device was removed during the story movie (the port's audio freeze
above, with SDL's "mutex not owned by this thread"), so its frames were not
captured, and the x86 run's frames moved with another device restart. Every
test row passes. The GameCube build has nothing to rebuild (no
GameCube-compiled file changed); main.dol sha1
f772db7f38b9b55e27169822ed17184fa2dc2574.

### 7.9 What M4 delivered, and its limits

Delivered as above. What the players will notice that is not shared yet:

- **A new costume is worn from the next level**, not at once (7.4), and **the
  first level of every session shows the partner's costume wrong**: until the
  next level loads, each game draws the partner in an outfit of the same
  character that level has, so the two screens can disagree about costumes
  there (7.5; the Co-op tab says so).
- **A guest's save screen just closes** with a co-op notice (7.6). The guest
  cannot keep a save of its own during a session; its own save stays as it
  was before. (Since protocol 9 a guest can also join from its title with no
  save at all: Join level, 15.6.)
- **Triggers, buttons, tasks and the level's scripts are each game's own.**
  (Since protocol 9 every level the guest loads starts from the host's level
  block, so what the host's progress switched before the load is switched on
  the guest too: 15.2; and what the host's game switches while both play is
  switched on the guest's too: 15.4. A button the guest presses is pressed
  on the host's game too: 15.5. A trigger the guest walks into and a plate it
  stands on are still its own: 15.10.)
  Each game runs its own copy of the level's scripts. Up to protocol 8 a
  door the host's trigger opened opened on the guest only when the guest's
  own trigger or a shared cutscene's ending opened it; since protocol 9 the
  door's switches and collision come from the host's game (15.4). The
  host's progress (and its save) is what counts. A script of the guest's
  own can also move a platform the host owns for a frame before the host's next snapshot puts it back (seen with
  BB01's scripted platforms; the journey test lists it for BB01).
- **The guest cannot ask to leave a level**; the host's exit takes both.
- **Talk boxes are each player's own** (7.3).
- **A show only the guest's game plays** (its own trigger's cutscene) stops
  the guest's game as in single-player: the host's things hold still on the
  guest's screen until it ends (or is skipped).
- **Bosses**: both play the boss level's character, but each game runs its
  own boss fight for its own player (a boss is not one of the shared
  enemies), and when the host's fight ends the level the guest goes along by
  the host's exit. No boss level was run in a test.
- **Spongeball** hides the partner (a ball is not a plain model).
- The barrier's wait shows the loading screen a little longer, without a
  "waiting" line (the HUD is not drawn there; the log says it).
- Not tested yet: two PCs, a LAN, the internet through a forwarded port.

---

## 8. M5 in detail

### 8.1 Scope

M5 makes co-op pleasant and robust for two players over the internet, and
checks the whole of M2-M5 once more before the players get it.

In (as built):

- **Joining** (8.2): every refusal and failure says what went wrong and what
  to check, in the Co-op tab and in plain-language guides
  (`docs/HOSTING.txt`, `docs/JOINING.txt`; every build copies both beside
  `tssm.exe`, so `bin\` from `tools\pcbuild.bat` carries them), and both tabs
  show a co-op version code the two players can compare (each game also logs
  it, "coop: co-op version CODE", when it hosts or joins).
- **A dropped connection** (8.3): a guest whose session is lost joins again by
  itself for up to a minute, back into the host's level; the host lets a
  guest that comes back from a new address (or a restarted game) in again
  without waiting for the old session to time out.
- **The connection on screen** (8.4): a quality dot and the ping at the top
  right, the loss and quality in the tab, "no word from NAME" when nothing
  comes for 2 seconds; the name tag and Kick as before.
- **Settings kept** in `config.ini` (8.5): the name, port and address from the
  last host or join, and the two new switches.
- **32-bit and 64-bit together** (8.6), **performance with both players**
  (8.7), the **tests** (8.8), **Android** (8.9, a note only) and the **final
  security review** of M2-M5 (8.10).

Out: Android and Switch co-op; UPnP (the "ask my router" button stays a
plan: the guide explains forwarding by hand instead); partner health on the
HUD, an arrow to an off-screen partner (the name tag already sits at the
picture's edge on the partner's side), emotes; hit rewind; reconnecting the
host (a host that goes away ends the session: its game owns the world and the
join code). M5 adds no message to the protocol (it stays version 5): joining
again is the ordinary handshake. (Version 6 is the 0.9 base, with the same
messages: 8.12.)

### 8.2 Joining: what each player sees

The guest's Co-op tab shows the status (Connecting, Checking the password,
Connected, or a reason in red, with **Try again** and **Back**). The reasons,
constant text (`iNetProto.cpp`'s `reject_text`, `iCoop.cpp`):

| Case | The guest's tab says |
|---|---|
| Wrong join code or password | wrong join code or password. Check it with the host: their Co-op tab shows the join code (it changes when they make a new one) |
| Another version (protocol or build ID) | the host's game is a different version of the port. Both players need the same release: the "co-op version" at the bottom of both Co-op tabs must be the same |
| Other game files or mods | your game files differ from the host's. Both players need the same release and region of the game, and the same mods turned on (or none) |
| A full game | the host's game already has a player (co-op is for two) |
| Blocked (wrong passwords, or kicked) | this address was blocked by the host (too many wrong passwords, or the host removed you). Wait a minute and try again, or ask the host |
| The host refusing joins for a minute | the host is refusing joins for a minute (too many wrong passwords). Try again in a minute |
| Nothing comes back within 10 s | no answer from the host. Check that the address is the host's public address with the port it hosts on, that the host is hosting right now, that the host's router forwards that UDP port to the host's PC, and that the host allowed the game through Windows Firewall |
| Kicked while playing | the host removed you from the game |

The **co-op version** at the bottom of the Co-op tab is the first 8 hex digits
of the build ID the handshake compares (2.5), so two players can see at a
glance whether their builds will play together. The guides walk through the
same cases from each side.

### 8.3 A dropped connection, and joining again

What a drop looks like, from the first second:

- **Up to 1.5 s** without a packet: nothing shows (the puppet is drawn 100 ms
  back and the snapshots ride out short gaps).
- **From 1.5 s** without anything at all from the partner (not a stall it
  reported, 5.11: its I/O thread would still be talking): the connection is
  *interrupted*. Each game logs it, the quality dot turns red and says "no
  signal", and from 2 s the HUD says "Co-op: no word from NAME for N s
  (connection interrupted)...". The partner is hidden after 3 s and the
  guest's world goes back to its own after 3 s, as before (4.2, 5.5).
- **When packets come again** within the session timeout (10 s), the session
  simply goes on: "the other player is heard again" (logged), and the guest
  shows the host's newest snapshot at once, as after a stall (5.11).
- **At 10 s** both sides end the session (`END_TIMEOUT`). The host keeps
  hosting with the same join code ("the connection was lost; the other player
  can join again"). The guest, unless `[coop] reconnect` is off, **joins again
  by itself** for up to 60 seconds (`kRejoinFor`): the HUD and the tab say
  "the connection was lost; joining the host's game again (N s left)".

Joining again (`iCoop.cpp`, `IoRejoin`):

- It is the ordinary handshake, with the same address, password and name and
  the same socket (so a home router keeps the same mapping). Each attempt
  lasts at most 10 s; a failed one is followed by the next a quarter of a
  second later. The derived key is cached for the host's salt, so an attempt
  costs no PBKDF2.
- A host that has not noticed the loss yet answers FULL, and one refusing
  joins for a moment BUSY: the guest asks again a second later. Any other
  refusal (a new join code: the host's game was restarted; another version)
  ends it, with that reason. So do a kick, a goodbye, Leave, the guest's own
  stall past the limit, and the minute running out ("the connection was lost,
  and joining again did not work within a minute").
- To be able to join again, the guest's I/O thread keeps the join's password
  in memory until the join ends (Leave, a refusal, a goodbye, a kick, the
  minute); it is zeroed then. It is never written anywhere.
- Once in, it is a new session: the epoch changes, so both games start their
  picture of the partner, the shared world and the looks afresh (as at a first
  join). The guest is in the host's level already, so it neither follows nor
  is placed; if the host changed level meanwhile, following (5.6) takes it
  there and places it beside the host. The host's save is never touched by a
  guest's join, and the guest's game does not save while joined (7.6). The
  time it spends joining again counts as joined for its save: that game has not
  left the session, and its save stays as it was until the join ends.

**The host takes back a silent guest's place** (`iNetSession.cpp`,
`kReplaceSilence`). When the guest's game is restarted, or its address
changes (another network, a router's new mapping), its old session would hold
the one slot until it times out, and the new join would get FULL for up to
10 s. So a join whose AUTH proves the password **replaces** a session that has
had nothing at all for 3 seconds. A guest that is only stalled keeps its slot
(its I/O thread sends STALL four times a second), a wrong password replaces
nothing (and counts as one), and while the session is heard from a second
join is still FULL. The old address's packets are then dropped as any
non-partner's. On the host this shows as "the other player joined again" (a
new session, a new epoch). A copy of an AUTH the host has already let in (a late
duplicate, or a replay by someone on the path: traffic is not encrypted, and the
copy passes the cookie and the proof for up to 20 s) is dropped: it replaces
nothing and starts nothing. A real new join always has a new nonce.

**A first join that meets the old session** (M5 fix round). A guest whose
game was restarted can start so fast that its first join reaches the host
less than 3 s after its old session went silent: the host answers FULL, as
it must while that session might still be heard. A first join refused as
FULL is therefore asked again each second for 6 seconds from the Join
(`kFirstFullFor`, `Io::firstFullUntil`), with "the host's game has a player;
asking again in a second" in the log and "Connecting..." in the tab; then the
host has let the silent session go and the join gets in. A game that really
is full gives the FULL refusal after those 6 seconds. Only a first join does
this (never connected in this join); joining again after a lost session
already asks again after FULL for its minute.

Not done: a host that drops does not come back by itself (its game is the
world; the guest's game gives up after its minute, and the host hosts again
and sends a new code).

### 8.4 The connection on screen, the name tag and Kick

- **The quality dot** (top right of the picture while connected, `[coop]
  quality`, hidden while the overlay is open): green **good** (ping under
  120 ms and under 3% lost), yellow **fair** (under 250 ms and under 10%), red
  **poor**, or red "no signal" (interrupted, 8.3), with the ping in ms.
- **The loss**: in, the share of the partner's last 56 packets this side never
  got (the replay window, the newest 8 left out, as they may still be on their
  way); out, the share of this side's 32 packets before the newest the
  partner acknowledged that it says it did not get (its `ack_bits`). Both
  come from authenticated headers only (`session_loss_in`,
  `session_loss_out`). The traffic log line (`TSSM_COOP_LOG`) adds the ping,
  both losses and the quality.
- **The Co-op tab's partner table**: name, ping, a **Connection** row (the
  quality in words, the loss both ways, and "nothing heard for N s" while
  interrupted), what they play, their level.
- **The name tag** (M1): the partner's name above their head, at the edge of
  the picture on their side when off screen.
- **Kick** (M1): ends the session with DC_KICKED and blocks the address until
  hosting stops; the guest's tab says "the host removed you from the game",
  and the guest does not join again by itself.

### 8.5 Settings kept in config.ini

| Key | Written when | Default |
|---|---|---|
| `[coop] name` | Start hosting or Join (with a valid name) | (empty: Player) |
| `[coop] port` | Start hosting | 2171 |
| `[coop] address` | a join from the tab, once its session is up (14.2) | (empty) |
| `[coop] nametag`, `follow` | the tab's switches (M1, M2) | on |
| `[coop] reconnect` | the tab's "join again by itself" switch (M5) | on |
| `[coop] quality` | the tab's "connection quality on screen" switch (M5) | on |
| `[coop] character`, `costume_spongebob`, `costume_patrick` | Customize, LB (M4) | auto, game, game |

The password and join code are never written. `[coop] mode` is not written
by the tab (a game that starts hosting by itself is a choice for config.ini
only). `TSSM_COOP_RECONNECT=0|1` overrides `[coop] reconnect` for tests.
`tools/coop_test.py --variant tab` (8.8) checks every row above but the M4
ones (the `persist` and `look` variants check those) through the tab's own
code.

### 8.6 32-bit and 64-bit together

Nothing is sent as a raw struct (9, rule 2), and the build ID is the commit
both builds were configured from, so a 32-bit and a 64-bit build of the same
release play together. Both widths are tested against each other (8.8) with
both builds configured from the same commit (a build configured from an older
commit has another build ID and is refused as another version, which is the
intended behaviour).

### 8.7 Performance with both players

`TSSM_COOP_LOG` adds a line every 5 seconds with co-op's own cost per frame
(`iCoopCostScope`, `iCoopWorldInternal.h`): the frame's work (`iCoopFrame`:
the state out, the samples in, the shared world, the flow, the looks),
drawing the partner, the guest's posing of the host's things (in the
entities' own update loop) and the host's stand-ins, as mean and worst per
frame, with the frame time. The scopes are opened only after each hook's
"co-op is off" return, so single-player pays nothing. Results are in 8.11.

### 8.8 Tests

`tssm_nettest` adds `[5b]` (M5): a silent session replaced by a new join that
proves the password, not by a wrong password and not while the guest is heard
from; the old address's packets dropped afterwards; a join again from the
same address after both sides timed out; a kicked guest blocked; the loss
figures; each refusal in words (constant text, no format characters).

`tools/coop_test.py`:

- `--variant wrong-password|wrong-version|wrong-files|no-answer` (and
  `--join-all`, which adds `kick`): the guest is refused (a build ID or
  game-files hash made to differ by `TSSM_TEST_COOP_BUILD_SALT` /
  `TSSM_TEST_COOP_ASSET_SALT`; for no-answer, a port nobody hosts on), its log
  and its Co-op tab (captured) give the reason in words, no session or world
  appears on either side, and the guest does not try again by itself.
- `--variant kick`: the host kicks the guest once both are in view
  (`TSSM_TEST_COOP_KICK`); the guest is told why, its world goes back to its
  own, and it does not join again by itself.
- `--variant blackout --stall S` (and `--blackout-all`: 5 and 15 s), DE01: the
  guest's I/O thread drops everything in and out for S seconds
  (`TSSM_TEST_BLACKOUT`, a pulled cable). Under 10 s: one join each, both log
  the interruption and hearing the other again, the host's HUD (captured)
  says "no word from Guest". From 10 s: both time out, the guest joins again
  by itself within 2.5 s of the cable coming back, stays in DE01 (no
  following, no placing), the host's world is shown again; the guest's HUD
  (captured mid-way) says it is joining again. Both: same-moment captures
  four times a second agree (each thing within 0.25 units) outside the cut
  and the time after it, and are back in step within 1 s after a short cut
  and 3 s after a join again; nothing happens twice.
- `--variant normal` and `netsim` check the quality the guest reports: good
  on one PC, fair through 80 ms (+20 ms) and 5% loss each way.
- `--variant blackout --stall 15 --hitch [FRAME:]SEC` (M5 fix round; in
  `--blackout-all` as 15 s with a 1.3 s hitch): the guest's own game thread
  also stops for SEC seconds (`TSSM_TEST_STALL`, 250 frames into the cut by
  default) while the cable is out. The guest must not go back to posing the
  host's frozen world after it: one stop and one start of posing in all
  (5.11, what arrived before a stall ages through it).
- `--variant tab` (M5 fix round), BB02: both games start with co-op off and
  do everything through the Co-op tab's own code (`TSSM_TEST_COOP_TAB`,
  `iGuiCoopTest`: the fields typed, the buttons and switches pressed, with
  the overlay open or not). The host types a name, a port and a password and
  presses Host; the guest types a name, the address and a wrong password and
  presses Join, is refused, types the right one and presses Try again (shown
  only where the tab shows it) and joins. Then each switches its options
  off. Checks: the refusal and the join in that order, the same co-op version
  logged by both, each name known to the other, `[coop]` in each config.ini
  (name, port or address, the switches), and no password in either
  config.ini or log.
- `tools/coop_restart_test.py [--gap S]`: the guest's game is killed (no
  goodbye) and started again S seconds later (4 by default); the host must
  let the new join take the silent session's place before its timeout, and
  the shared world must come back (same-moment captures). With `--gap 0` the
  new join meets the old session within 3 s of its silence and must ask again
  after FULL (8.3). With `--third` nobody is killed: a third copy joins with
  the right password while the guest plays. It asks for its 6 seconds, is told
  the game is full (its tab is captured), and the two players' session never
  notices.

### 8.9 Android

Out of scope in M5: co-op was built and tested on Windows only. An earlier
version of this section said the network code compiled for Android with the
NDK. It did not for the APK: its random source used `getrandom`, which
Android has only from API 28, and the APK's minimum is API 24. Protocol 8
(14.1) uses `arc4random_buf` there, and the co-op files then compile for
both of the APK's ABIs at API 24. The Android app (branch `port/android`)
still declares no network permission: co-op on the phone needs
`<uses-permission android:name="android.permission.INTERNET" />` in its
manifest, a Co-op tab for touch, and its sockets handled while the app is in
the background. That was a separate co-op app, beside the normal one (14);
since 0.9.9 co-op is in the normal app (14.4).

### 8.10 Security review of M2-M5

Checked once more before the players get it, against section 9's rules, over
everything M2-M5 added (2026-10-31):

- **Parsing** (rules 2-4, 13): every message M2-M4 added (SNAPSHOT,
  SNAP_ACK, STALL, EVENT with its kinds, REL_ACK, PICKUPS, the M4 events) is
  read field by field with the bounded reader; every count is checked against
  its constant before its loop (snapshot entries, events 1-8, names 1-16),
  and each kind is accepted only from its own side. M5 adds no message: a
  join again is the ordinary handshake.
- **Network values that index memory** (rule 14), each site read again: net
  IDs index the thing table, the hit timers and the snapshot scratch only
  after the level, the table hash and the count match; pickup IDs are checked
  against the pickup table, show indexes against the show table (and the kind
  against the thing); a model number is below 27, a costume number below 5;
  animation IDs are looked up, never used as indexes; a scene must be a level
  of the game's own world table before the loader sees it.
- **The host decides** (rule 15): hits, pickups and level changes from the
  guest are claims with their distance, state and rate checks (6.2, 6.5,
  7.2); the guest applies the host's damage with its own rules, at most 10 a
  second.
- **M5's own additions**: replacing a silent guest needs a cookie from the
  address and the password proof, and 3 s of total silence from the old
  session; a wrong password replaces nothing and counts as one. The loss
  figures read only authenticated header fields, and an acknowledgement only
  of packets this side sent. Joining again keeps the password in the I/O
  thread's memory only for the join (zeroed when it ends), tries for one
  minute at most, at the handshake's own pace (the host's per-address limit
  of 4 a second still applies), and never after a kick, a goodbye or a
  refusal other than FULL or BUSY. The test hooks (`TSSM_TEST_BLACKOUT`,
  `TSSM_TEST_COOP_KICK`, the two salts) are read from the environment only.
  The new texts are constants; the partner's name is still the only network
  string, drawn as an argument, never as a format. `config.ini` gets only
  what the player typed (the name and address fields filter their
  characters), never a password.
- **Sanitizers and fuzzing** (rule 18): `tssm_nettest` built with ASan and
  UBSan found one out-of-bounds write, in the test itself (a helper copied a
  ninth event into an array of eight while testing that the encoder refuses
  nine; fixed); the game's network code was clean, 343 of 343. The libFuzzer
  target ran 16.4 million inputs in 181 s from the nettest seeds and M2's
  corpus with no finding.

**The last review** (2026-11-06, after the fix round and the merge of the audio
work), over everything since M4's review, the guest's claims and the hooks they
reach read again. M5 still adds no message. What it found and fixed:

- A copy of an accepted AUTH could replace a silent guest, or start a session
  nobody was behind, while its cookie was good (someone on the path, or a late
  duplicate). The host now keeps the nonces of the last 8 joins it let in and
  drops a copy (`Host::auth_used`, nettest [5b]; a resend before the session is
  confirmed still gets its WELCOME).
- A guest's game could write its save in the minute it was joining again:
  `iCoopNoAutoSave` looked at "connected" only. Joining again now counts as
  joined, from the moment the session is lost (`coop_test.py --variant blackout`
  asks for autosaves in that minute; the unfixed build wrote one).
- A session that ended before the guest's status saw it up (a welcome and a
  goodbye in one batch, which a hostile host can send) left the tab on "Checking
  the password..." with the socket closed. It now says the session ended and
  offers Try again. The same for a retry after FULL that could not start.
- On a replacement the new player's name is logged too (it need not be the same
  player).

Read and found sound: replacing a session (needs the cookie, the proof and 3 s
of total silence); the join-again loop (one minute, at the handshake's pace,
FULL and BUSY only); the password's lifetime; the loss figures; the partner's
parts (`iCoopLookPartsFor`: model checked, the accessor checks its index, bits
past the chain kept and only ever tested below the part count); the guest's
hits, pickups and level signals (6.2, 6.5, 7.2); snapshots go only to the
address that proved the password; the partner's models are built at most once
each per level; the HUD's lines stay within their array; the texts are constants
and the name is an argument. The test hooks are read from the environment only.
Sanitizers and fuzzing on the fixed code: `tssm_nettest` 362 of 362 with ASan and
UBSan, no report; libFuzzer 9.2 million inputs in 91 s, no finding.

Accepted, as documented: traffic is authenticated, not encrypted (11); a
second person who has the join code can take a guest's place after 3 s of
that guest's silence (the code is the key; a host who suspects it stops and
hosts again for a new one); a hostile host can keep a guest trying to join
again for its one minute.

### 8.11 What M5 delivered, and its limits

Delivered as above. The last full pass is at the end of this section
("The last pass"). The first results (2026-10-31; runs in the scratch folder
`coop_m5/ct`, x64 Debug builds unless named, both widths configured from the
same commit):

- `tssm_nettest`: 343 of 343 on x64 and x86 (38 new in `[5b]`); with ASan
  and UBSan, 343 of 343 after the test's own fix; libFuzzer 16.4 million
  inputs, no finding.
- **Joining**: wrong-password 9/9, wrong-version 8/8, wrong-files 8/8,
  no-answer 9/9, kick 10/10. Each guest's Co-op tab (captured) shows the
  reason in words; the first no-answer capture showed the long text cut at
  160 characters, so the status's reason holds 320 now.
- **Drops**: a 5 s cut 29/29 (the session rode it out, both logged the
  interruption, the host's HUD said "no word from Guest", back in step 6 ms
  after); a 15 s cut 29/29 (both timed out at 10 s; the guest joined again
  16 ms after the cut ended, 5.0 s after the session was lost, stayed in
  DE01 without following or placing, the host's world shown again after
  206 ms, in step 338 ms after; the guest's HUD said it was joining again);
  the same with the 32-bit guest 29/29.
- **Quality**: BB02 22/22 says good (ping 0 ms on one PC); netsim 23/23 says
  fair (ping 178-185 ms, 1-7% lost, as 80 ms + 20 ms and 5% each way should
  give); the tab shows "fair (lost: 7% coming in, 0% going out)" and the
  HUD a yellow dot with 187 ms.
- **Normal and fights**: DE01 24/24, TT01 23/23, combat 26/26.
- **The user's requirements, once more**: stall tolerance, `--stall-all`
  8/8 (host and guest at 1, 5, 20 s; past the limit at 65 s both say why and
  nobody times out); a real window drag, drag-guest 5 s 27/27 and drag-host
  5 s 27/27 (the host's HUD: "waiting for Guest's game (3 s)", its quality
  dot still green, since the held game's I/O thread keeps talking);
  character choice, `look` 28/28 (two SpongeBobs, each the other's, two
  Patricks); customization, `persist` 27/27 and `levels` 44/44 (different
  costumes on each side, two SpongeBobs in different costumes, each loading
  the other's outfit with DE01, the slide); the same journey with the 32-bit
  guest 44/44.
- **32-bit and 64-bit**: 32-bit guest with a 64-bit host: BB02 22/22, TT01
  23/23, levels 44/44, the 15 s cut 29/29; 32-bit host with a 64-bit guest:
  DE01 24/24. (A first BB02 run with the 32-bit guest was 21/22: one
  same-moment capture of a fast mover taken 11 ms apart on the two copies
  was 0.285 units off, while every position the guest drew matched the host's
  within 0.001; the rerun passed.)
- **Performance** (two copies on one PC, Debug builds, `TSSM_COOP_LOG`'s
  cost line): both games held 60 frames a second (16.7 ms a frame, vsync)
  in TT01 (538 shared things) and DE01. Co-op's own work on the host:
  0.4-0.9 ms a frame (worst frames 2-4 ms), with 0.03 ms for the stand-ins;
  on the guest 0.25-0.4 ms plus 0.5-0.8 ms posing the host's things (which
  replaces those things' own update there), and 0.03-0.1 ms drawing the
  partner. The partner's first draw in a level costs up to 16 ms once (its
  model reaches the GPU). An optimised build was not measured.
- `regress --quick` on 2026-10-31 failed its frame rows in all four runs
  (5-9 of 12 frames) with every unit test passing: Windows removed an audio
  device 2-5 times in each run, which moved the frames in time, and unchanged
  builds of other work failed the same way that day. It passes on a quiet PC
  (below).
- GameCube: no file the GameCube build compiles changed in M5; `ninja` has
  no work to do and `main.dol` sha1 is
  `f772db7f38b9b55e27169822ed17184fa2dc2574`.

Seen in the first runs and not co-op's: a copy whose Direct3D 9 device would
not open at start (`coop_test.py` now names it in its exit row: the PC's, run
again), and games that stopped in an SDL assertion during the boot movie right
after Windows removed an audio device (fixed by the movie-audio work merged
from `port/fix11.audio`).

**The last pass** (2026-11-06, after the fix round, with `port/fix11.audio`
merged; commit 8edf7b1, both widths configured from it; scratch folder
`coop_m5/r4`). No audio device was removed in these runs. Direct3D 9 lost its
device in some of the games (21 of 195 copies, with other work running on the
PC meanwhile); those games stopped about a second and went on:

- `regress --quick`: 20 of 20 rows, both widths: frames against the references
  12/12 on x64 and x86, x64 against x86 12/12, `tssm_nettest` 343 of 343 on each.
- GameCube: `ninja` has no work to do, `main.dol` sha1
  `f772db7f38b9b55e27169822ed17184fa2dc2574`. `iNet*` has not changed since the
  sanitizer and fuzz runs (8.10).
- **Joining**: wrong-password 9/9, wrong-version 8/8, wrong-files 8/8,
  no-answer 9/9, kick 10/10; `--variant tab` 13/13 (the tab's own fields,
  buttons and switches: the wrong password refused, Try again joins, the names
  known, `[coop]` kept in each config.ini, no password in any file, the same
  co-op version logged by both); a third copy against a full game 15/15 (asks
  for 6 s, then "the host's game already has a player" in its tab, the two
  players' session undisturbed).
- **Drops**: a 5 s cut 29/29, a 15 s cut 29/29 (joined again 5.2 s after the
  session was lost, in step 425 ms after), the 15 s cut with a 1.3 s stop of the
  guest's own game during it 30/30 (the guest does not go back to the host's
  frozen world; the same stop failed before the fix). A guest killed and
  started again: 15/15 after 4 s, 15/15 at once (asks again after FULL).
- **The matrix** (`--all`): BB02 22/22, DE01 24/24, TT01 23/23, PT01 23/23;
  netsim BB02 23/23, DE01 25/25, TT01 24/24; follow DE01 26/26, TT01 26/26;
  stay 24/24; wrong-password 9/9.
- **Stall tolerance**: `--stall-all`, host and guest: 1 s 28/28, 5 s 29/29,
  20 s 29/29 (back in step 26-176 ms after), 65 s 29/29 (past the limit: both
  say why, nobody times out). During a fight: stall-guest and stall-host 5 s
  32/32 each. A real window drag: drag-guest and drag-host 5 s 29/29 each.
- **Character choice and customization**: look 28/28, persist 27/27, look-flood
  26/26, levels 44/44 (different costumes, two SpongeBobs, one-character levels; a first run
  was 42/44 on a loaded PC, where the guest's frames ran 120 behind the host's and its
  scripted walk and skip came late: the script has the room for that now).
- **Fights and the host's rules**: combat 26/26, respawn 25/25, host-death 24/24
  (the flake of 2026-10-31 did not return in three runs), bowl 25/25, save 25/25,
  title 10/10, own-show 22/22, replay-show 25/25.
- **32-bit and 64-bit**: 32-bit guest: BB02 22/22, TT01 23/23, combat 26/26,
  levels 44/44, the 15 s cut 29/29, stall-guest 5 s 29/29; 32-bit host: DE01
  24/24, look 28/28.
- **Cost**: as above (TT01's host: 0.75 ms a frame for co-op, worst 3.7 ms, at
  16.7 ms a frame).

Looking at this pass's frames found one more bug, fixed in the commit after it:
in the first level of a session a partner in Caveman, Ripped Shorts or Plain
Sponge, or drawn in one of them, came out as a pair of shoes or a red shape
(7.5). The frames now show a whole SpongeBob on both screens; `persist` has a
row for it. Rerun on that build (both widths configured from it): persist 28/28, look 28/28,
levels 44/44, tab 13/13, stall-guest 5 s 29/29; 32-bit guest persist 28/28 and
levels 44/44; 32-bit host look 28/28. `regress --quick` on that build, with other work
running on the PC: every unit test passes and both widths reach gameplay; the
frame rows were 6-11 of 12 over three runs. The failing frames match in
place and pose and differ in the light on the ground (the sand comes out orange). An
unchanged build without co-op (`port/fix11.audio`) got 7 of 12 in the same minutes,
and no run logged a co-op line, so this is not co-op's. The review looked at the
light: the sand's colour moves through a cycle within a run (red about 170 to 255
on the reference frames too), and its phase at a given frame number differs from
run to run, on every branch's runs that day (`fix11.particle`, `fix11.volume`,
`fix11.light`, `fix11.audio`, `perf11`, this one). So a run matches the references
only when its timing matches theirs, which a hitch of the PC (the 1.6 s stall many
runs show between frames 2350 and 2500) takes away. What drives the cycle's clock
was not traced.

**After the last review** (2026-11-06, 8.10; scratch folder `coop_m5/rv`), both
widths built with its fixes: `regress --quick` 20 of 20 rows, frames against the
references 12/12 on x64 and x86, x64 against x86 12/12, `tssm_nettest` 362 of 362
on each. GameCube: `ninja` has no work to do, `main.dol` sha1
`f772db7f38b9b55e27169822ed17184fa2dc2574`. The 15 s cut 30/30 (the row added for
the save: the same run on the build before the fix wrote the guest's save twice
while it was joining again), the 32-bit guest's 30/30; the 5 s cut 29/29; a guest
killed and started again 15/15 after 4 s and at once; a third copy 15/15; kick
10/10, wrong-password 9/9, tab 13/13; BB02 22/22, DE01 24/24, save 25/25, follow
26/26, combat 26/26.

Limits, as the players will meet them:

- **Not tested over a real network**: two PCs, a home network, or the
  internet through a forwarded port, CGNAT, NAT rebinding. Everything above
  runs two copies on one PC through 127.0.0.1 (with simulated delay, loss and
  cuts). That is the players' first test.
- **A host that drops does not come back by itself**: the guest's game tries
  for a minute; once the host hosts again (with a new code unless it typed its
  own password), the guest joins again by hand.
- **No UPnP**: the host forwards the port by hand (HOSTING.txt).
- **Not added**: partner health on the HUD, an arrow to an off-screen partner
  (the name tag sits at the picture's edge on their side), emotes, hit
  rewind, a touch-friendly tab; Android co-op (8.9).
- The quality dot can say "good" on a link that is fine now but drops a
  moment later; "no signal" comes after 1.5 s of silence.
- The limits of M2-M4 (5.10, 6.8, 7.9) stand, less those protocol 7 removed
  (13): triggers, buttons, tasks and the levels' scripts are each game's
  own (a token or chest the guest's own task shows or gives is now asked of
  the host); a new costume is worn from the next level, and the first level
  of a session can show the partner's costume wrong; bosses' fights are each
  game's own; Spongeball hides the partner.
- Known since the first played session: a combat arena's counters and texts
  ("N LEFT", "Wave n Complete!") were each game's own, so the guest's stayed
  at the start while the host's counted down. Protocol 7 shows the host's on
  both (13.4).

### 8.12 On the 0.9 base (protocol version 6)

Branch `port/coop.09` (2026-11-07/08) is `port/coop` (7afe1c2, co-op on the
port's 0.8) with `port/pc` 0.9 (126b6a2) and the fix for King Neptune's dizzy
sound (`port/fix12.neptune-sfx`) merged in, and then:

- **What 0.9 brings to co-op games**: the speed savings on the game thread and
  the GPU (the shadows drawn before the scene, frame metrics, the librw
  patches), the sound device freeze, the black line over the aiming pin,
  Neptune's scope depth buffer, the crash while a level loads, the four
  Settings volume sliders. The merge applied by itself; the files both sides
  changed were read side by side. In `zEntPlayer.cpp`, `zGame.cpp` and
  `zScene.cpp` co-op's hooks and 0.9's decal filter and shadow pre-render sit
  in separate places and share no state (co-op draws the partner in
  `zSceneRenderPreFX` and gives it no shadow of its own, as before). The
  GameCube build is unchanged: `ninja` with the hash check, `main.dol` sha1
  `f772db7f38b9b55e27169822ed17184fa2dc2574`.
- **Neptune's dizzy sound**: a cutscene that loads frame by frame waits the
  console's 0.63 s disc seek before its first read. In co-op the guest starts
  its copy of the host's cutscene with the same start event (7.3), so both wait
  the same time, and the host's state says "in a cutscene" from the start of
  the load (`globals.cmgr`), so the guest's check for a host that left its show
  is not set off by the wait.
- **Protocol version 6**, with the same messages as 5 (2.5): a 0.8 co-op copy
  and this one refuse each other before anything else is compared, each way
  with "the host's game is a different version of the port". The co-op version
  code at the bottom of the tab changes with it.
- **A fix for a bug of the 0.8 co-op build**: the session ended during any
  story movie longer than 75 s. Opening a movie stops the game thread for
  about 250 ms, so each game told the other STALL; inside the movie the game
  runs (its heartbeat goes on) but plays no frame and sends no state, and only
  a state ended a partner's stall, so 75 s later each side gave the other up
  ("the other player's game stopped for over a minute"). Story 2, 3, 6, 8, 11
  and the ending's 12 run 73-81 s (3, 6, 11 and 12 over the limit). A
  partner's stall now also ends once its reports have stopped for 2 s
  (`kPeerStallQuiet`, 5.11).
- **The SpongeBall on a slow PC** (`port/fix12.ball`, merged after the first
  results below; its own results follow them): below about 48 fps the ball's update runs as the fewest equal steps
  of at most 1/60 s, so the ball keeps its 60 fps speed while BL01-BL04's
  breakaway blocks keep real time. It is a deliberate port-only change,
  described in `src/SB/Core/pc/PORTING.md`; at a steady 60 fps and faster
  nothing changes. Co-op has no hook in `zEntPlayer_BoulderVehicleUpdate`, and
  each game moves its own ball (the partner is hidden in a SpongeBall level, 8.11).
- **Test hooks wait for plain play** (`port/fix12.hang`, merged with it): a
  `TSSM_TEST_EVENT` teleport or `TSSM_TEST_SCENE` waits until the game is not
  paused and has no level change pending, so a scripted run with a task screen
  open no longer spins forever. Test hooks only.

**Results** (scratch folder `coop09`). Builds: Release x64 exactly as the 0.8
zip (VS 2022 BuildTools clang 19.1.5, `-O3 -DNDEBUG -g -gcodeview`, `build-zip`),
and RelWithDebInfo x64 and x86 for regress.

- `tssm_nettest` 369 of 369 (362 before, plus 4 for the version refusal both
  ways and 3 for a stall followed by a long movie; the session code before the
  stall fix fails the last of these), on the Release build and in regress on
  both widths. With ASan and UBSan 369 of 369, no report; libFuzzer 7.4
  million inputs in 90 s from the nettest seeds and M2's corpus, no finding.
- The co-op checks of the 0.8 zip, the same 27 two-copy runs on the Release
  build: 624 of 626 checks on the first pass. The one failing run was `bowl`
  (22 of 24), and the guest lost the scripted fight: the spinning robot's
  second hit came during a bowl (at frame 1530, not after 2100 as in every
  passing run), so only 2 of the 4 bowls the robot takes landed, and its third
  hit defeated the guest at frame 2190. The guest's co-op respawn beside the
  host came 1.6 s after the script's last placement (TSSM_TEST_FACE at 2100),
  two jumps within 2 s, so the host's speed check also ignored its position
  for 2 s (5.4, as meant). The speed check came after the defeat and did not
  cost the kill. In every passing run, 0.8's included, the robot hits the
  guest twice and 4 bowls land, so the fight has one health to spare; the
  failure is that race in the test's fight, not the merge. Run eight more
  times, `bowl` passed 25 of 25 every time (1 failure in 9), so with a rerun
  the 27 runs are 627 of 627, as for the 0.8 zip. Per run: combat
  26/26, DE01 24/24; the matrix BB02 22/22, DE01 24/24, TT01 23/23, PT01 23/23,
  netsim BB02 23/23, DE01 25/25, TT01 24/24, follow DE01 26/26, TT01 26/26,
  stay 24/24, wrong-password 9/9; respawn 25/25, host-death 24/24, levels
  44/44, look 28/28, persist 28/28, save 25/25, tab 13/13, title 10/10,
  stall-guest and stall-host 5 s 29/29 each, the 15 s cut 30/30, wrong-files
  8/8, kick 10/10.
- Against the 0.8 co-op build (7afe1c2, protocol 5), with `--variant
  wrong-version`: a 0.8 guest joining this host 8/8, this guest joining a 0.8
  host 8/8; both guests' tabs say "the host's game is a different version"
  (the protocol version is compared before the build ID, so the refusal is
  the version's).
- Neptune's ending, with the fix's own test (B401; at scene frame 3000
  Neptune is stunned, at 3300 the game's own final blow; uncommitted diag
  code, not in the branch): alone, the loop stops at frame 3306 and the
  cutscene is Ready at 3340, as on the GameCube, and the dizzy sound is gone
  before the hit. In co-op the host's game does the same, the guest plays the
  host's death cutscene with its own 0.63 s wait, neither hears the loop, and
  both play the 80 s ending movie, the credits and on into the next level
  together. Before the stall fix the same co-op run lost its session during
  the ending movie on both sides.
- `regress --quick`: 20 of 20 rows (frames 12/12 on x64 and x86, x64 against
  x86 12/12, every unit test), and `port/pc` 126b6a2 straight after it in the
  same lock hold 18 of 18.

**Results with the SpongeBall and test-hook merges** (the second co-op zip,
built from a2b25b8, co-op version code d0e2f07a; scratch folder
`coop09/pkg`). The checks ran on the exact `tssm.exe` in the zip, copied out
of the release folder:

- The same 27 two-copy runs: 627 of 627 checks on the first pass, `bowl`
  included (25/25); against the 0.8 co-op build 8/8 each way.
- `tssm_nettest` 369 of 369 on the Release build; with ASan and UBSan 369 of
  369; libFuzzer 8.8 million inputs in 90 s, no finding (the network code is
  unchanged since be593c8).
- BL01's first block group with the frame rate held at 60 and at 20 (vsync
  off, real clock, a measure-only build of the same commit): 4 of 4 passes at
  each rate, top ground speed 9.97-9.99 u/s at both, block 1 to block 2 in
  350-400 ms at both.
- Neptune's ending on a test-only build of the same commit: alone, the loop
  stops at 3306 and the cutscene is Ready at 3340; in co-op the host stops it
  at 3307 and is Ready at 3340, the guest plays the host's death cutscene
  without the loop, and both play the ending movie, the credits and story 1
  together with the session up until the host exits.
- A fresh-PC start of the unpacked zip (empty APPDATA): the launcher asks for
  the game files; with the folder set, the logo movies play and the title
  screen comes up. A crash on purpose names the code in `crash.log`.
- `regress --quick` 20 of 20 rows; GameCube `main.dol` sha1
  `f772db7f38b9b55e27169822ed17184fa2dc2574`.

---

## 9. Security requirements (every milestone)

The host's port is open to the whole internet. Every milestone keeps all of
these, and each milestone's review checks them.

1. **Every byte from the network is hostile**, in both directions: the host
   does not trust the guest and the guest does not trust the host, even after
   the password check.
2. **No raw structs on the wire.** Every field is read and written one at a
   time with the bounded reader/writer, in a fixed byte order.
3. **Every field is validated:** counts bounded by a constant and by the bytes
   left before any loop; enums, slots, IDs and indices range-checked; floats
   finite and within limits; reserved bits and padding zero; no trailing
   bytes. Parsing is strict and canonical (accepted input re-encodes byte for
   byte).
4. **Unknown or not-yet-enabled message types are rejected.** A message type
   is accepted only from the milestone that uses it, and only from the side
   that sends it (M2: `SNAPSHOT` from the host, `SNAP_ACK` from the guest,
   `STALL` from either; M3: `EVENT` and `REL_ACK` from either, each kind of
   event only from its own side, `PICKUPS` from the host; M4: `EV_LEVEL`,
   `EV_GO` and `EV_SHOW` from the host, `EV_READY` from the guest, `EV_LOOK`
   from either, each rate-limited on arrival where it starts anything). Events are
   delivered once and in order through a bounded window; an acknowledgement
   of events never sent or an event past the window changes nothing, and an
   inbox with no room for a whole window takes none (they come again). A
   `STALL` only makes the receiver hold what it shows
   and wait; it indexes nothing, and the session's rate limit applies. A peer
   that keeps sending it with no state of its own is given up on after 75
   seconds (`kPeerStallLimit`), so it cannot hold the other side's slot or
   its "waiting" line forever; its stall counts as over once its reports have
   stopped for 2 seconds (`kPeerStallQuiet`).
5. **Version and identity handshake:** protocol version, build ID and asset
   hash are checked by the host and refused with an explicit reason.
6. **Password required.** It never crosses the wire; the proof is
   HMAC-based on a PBKDF2 key; both sides prove they know it. The default is a
   generated 60-bit join code; **Host on this network** (and a host from the
   start visible on the network) makes a 40-bit one of 8 symbols, typed on a
   phone's or a controller's code pad (owner's test 2026-12-06: the 12 took
   too long). Guessing it online is held to about 20 tries a minute in all
   (8.2's limits: about 1 in 38 million a day); offline, from a recorded
   join, each guess costs the PBKDF2 key, months of a strong GPU for 40
   bits, and a cracked code opens that one hosting only (a new code every
   time). Over the internet the form keeps the 60-bit code.
7. **Stateless until authenticated:** the host keeps no state for a source
   until it shows a valid cookie, and allocates nothing for it before the
   proof checks out.
8. **No amplification:** HELLO is padded to 1,200 bytes and no reply before the
   session is larger than its request; malformed or forged packets get
   silence.
9. **Rate limits, inbound:** before the session, 4 packets/s per address (an
   IPv6 /64 counts as one) and 100/s for everyone together, checked in that
   order so packets an address's own limit refuses do not spend the shared
   allowance (past the shared 100/s, the address of the last join let in is
   still answered within its own 4/s, so forged sources that use up the shared
   allowance cannot keep its guest from joining again); in the session,
   240 packets/s, counted after the tag check so spoofed packets cannot use up
   the partner's allowance. Packets from any address other than the partner's
   are dropped before any crypto.
10. **Password guessing:** 5 wrong attempts from an address block it for 1
    minute, doubling up to 64 minutes; 20 wrong attempts a minute in total
    pause logins for a minute. The host sees the count and can kick.
11. **Every session packet is authenticated** (16-byte HMAC tag) and
    replay-protected (64-packet window). Traffic is not encrypted; this is
    stated in the UI.
12. **One guest only.** A peer that sends more than 16 malformed messages is
    disconnected.
13. **No allocation on the network path:** fixed-size tables and buffers;
    datagrams over 1,200 bytes or truncated are dropped unread.
14. **Network data never reaches** file paths, mods, saves, config, format
    strings or log formats. The player name is the only string, with a strict
    character set and length, drawn only as plain text. Logs from network
    code print constant text with numbers. The one network value that picks a
    file is the host's scene when the guest follows it (M2): four characters of
    `A-Z 0-9` (the parser) that must be a level of the game's own world table
    (5.6) before the game's own loader sees it; M4's EV_LEVEL is the same
    (7.2), and a model or costume number (PLAYER_STATE's model, EV_LOOK)
    only picks from this game's own fixed tables of the game's own pack and
    model names, whose files the player's own game loads. Net IDs, pickup
    IDs and show indexes index only this game's own tables, and only for the
    level and table hash the message names; animation IDs are looked up in
    this game's own tables. The one network value written to `config.ini`
    is a joined host's address, after its session is up (the host proved the
    password), from the parsed numbers (14.2).
15. **The host decides shared outcomes** (M3 and later): hits, pickups and
    triggers from the guest are claims, checked for existence, distance,
    state and rate, so a hostile guest cannot finish a level from afar or
    break the host's save. M3 does this for hits (6.2) and pickups (6.5).
    The guest, in turn, applies the host's damage with its own game's rules
    and at most 10 hits a second. If the host's level state is ever sent as a blob
    for the game's own loader, it is size-bounded and fully validated first.
16. **No game content over the wire,** only state, IDs and hashes.
17. **No third-party libraries or services:** OS sockets only; no relay, no
    lookup service, no DNS for joining (numeric addresses only). UPnP, if
    added, is an explicit button that the player presses.
18. **Tests:** every new message gets parser tests and joins the fuzz loop
    before it is enabled; `tssm_nettest` passes; the ASan/UBSan build and the
    libFuzzer target run clean once per milestone.

---

## 10. What the two players need

The players' own step-by-step guides are `docs/HOSTING.txt` (the host:
forwarding the port, the firewall prompt, the public address, sharing the
code) and `docs/JOINING.txt` (the guest: the same version, their own game
files, joining), plain text for the release. In short:

- **The same build.** Both run the same version of this port (the same
  release). Different versions are refused with "different version". A
  32-bit and a 64-bit build of the same release can play together.
- **Their own game files.** Each player needs their own copy of the game's
  files, set up as for single-player. Nothing from the game is sent between
  them. The files must be the same release and region, and both should turn
  off mods or enable the same ones; otherwise the join is refused with "game
  files differ".
- **A forwarded port on the host's side.** On the host's router, forward
  **UDP** port 2171 (or the port chosen in the Co-op tab) to the host PC's
  local address, which the Co-op tab shows while hosting. The guest needs no
  forwarding. The guest types the host's **public** address, which the host's
  router status page shows (the game never asks an outside service for it).
  Two PCs on the same home network use the host's local address instead and
  need no forwarding at all.
- **The firewall prompt.** The first time the host presses **Host**, Windows
  asks whether the game may communicate on networks. Allow it on private
  networks (and on public networks only if the PC is on one). The game never
  changes firewall or router settings itself.
- **The join code.** The host tells the guest the join code over a channel of
  their own (in person, a message). It changes every time hosting starts
  unless the host types their own password.

---

## 11. Open decisions

- **The default port.** UDP 2171, the user's choice (2026-10-29). Players can
  still pick another one in the Co-op tab or config.ini ([coop] port).
- **Encryption.** Packets are authenticated, not encrypted. Nothing secret
  travels after the handshake (positions and animation states), so this was
  judged enough; adding an AEAD later changes only the seal/open functions.
- **UPnP.** Not built in M5: the guides walk the host through forwarding the
  port by hand. If it is added, only behind an explicit button.
- **Ticking through a held window** (5.11): not done; the game's loop is not
  re-entrant. A held window stops that game as in single-player, and co-op
  waits for it (up to a minute).
- **Which character each player plays.** Decided in M4 (7.4): each player
  picks and switches at any time; the guest takes the other character only by
  default.
- **One-character levels.** Decided in M4 (7.5): both play that level's
  character, the partner drawn as a second one. Spectating was not needed.
- **Costumes.** Decided in M4 (7.4): each player's own unlocks; worn from the
  next level.

---

## 12. Local co-op: two copies on one PC

Two players on one Windows PC. Player 1's copy hosts on `127.0.0.1` and starts
Player 2's copy, which joins it by itself: nothing is typed, forwarded or
allowed through the firewall. After the join it is the online co-op of this
document, unchanged (one host, one guest, rule 12). Code: `iCoopLocal.cpp/.h`
(the game side), `iCoopLocalCore.cpp/.h` (the pipe's lines, the password, the
child's environment; no OS, no game, so `tssm_nettest` tests and fuzzes it),
and the child-process calls in `iHost.h` (`iHostWin32.cpp`; every other host
gets `iHostChildNull.cpp`, "not available").

This is the first part (S1). Both copies are ordinary windows; split windows
and pictures, one controller each, Player 2's sound rule and Player 2 starting
from Player 1's save come next. Until then Player 2 has a new game's progress.

### 12.1 Starting

- `Local co-op.bat`, beside `tssm.exe`, runs `tssm.exe --local-coop`.
  `--local-coop=side|stack` names the layout for later parts;
  `TSSM_LOCAL_COOP=1` does the same as `--local-coop`.
- Player 1's copy hosts at once on `127.0.0.1`, port 0: the system picks a
  free port, which the I/O thread reads back (`udp_local_port`) into the
  status and the log ("hosting on UDP port N (this PC only) for local co-op").
  The password is 24 symbols of the join-code alphabet (120 bits), made fresh
  for each session. `[coop] mode, bind, address, port`, `TSSM_COOP*`'s mode
  and address, `--host` and `--join` are not used, and the Co-op tab shows the
  local section in place of the online form.
- Once Player 1's game is in a level and has drawn a frame there, it starts
  Player 2's copy in that scene. The tab says "Player 2's game starts once you
  are in a level" until then.

### 12.2 The second copy

`iHostChildCreate` makes a pipe; Player 1 writes the session line into it,
then `iHostChildStart` starts the same `tssm.exe` with:

- **Only the pipe's read end inherited** (`PROC_THREAD_ATTRIBUTE_HANDLE_LIST`),
  no standard handles, no console. Neither end is inheritable except the read
  end for the moment of the start. Player 1 closes its copy of the read end,
  so Player 1's exit, however it happens, is the end of the pipe for Player 2.
- **In a job that ends it with Player 1** (`JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE`):
  the child starts suspended, joins the job, then runs. The job is held until
  Player 1's process ends, so a Player 2 that is hung, stuck in a message box
  or not reading the pipe cannot outlive it (nor keep its folder's claims). What
  Player 2 starts itself, a folder or a web page, is not tied to it.
- **An environment block built for it.** Player 1's own environment is never
  changed. Left out (prefixes, any case): `TSSM_COOP`, `TSSM_TEST_`,
  `TSSM_INPUT`, `TSSM_CAPTURE`, `TSSM_EXIT_AFTER`, `TSSM_GUI_`, `TSSM_LOCAL_`,
  `TSSM_SAVE_DIR`, `TSSM_LOG`, `TSSM_CONFIG`, `TSSM_PERF`, `TSSM_SND_DUMP`,
  `TSSM_TEXDUMP`, `TSSM_DUMPSHADOW`. `TSSM_CHILD_<NAME>=v` becomes `<NAME>=v` (how a test scripts
  Player 2). Then set: `TSSM_LOCAL_COOP=2`, `TSSM_LOCAL_PIPE` (the handle),
  `TSSM_LOCAL_BOOT` (Player 1's scene), `TSSM_CONFIG` (Player 1's
  `config.ini`), `TSSM_CONFIG_READONLY` (`player2.ini`), `TSSM_SAVE_DIR`,
  `TSSM_LOG`, `TSSM_ASSETS` (Player 1's resolved folder, so both hash the same
  files) and `TSSM_GUI_LAUNCHER=never`. Sorted by name ignoring case, as
  Windows wants.

**The pipe** runs one way, Player 1 to Player 2, in ASCII lines of at most 128
bytes:

| Line | Meaning |
|---|---|
| `hello 1 port=<1024-65535> code=<24 symbols>` | the session; written before the child exists |
| `quit` | End local co-op: close now (the pipe's end means the same) |

The parser is strict (printable ASCII, single spaces, fixed keys in a fixed
order, no leading zero, the code's alphabet and length) and canonical; an
over-long line is dropped up to its newline. Anything else is logged (at most
4 times) and ignored. Player 2 checks that `TSSM_LOCAL_PIPE` names a pipe,
stops it being inherited further, and reads the `hello` line right after its
log starts, before the launcher and `iCoopInit`, waiting at most 10 s; without
it, it closes; a `quit` that comes with it closes it too. Later reads never
wait (`PeekNamedPipe` first); a close asked for before Player 2's window opens
is asked again every frame, since opening the window clears it. Player 1's
writes can wait on a full pipe (4 KB), which a few short lines never fill. The
password is in no environment variable, command line, file or log. Both copies
zero their own copies once `iCoopJoin` and the host command have taken it: the
line, the read buffers and the line reader's buffer.

**Player 2's profile** is `<the parent of Player 1's save folder>/local2`
(for a player: `%APPDATA%/tssm/local2`; in a test: `<run>/local2`): `saves/`,
`last_run.log`, `last_run.prev.log`, `crash.log` and `player2.ini`. Its own
save folder and log give it its own single-copy claims, so a third copy on
Player 1's folders is still turned away. Player 1 copies its
`coop_files.cache` there first, so Player 2's files check takes no time.

**Player 2 reads `config.ini` and never writes it** (`TSSM_CONFIG_READONLY`,
`iConfig.h`): no missing settings appended, no file created, `iConfigSave`
writes nothing there. Player 2's own keys (`[coop] name, character,
costume_spongebob, costume_patrick, nametag`; `[input] camera_invert_x,
camera_invert_y, camera_sensitivity, stick_curve, deadzone, rumble`) come from
`player2.ini` alone and are saved only there; any other key in `player2.ini`
is ignored, and any other change lasts until the game closes; its Settings tab
says so. Player 2's name is "Player 2" until it picks one. Player 2 reads Player
1's mods folder and writes nothing there: its `mods.log` goes in its own
folder, and a new load order is not written to `mods.ini`.

**Player 2 never saves**: `iCoopNoSave` and `iCoopNoAutoSave` refuse for a
local Player 2 from its start, not only while connected. It boots straight into
Player 1's scene (as `[game] boot` would, without the logo movies), joins, is
put beside Player 1 once on its first join (`iCoopWorldPlaceSoon`), and
follows Player 1 from then on.

### 12.3 Lifetimes

| What happens | Player 1's copy | Player 2's copy |
|---|---|---|
| Player 2 closes its window, or *Leave local co-op* | its exit (process handle) seen at once: "Player 2 left"; the session stops; the tab offers *Bring Player 2 back* and *Play alone* | exits normally |
| Player 2's copy crashes or is ended | the same within a frame: "Player 2's game stopped unexpectedly", and where its `crash.log` is | (gone) |
| Player 2's copy hangs | the stall rules (5.11): "waiting", the session ends after a minute; the tab says Player 2's game is not responding and *End local co-op* ends it | (hung) |
| Player 1 closes | its exit closes the pipe and waits up to 2 s for Player 2's game: "Player 2's game closed with this one" | the pipe's end: "Player 1's game closed", closes; one hung past the 2 s ends with Player 1's process (the job) |
| Player 1 crashes or is ended | (gone) | ends with it (the job) |
| *End local co-op* | `quit`, then the pipe closed; after 5 s the child is ended (only ever this process's own child) | closes |
| *Bring Player 2 back* | hosts again with a fresh session: a new port and a new password, and `Host::init` clears the bans and lockouts, so five wrong passwords from a program on this PC cannot lock Player 2 out; then starts a new Player 2 | boots, joins, is put beside Player 1 |
| *Play alone* | local co-op off until the next start; the online form again | - |

### 12.4 Security and tests

- Nothing new faces the network: both sockets are bound to `127.0.0.1` and the
  session is section 9's, unchanged. A program on the PC can reach the port but
  still needs the 120-bit password; one that can read Player 2's environment
  can read its memory too, so the pipe is for lifetimes, not secrecy.
- `tssm_nettest` `[7]` tests the pipe's lines (every rule, oversize, NUL, port
  range, alphabet), the environment block and the profile folder, and a port-0
  host on `127.0.0.1` with wrong passwords refused, then blocked, and hosting
  again letting Player 2 in; the fuzz loop has "local pipe lines" and "local
  environment". `tssm_nettest --wrong-proofs` is the test client of
  `local-bringback`.
- `tssm_configtest` (in `tools/regress.py`): a `config.ini` missing settings
  keeps its bytes and time through a load and a save; `player2.ini` takes only
  Player 2's keys; a missing `config.ini` is not created.
- `tools/coop_test.py --variant local` (BB02, DE01) and `local-close-guest`,
  `-close-host`, `-kill-guest`, `-kill-host`, `-close-host-hung`, `-hang-guest`,
  `local-end`, `local-end-hung`, `local-bringback` (`--local-all` runs them
  all). The script starts only Player 1's copy, puts the run's `config.ini` back
  missing settings before Player 2 starts and checks it afterwards, checks
  Player 2's folder has no save and holds its mod log while Player 1's mods
  folder is untouched, and watches for a Windows Firewall prompt (never
  touching one; a prompt ends the run and the runs after it).

---

## 13. Playing as one game: hits that land, and one progress (protocol version 7)

Branch `port/fix14.coop` (2026-11-11) is `port/coop.10` (86da58d) with the
fixes for what the first played session found. The guest "sometimes" could
not hit enemies or break boxes, as if out of step; in the combat arenas it
could neither hit nor be hit; and in "Three Thousand Miles to Shell City"
the host had the 5 tokens for Mindy's Bash and the guest, with 3, did not get
it. The guest's world was never out of step: under lag, loss and different
frame rates every claim measured had the guest's drawing within 1.64 units of
the host's. What made hits "come and go" were several separate holes, each
found with two copies and closed below.

Three changes of behaviour were decided by the players on 2026-11-11, after
hearing what the fixes change:

- Enemies go down sooner when both players hit them (each player's hits have
  their own half second, 13.1): wanted, kept.
- The host's save holds all the progress of the session, and the guest's own
  save keeps nothing of it (13.3): wanted, kept.
- A challenge's counters ("N left", "Wave n Complete!") count down on both
  screens, the counts taken from the host and not from the guest's own copy
  of the level (13.4).

### 13.1 Hits that land

- **The host's own culling** (the cause most often met): the host's game hides
  the parts of a level its own player is not in (the JSP areas, entity flag
  0x4), and `IsPresent` counts a culled enemy as not there. A guest in another
  part of the level had every hit refused ("the enemy is not there"), and its
  pickups too ("it is gone"). The host now judges an enemy and a pickup by its
  own state, culled or not (`PresentAnywhere`, `PickAvailable`), and lifts the
  cull flag for the moment a guest's hit is applied, so the game's own damage
  code takes it.
- **One invulnerability for two players**: an enemy ignores hits for 0.5 s after
  one lands (`tmr_invuln`), whoever landed it, and its wound goal takes no
  damage while it reels; so the guest's hit soon after the host's did
  nothing, while the host's log said "applied". In co-op each player now has
  its own half second per enemy, and a hit while the enemy reels from the
  other player's hit is held and lands as soon as it stops reeling (at most
  2.5 s later; `iCoopEnemyHittable`, a hook in `zNMECommon::Damage`). A
  player's repeat hits on an enemy reeling from that player's own hit are
  ignored as in single player, which is unchanged. Enemies fall sooner when
  both players hit them, as two players' hits should. The host's log says
  "applied" only for a hit that landed, "held" for one waiting, and "did
  nothing" for one that did not land. The half seconds and the hold are
  measured in the host's game time (its frames' own time, as the enemy's
  timer counts it), so a stall of the host's game does not run them out
  early. Damage that is no player's attack (a hazard, another enemy) keeps the
  enemy's one invulnerability, as in single player.
- **Enemies a spawner brings back**: a spawner's pool (the arenas' Buck-O-Trons,
  three in DE01) keeps its enemies in the game's dead goal, which turns their
  collision off; only the owner's update brings them back. The guest's copies
  never ran it, so the guest's attacks and its player went through them.
  While the host shows such a copy, the guest puts its collision back as the
  goal's own exit does (`Revive`), and takes it away again when the host hides
  it. The same puts back a copy the guest's own game killed while the host's
  world was not shown (a cut connection), crates included.
- **A crate's box**: a crate's hit box is made from its place only by its own
  update, which a host-owned copy does not run, so a crate that fell (the one
  under it broke) or floated along its path was hit where it had been. The box
  now moves with the copy.
- **The car**: the Patty Wagon's crashes (`DMGTYP_CARSMASH`) were not an attack
  the guest sent. They are now `ATK_CAR` (9), believed only while the host's
  own player is the car (a drive level), within 15 units (the car's bound and
  its speed over the state's age).
- **The upgraded SpongeBowl's lightning** (`DMGTYP_BBOWLZAP`) is `ATK_ZAP` (10):
  SpongeBob only, the shared save's bowl at level 2, within 64 units.
- **Two jumps in 2 s**: the host ignores the guest's position for 2 s after two
  jumps faster than a player can move, and co-op makes such jumps itself (the
  respawn beside the host, the placing after the host's defeat). A jump that
  lands within 8 units of the host's player is co-op's own placing and is not
  counted (a cheat gains nothing by standing beside the host), nor is the
  defeat's own short jump as it starts (about 5.4 units seen; up to 10 units,
  once every 2 s). The jump out of a defeat lands beside the host.
- **Breath and clouds**: an enemy's fog breath, gas, sparks, plasma and exhaust
  (`zNMEParFXType*`) checked only the host's player; the arenas' foggers and
  poppers could not hurt the guest at all. The host now checks each particle
  that can hurt against the guest's centre too (`iCoopParticleHit`), wherever
  the host's own camera looks, and sends the hit as an ordinary `EV_DAMAGE`
  (from a point, the game's particle kind), held back by the guest's own safe
  time as before. A fogger copy that the host's fogger poses in its breath
  attack's loop breathes on the guest's screen too, from copies of the
  game's own breath that hurt nobody (`zNMEFogger_PcBreathShown`): the
  arenas' damage is seen where it comes from.

### 13.2 Boxes and breakables

The boxes are mostly wooden crates (Tiki enemies: 13.1 covers them) and the
breakables: barrels, tire stacks, tables, walls and the like (a static or a
platform with a destructible; TT01 has 126, BB01 142, BB03 212). A guest's hit
on a breakable broke only its own copy. It is now a claim (`EV_HIT` naming the
breakable's net ID, a hook in `zDestructibleAsset_EventCB`), checked as an
enemy hit is (this level, the guest believable and playing, the host not busy,
the attack's reach from the guest, 0.15 s per thing, and the 8-unit slack, 2
units for a static that never moves) and
applied with the event the guest's attack sends (`{1, 9}`, the car's `{1, 1}`),
so the host's own destructible code breaks it and runs its links once; the
break reaches the guest with the snapshots and plays there. Crates and
breakables share a bucket of their own, 20 a second (a car through a pile of
up to 15), apart from the enemies' 12. A crate the host breaks now counts as a
death for the guest (a hook in `zNMEGoalTikiDying::Exit`), whose copy plays the
crate's own splinters instead of vanishing. A guest's slide goes on through a crate it hits while
the host decides, and stops at one the host keeps whole (24, protocol 19).

### 13.3 One progress

The guest's game counted only what it took itself and its moves were its own
save's, so the two players had two token counts and two sets of moves. Now
the host's save is the one progress of the session:

- `PROGRESS` (host to guest, state, sent when it changes and once a second):
  tokens, shiny objects, upgrade points (earned, left, spent), the ten
  power-up levels (the eight moves, both health upgrades) and this level's
  treasure chests. The guest's game shows and plays by these while it is in
  the host's level: its HUD, its pause menu, Mindy's token gates, the moves
  its player has, the stone crates' check of the SpongeBowl. Elsewhere (its
  own level, with following off or before following starts) it plays by its
  own save, and what it takes there counts for its own save.
- What the guest's own save gets: the first frame the host is in a level, the
  guest's game keeps aside that level as it has it: each shared pickup's
  state, and the level's save block, written then from its own state as an
  autosave writes it (`KeepOwnLevel`). Its own numbers are kept aside at the
  first `PROGRESS`. They are put back when the guest leaves the level (before
  `zSceneSave` writes the level's progress block, so that block only ever
  holds the guest's own numbers), when the host has been in another level for
  3 s (not in a level the guest followed the host to, whose save keeps
  nothing of it, 5.7), and when the session is over (no session and not
  joining again). Leaving the level, its save block is the one kept aside
  (`iCoopKeepSceneSave`): a level reset meanwhile (an out-of-bounds fall, a
  forced reset) writes the block with the host's world in it, and that is
  undone. Nothing taken in the host's level counts twice or goes missing: the
  host's save counted it, the guest's has it still to take.
- A move the guest's game would give its player in the host's level is asked
  of the host (`EV_UPGRADE`, hooks in `zEntPlayerEventCB`): a move a talk
  teaches (Mindy: the host checks that this level's data gives that move and
  that one of its token conditions holds on the shared count) or an upgrade
  bought in the pause menu (the host checks that one of the guest's last 66
  states, about 2 s, said paused, as the game sells upgrades only there: a
  resent event may come with a state from after the menu closed; then its
  own upgrade points and the game's own rule). The host applies it as the game does, without the
  film; it answers `EV_UPGRADE_ACK`, and on yes the guest's game plays the
  upgrade's film once the host's `PROGRESS` shows the move above the level the
  guest had when it asked (usually the same frame; the film and its voice line
  read the new level, as in the game's own purchase: played on the answer
  alone, a first health upgrade read level 0 and crashed the phone, owner's
  test 2026-12-06). No such level within 3 s, or a level change or the
  session's end first: no film, and the log says why. The guest acts only on an answer to an ask of its own (that
  kind and move, within 5 s), once; a refusal's notice names no reason (the
  host's log does).
- Pickups: a token or chest the guest's own game showed (its own task or
  challenge) or gave (its script, a race's end) is asked of the host with its
  way (`EV_PICKUP`'s new byte: touched, shown here only, given here). The host
  cannot check the guest's win, so it takes only a token or chest that this
  level's own data can show or give (its links and scripts, scanned when the
  level loads), once per 5 s, the guest believable within 6 units of it when
  it was shown (a given one may be far: a race ends elsewhere). A given one
  the host refused (busy, too soon after another) is asked again once a second
  while the guest plays, 30 times at most, until it is granted, gone on the
  host, or the level changes: its script gives it once only. `PICKUPS` has a
  second bit array, "there to be taken on the host", so a token the host's
  game shows is shown on the guest too, and hidden again when the host's game
  hides it again (a challenge failed).
- A token the guest took: the host's autosave and the level's "token taken"
  signal now come when the guest's reward animation is over (5.8 s), so a
  main task's token ends the level as the host's own does. The guest's game
  takes a granted token the way a touched one is taken, so its own links run.
  The signal waits while the host is defeated, paused or in a cutscene, and
  goes only with a level change (the autosave it held ready is then off
  again). The host's defeat in those seconds resets its level, which undoes
  what the token's own links did to things the level's save does not keep
  (DE01: the dispatcher that ends the level on the signal, and its counters);
  those links are sent again as the token sent them, not its sounds, before
  the signal (a hook at the end of `zSceneReset`). Several tokens in those
  seconds each give their signal.
- The guest's own level end for that token fades its screen down and sends
  its player to the next level, a portal the guest does not take (the host
  leads): its screen comes up again at once instead of after its fade's own
  wait (2 s in DE01), and the host's level end takes it along.

### 13.4 The challenges' counters and texts, from the host

The combat arenas (AM01-AM04) count each wave with counters of the level.
"N left" is a text box showing `{counter:WAVE_n_DONE_COUNTER_01} left`; the
spawners' links count each enemy born and killed; a wave's counter that
reaches 0 runs the next wave's script ("Wave 1 Complete!", "Wave 2 of 3",
"Are Ya Ready Kids?", "Set", "Go!", then the spawners go on), and after wave
3 the end (`END_SCRIPT_01`: "Wave 3 Complete!", the cages break, the player
is put by the token, "You Win!"). The host's enemies are born and die only on
the host, so the guest's copy never counted: the host's screen said 7 left
while the guest's said 30, the guest never saw "Wave 1 Complete!", and its
own copy of the challenge never ended. Now the guest's counters take their
values from the host:

- **What is shared.** Both games make the same table when a level loads
  (`iCoopHud.cpp`): every counter a loaded text shows (`{counter:NAME}`),
  sorted by asset ID, with the range the level's own data can make of it
  (from its start down to 0, up to the highest `CountN` or `SetCount` sent
  to it, 9999 if something counts it up), and every text box that those
  counters' links, or the scripts they run, write to, with the texts the
  level's data puts in each box. Both check the table's hash. In the game's
  data that is each arena's six wave counters (AM04: one) and two boxes
  (MNUC's `MESSAGE_01_TEXTBOX` for the wave texts and `AMBUSH_TEXTBOX` for "N
  left", with 9 and 3 texts), and the bungee's targets counter in DE01, PT01
  and TR02 (no box: that counter runs nothing).
- **Why only those.** Every level has counters (TR01 66, DE01 21); most count
  each game's own triggers, buttons, voice lines and task screens (DE01's
  `SIDE1_COUNTER_01` sets the pause menu's task state,
  `SECONDARY_TASK_COUNTER` marks a task done). Holding those would stop the
  guest's own level logic, so all counters are not shared. A counter a text
  shows is one a player reads on screen. The arenas' run only what the host
  owns (the spawners, the next wave, the end); the bungee's is counted only
  by the target counters, whose targets are shared breakables (their breaks
  come from the host), and runs nothing.
- **COUNTERS** (host to guest, with its states): the counts that changed in
  the last 0.3 s, so a lost datagram is made up by the next one; everything
  once a second and as soon as the guest is in the level; and each box's text
  (0 not shown, k the box's text k).
- **The guest** puts the host's counts into its copies every frame while it
  shows the host's world (its own reset of the level puts its own back; the
  next frame undoes that), and its own level does not count them:
  `iCoopCounterHeld`, a hook in `xCounterEventCB`, drops this game's own
  events to them. That holds the count and the counter's own Expired and
  Count1..20 links (sent from inside that function); `zEntEvent` still
  handles Enable and Disable and sends the links that start on the incoming
  event itself. In the game's data the only such link is the arenas'
  Decrement to the tick sound, and the guest's game does not decrement those
  counters; the table logs any such link ("... is not held on a guest").
  Its copy of the challenge never expires, so its own scripts never start a
  wave, end, restart, teleport or give a reward. The
  host's end takes the guest along, as before (the host takes the token and
  goes back to BB03; the guest follows).
- **The texts.** Of the ways to show them (running the host's scripts on the
  guest with all but their texts left out; sending each text event; sending
  what each box shows), the boxes' state has the fewest side effects: only
  what two text boxes show changes, nothing of the level's logic runs on the
  guest, and the guest shows only texts of its own copy of the level. A box
  takes the host's text, or is hidden, when the host's box changes; it is
  hidden here only while it shows one of its own list, so the guest's own
  talks in the message box (the arena's opening) are left alone.
- **Its own back.** The guest keeps its own counts and boxes aside when it
  starts showing the host's; they go back when it leaves the level (before
  the level's save, so its save keeps its own), when the host has been in
  another level for 3 s, and when the session is over.
- The arenas have no "try again" prompt: their text files have one
  (`FailureText`), but nothing in the levels shows it. A host's defeat resets
  its level, which puts its counters back, and the guest's go back with them.
- **Checks on the guest**: only from the host; the exact size (11 bytes, 3
  per count, 1 per box); at most 32 counters and 8 boxes, not neither; counts
  ascending, each below the table's counters and within +-9999 (the parser),
  then within that counter's own range in this game's data; each box's text
  at most its own list's length (16 at most); the table's hash and sizes this
  game's own; at most 60 a second (the host sends one with each state, about
  33). Anything else is refused and logged. The host sends only its own
  copy's counts of these counters and indices into the guest's own lists.

### 13.5 What stays as before, and why

- **No other character in a combat arena**: every arena loads one character
  (AM01-AM03 SpongeBob, AM04 Patrick), in single player too. LB there now says
  at once that the choice applies from the next level.
- Not claimed yet: the upgraded Bubble Bash's delayed blast and the upgraded
  Belly Flop's stun ring (6.8); Patrick's slam through a stack of crates.
- Since protocol 9 the levels' switches are one world (section 15): a level
  starts from the host's block, the host's changes reach the guest, and a
  button the guest presses is pressed on the host. What the guest's own game
  sets off otherwise (a trigger it walks into, a plate it stands on) stays
  its own until the host's game changes the same thing (15.10).

### 13.6 On the wire (protocol version 7)

| Change | Rules |
|---|---|
| `EV_HIT` attacks 9 (car) and 10 (lightning) | attack 1-10; the ID may name a breakable |
| `EV_PICKUP`, 12 bytes: way u8 | 0 touched, 1 shown on the guest only, 2 given on the guest |
| `EV_UPGRADE` (10), 7 bytes, guest: kind u8, move u8 | kind 1 taught (move 0-7) or 2 bought (move 0-9) |
| `EV_UPGRADE_ACK` (11), 8 bytes, host: kind u8, move u8, result u8 | as `EV_UPGRADE`; result 1 yes, 2 no |
| `PICKUPS`: a second `(count + 7) / 8` bytes | "there to be taken"; past the count zero; never taken and there at once |
| `PROGRESS` (type 12), host only, 20 bytes | tokens u16 <= 999, shiny objects u32 (any: past 99,999 with the host's `manliness_max`, protocol 14), points earned u8 <= 14 (the game's table has 14 entries, `zRewardsMgr::upgradeSlotsPoints`), left u8 <= 15, spent i8 -15..15, moves u8 x 10 (0-7 <= 2, 8-9 <= 3), chests u8 <= 99 |
| `COUNTERS` (type 13), host only, 11 + 3 n + boxes bytes | scene u32 (a level ID), table u32, counters u8 <= 32, boxes u8 <= 8 (not both 0), n u8 <= counters; n x (index u8 < counters, ascending; value i16 -9999..9999); boxes x text u8 <= 16. The guest then checks the table against its own, each value against its counter's range and each text against its box's list (13.4) |

A field out of its range, a byte too many or too few, or a message from the
wrong side is a protocol violation. A 0.9 co-op copy (protocol 6) and this one
refuse each other at the handshake, each saying the other's game is a
different version; the co-op version code changes with it. `tssm_nettest`
checks every rule above, round trips from each side, a live session's
`PROGRESS` and `COUNTERS` both ways, the merging of `COUNTERS` that come
before the game takes one, and the fuzz loop has seeds of every new message.
The host clamps its own points earned to 14 as well.

### 13.7 Tests

`tools/coop_test.py` has a variant per fix (`scratch/fix14/all.sh` runs
them):

| Variant | What it shows |
|---|---|
| `far-area` | DE01: the host at the start, the guest at crates in a culled part: hits applied |
| `both-hit` | DE01, 40 ms lag: the host's spin and the guest's within half a second, in either order, fell the 2-health robot |
| `drive` | BB01: the guest's car breaks the pile of crates |
| `arena` | AM01: hits on spawned foggers applied, a fog breath hurts the guest and is drawn there, LB said at once |
| `boxes`, `boxes-resync` | BB02: the crate that fell breaks; crates broken in the guest's own world are whole and break again |
| `breakables` | TT01: the guest's karate breaks barrels on the host |
| `zap` | BB02: the lightning's hits applied |
| `tokens` | DE01: one count, Mindy teaches both the Bash, the guest's own progress back after |
| `maintoken`, `given` | DE01 main token ends the host's level; BB01 a script-given token counted |
| `upgrade` | DE01: the guest's pause-menu upgrade goes to the host's save; one with the menu closed is refused |
| `own-level` | BB02, following off: the host leaves, the guest's own progress is back, its crates' shiny objects are in its autosave after the session |
| `maintoken-death` | DE01: the host defeated 5 s into the guest's main-token reward: its level still ends; the guest's screen comes up after its own fade |
| `maintoken-stop` | DE01: the host stops hosting 1.75 s into the guest's main-token reward: the token's level signal still fires on the host with co-op off |
| `maintoken-fade` | DE01: the host defeated in the end fade after the guest's main-token reward: the hit is ignored as after the host's own reward, no level reset, both go to DE02 |
| `keep-reset` | DE01: the guest's level reset (a lost chance) in the shared level writes its block; leaving, the block it had before the host's world is put back |
| `arena-waves` | AM01: the guest's kills count "N left" down; the host's own counters end each wave (`TSSM_TEST_SEND`: the count to 1, then a decrement) and, after wave 3, the arena. Every count the host had for 100 ms and every change of its two boxes shows on the guest within 500 ms; the guest's own decrement of wave 1's counter is held, and it shows no wave text of its own |

Results (2026-11-11, x64 Release unless named, two copies on one PC; runs
and `summary.log` in the scratch folder `fix14/all`):

- On 86da58d's build all fifteen fail their own rows. `upgrade`,
  `maintoken-death` and `keep-reset` use test hooks that build lacks
  (`TSSM_TEST_UPGRADE`, `TSSM_TEST_HEALTH` 0, `TSSM_TEST_RESET`), so there
  their failures show only that; `own-level` fails there on its own (the
  guest's progress is never its own again while the session lasts).
- On this branch all fifteen pass (far-area 24/24, both-hit 23/23, drive
  24/24, arena 28/28, boxes 23/23, boxes-resync 23/23, breakables 22/22, zap
  23/23, tokens 25/25, maintoken 22/22, given 23/23, upgrade 23/23,
  own-level 23/23, maintoken-death 23/23, keep-reset 25/25). `tokens` failed
  once with the host's game left on DE01's task screen (it came late; the
  host now closes it at 1100 as the other DE01 fights do) and passed after.
  In `maintoken-death` the guest's own fade waited 2.0 s; it is cut short. In
  `keep-reset` the reset changed the block's hash and the kept block went
  back.
- Under 80 ms of lag (netsim) boxes, drive, tokens and boxes-resync pass
  (boxes-resync once failed its "quality fair" row with the cut's losses and
  passed again); the arena with a guest stalled 5 s passes; the arena under
  lag fails only its "everything drawn where the host had it" row (13.8).
  32-bit guests pass combat, tokens and arena; the 32-bit pair far-area.
- `tssm_nettest` 439 of 439 on x64 and x86 (2 million fuzz inputs too),
  `PROGRESS` with points earned 15 refused; `tssm_configtest` 19/19 on both;
  the GameCube `main.dol` sha1 `f772db7f38b9b55e27169822ed17184fa2dc2574`;
  `regress --quick` 22/22 on x86 and x64 (and on 86da58d's builds).
- The co-op set (de01, bb02, tt01, pt01, netsim, combat, respawn, host-death,
  bowl, host-paused, follow, stay, levels, look, persist, save, own-show,
  replay-show, look-flood, title, tab, kick, a 5 s cut, a 5 s guest stall, the
  four refusals), local co-op (BB02, DE01) and its nine lifetime variants
  pass on this build.
- `wrong-version` changes only the build's version salt; protocol 6 against
  7 is covered by `tssm_nettest`, and two real cross-build runs (this build
  against 86da58d's, each way, in BB02) were refused cleanly at the
  handshake.
- The challenges' counters (13.4), the same day: `arena-waves` on the build
  with the table and its log lines but without COUNTERS (7b9362e) fails all
  four of its rows: of the host's 32 counts that held 100 ms none reached the
  guest, whose counters stayed at their starts (50, 40, 30) where the host's
  ended at 0, but for wave 1's, 29 from the guest's own test decrement, and
  none of the host's 21 box changes ("Wave 1 Complete!" to "You
  Win!") showed on the guest. With COUNTERS it passes 27/27 (three runs, and
  a 32-bit guest): every count and box change on the guest at most 76 ms and
  59 ms after the host's, the guest's own decrement of wave 1's counter held,
  no wave text of its own. Under 80 ms of lag its counter and text rows pass
  (at most 172 and 197 ms later); that run, as the arena's, failed only the
  fling row of 13.8. The whole set passed again on the final build: the 16
  fix variants (one `arena-waves` run failed the fling row and passed on two
  reruns), the co-op set, local co-op and its nine lifetime variants, the
  netsim and 32-bit groups (`netsim-boxes-resync` failed its quality row in
  both runs: the 7 s cut's losses fall in the second half it measures; BB02
  has no counters), `tssm_nettest` 453/453 on both widths with 2 million fuzz
  inputs, `tssm_configtest` 19/19, `regress --quick` 22/22 on both widths and
  the GameCube `main.dol` (the hook in `xCounter.cpp`) still
  `f772db7f38b9b55e27169822ed17184fa2dc2574`.
- After the last review's fixes (a purchase believed within 66 of the
  guest's states of a paused one, the particle hooks behind
  `iCoopParticleWanted`, the held counters' other links logged, the fuzzer
  merging COUNTERS): the whole set again, with `maintoken-stop` (22/22: the
  token's signal fired 5.8 s after the take, 4.3 s after co-op was off). All
  pass but `netsim-arena-waves`'s fling row (13.8); `tssm_nettest` 454/454
  on both widths (1693 same-table merges in 2 million fuzz inputs); the
  arenas log three "not held" links, each a Decrement to the tick sound; the
  GameCube `main.dol` (the particle hooks) still
  `f772db7f38b9b55e27169822ed17184fa2dc2574`.

### 13.8 Limits

- In a challenge, the sounds of the host's scripts and counters (the tick as
  "N left" goes down, the jingle with "Wave n Complete!") and its camera at
  the end (the cages breaking) are the host's only; the guest sees the texts
  and counts, and is taken along by the host's end.
- Only counters a text shows are shared (13.4); other counters stay each
  game's own, as the levels' own logic needs.
- A token or chest the guest's own task shows or gives is believed within the
  bounds above; the host cannot check the task itself.
- The guest's save keeps nothing of the session: tokens and moves earned
  together are the host's save's (7.6). What it takes in its own level, the
  host elsewhere, is its own.
- In a level the guest followed the host to, the guest keeps the host's
  progress after the host has gone (following off) until it leaves that
  level; nothing it takes there counts, as its save keeps nothing of that
  level (5.7).
- Only the foggers' breath is drawn on the guest; other harmful particles of
  host-owned enemies (sparks, exhaust) hurt the guest but are drawn only on
  the host.
- A guest's hit on a breakable is applied with its attack's own event and the
  player's `{1, 9}` (the car's `{1, 1}`, the cruise bubble's `{1, 0}`), not
  the guest's exact parameter; every destructible checked takes it so.
- Mindy's lesson is believed when any token condition of the level holds on
  the shared count, not only the one before that lesson (TR02 has 10 and
  20); the levels' data teaches each move only past its own gate.
- A hit of the host's while an enemy reels from the guest's and its damage is
  off (part of some wound reactions) is still the game's own: ignored. The
  guest's is held in that case too.
- In an arena, an enemy flung out of a spawner (30-40 units a second) can be
  drawn a sample behind, up to 1.3 units, for a frame, under 80 ms of
  simulated lag and at times with a 32-bit guest; `--variant netsim --fight
  arena` fails a position row for that (1.16 units in the last run) while
  every fix row passes, and the 32-bit guest's arena failed it in some runs
  (it passed 28/28 in the last). Without lag the arena passes.
- `regress --quick` failed some of its frame rows on this PC earlier on
  2026-11-11, as did 86da58d's builds the same hour; it passed 22/22 on both
  later that day.
- Not tested over a real network yet; everything ran as two copies on one PC.

---

## 14. Co-op on the home network, across devices (protocol version 8)

The aim: a PC, a phone and a Switch on the same Wi-Fi see each other's games
in a list and join with the host's short code; over the internet, joining by
address stays as it is. Co-op stays two players, and a separate co-op build on
every platform (a PC zip, a co-op app beside the normal one on the phone, a
co-op `.nro` on the Switch), using the normal game's save and game-files
folders. The work is on branch `port/lan`, in steps; this section grows with
it. (Since 0.9.9 the released builds have co-op in the normal app and
`.nro` instead; see 14.4.)

### 14.1 One co-op version on every device

Up to protocol 7 the build ID was the git commit a tree was configured from
(2.5). The PC, Android and Switch branches are different commits, so they
would have refused each other as "a different version" with the same co-op
code, and a build directory that was not configured again kept an old ID.

**The fingerprint.** From protocol 8, `tools/coop_id.cmake` hashes the git
object IDs of what the two games must agree on:

- the trees `src/SB/Game`, `src/SB/Core/x`, `src/SB/Core/gc`, `include`,
  `src/rwsdk` and `src/dolphin` (the game code, with co-op's hooks in it);
- the files `iCoop*` (the service, the asset hash, the puppet, the shared
  world, combat, flow, looks and the challenges' counters, `iCoopHud.cpp`),
  `iNetProto.*`, `iNetSession.*`, `iNetWire.h`, `iNetDisc.*` (from the next
  step) and `iCutscene.cpp` (the cutscene wait both games keep in step,
  8.12), all in `src/SB/Core/pc`;
- the PC gameplay code for shared cheats and settings (`iCheats`, `iCheatsGame`,
  `iGameplayShared`), challenges (`iChallengeConfig`, `iChallenges`), replays
  (`iReplay`, `iReplayRules`), and ghosts (`iGhost`, `iGhostData`, `iGhostNet`,
  `iGhostSettings`, `iGhostFiles`, `iNetGhost`), including their headers.

Left out, because they do not change what the two games agree on:

- local co-op's files (`iCoopLocal*`): the pipe between two copies of one
  program on one PC, never between devices;
- librw: renderer code, and every PC configure applies the committed
  `tools/librw/*.patch` to it, so its state would give every PC build its own
  ID;
- the socket backends, `iNetCrypto.cpp` (checked against published test
  vectors on every platform), the GUI, the platform folders, the tests,
  tools, documents and build files.

A working-copy change to a covered file is mixed in by content (`git status`
first, so a file only touched does not count): a changed copy gets its own
ID, and two copies with the same change still match. Without git the
fingerprint is `unknown`, with a warning, and such a build plays only with
other `unknown` builds. No package is made from such a build: the release audit refuses
co-op version `5d04eb33` (the `unknown` ID), and each platform's build (the
Gradle CMake run too) must show that it found git.

The ID is computed at **build** time: the `tssm_coop_id` target runs the
script at every build and rewrites `coop_id.h` only when the text changes, so
nothing recompiles otherwise. The build ID is then the first 16 bytes of
SHA-256(`"tssm-coop build/2 <fingerprint> proto 8"`), and the co-op version
code its first 8 hex digits, as before. The script prints that code, so any
checkout can be checked by hand:

    cmake -DSRC=<repository> -P tools/coop_id.cmake

**The rule that keeps it equal:** an Android- or Switch-only change never
touches a covered file. Platform code in those files goes in on the co-op
branch under its `#ifdef`, as the random sources below do.

**Join codes.** The code alphabet (Crockford's base 32) has no O, I or L, so
protocol 8 reads them as 0, 1 and 1 on both sides, as it already dropped
spaces and dashes and ignored case (`iNet::normalize_code`). A typed password
goes through the same rule on both sides.

**Older versions.** A protocol 7 copy (the bug-fix zip) and a protocol 6 one
(the 0.9 zip) refuse this one at the handshake, and this one them, each
saying the other's game is a different version.

**The network core on the other platforms**, each under its `#ifdef`:

- Android: `arc4random_buf`. The APK's minimum is API 24 and `getrandom` is
  API 28, so `iNetCrypto.cpp` did not compile for it before (8.9).
- Switch: csrng, and the kernel-seeded `randomGet` if csrng cannot start
  (Horizon has no `/dev/urandom`; the log says so once); sockets IPv4 from the start; and
  `udp_wait` polls without waiting and sleeps 2 ms between polls, because a
  blocking BSD call holds one of libnx's few service sessions while it waits.

**The game-files code.** Next to the co-op version, the Co-op tab shows
"Game files: `1a2b3c4d`, 139 files": the first 8 hex digits of the game-files
hash this game last sent or checked, and how many files it covers, from the
first host or join on. The log says `coop: game files code CODE, N files`.
Two players refused for different game files can see whose differ. It is no
secret: every joining game sends the whole hash.

**Tests** (scratch folder `lan`):

- **The same ID everywhere.** Co-op version `8cb2fdc4` (fingerprint
  `a29c5e2f...`) from: the PC configure and build of `port/lan` 5b28282, x64
  and x86; `coop_id.cmake` on trial merges of `port/lan` into `port/android`
  15c3ddf and `port/switch` d914418 in scratch clones (1 conflict hunk in
  `gui/iGui.cpp`; 2 in `CMakeLists.txt` and `iConfigTable.cpp`; each side
  only added, both kept), with each tree's own copy of the script too, and
  on the Switch tree with devkitPro's MSYS2 git; a PC tree with librw
  patched by configure (21 files, 1,189 lines changed) and a clean one.
  Every copy of this build in the two-copy runs logged it (112 copies).
- **The real merges** (14.4): `port/lan` into `port/coop.android` and
  `port/coop.switch`, with the same hunks as the trial merges, both sides
  kept. Co-op version `021cbdd5` (fingerprint `1d64f69a...`) in the PC
  builds of `port/lan` (x64 and x86), in both of the co-op app's
  `libmain.so` and in `tssm-coop.elf`; the `unknown` code in none.
- **Changes:** a touched file, or a changed librw, socket backend, local
  co-op, crypto or GUI file, leaves the ID alone; a line added to a covered
  file or to the game code, or a new untracked `iNetDisc.cpp`, changes it,
  and the same line in two clones gives one ID; without git it is
  `unknown` (version code `5d04eb33`).
- `tssm_nettest` 477 of 477 on x64 and x86, and with ASan and UBSan; group
  [2e] has the known answers of the ID, the version code and the join-code
  rules, and the version refusal runs against HELLOs and hosts of protocol 7
  and 6. The built-in fuzz loop (2,000,000 inputs) and libFuzzer (671,068
  inputs in 120 s from 380 seeds, a new join-code target among them) found
  nothing.
- Against the real older programs, with `--variant wrong-version`: a
  protocol 7 guest (`release/coop`) and a protocol 6 guest
  (`release/coop-a2b25b8`) joining this host, and this guest joining each as
  host: 8 of 8 each, all four refused as "a different version".
- `-fsyntax-only` of the co-op files (17, `iCutscene.cpp` inside `iWad.cpp`)
  for `aarch64-linux-android24`, `armv7a-linux-androideabi24` (NDK r28) and
  devkitA64 with `__SWITCH__`: no errors; `iNetCrypto.cpp` and
  `iNetSockPosix.cpp` with `-Wall -Wextra`: no diagnostics. The same file on
  `port/coop.10` fails at API 24 (`getrandom`).
- The two-copy set (`scratch/lan/all.sh`): 66 runs, 1,359 of 1,359 checks
  (the fixes 18, online co-op 28, local co-op 2 and its lifetimes 9, the
  32-bit guest 5, the cross-version 4); `regress --quick` 22 of 22 at both
  widths. No firewall prompt. The game-files code differs between runs of
  different levels, as it should: each run's boot mod is in the hash.
- No decomp source changed, so the GameCube build is untouched.

### 14.2 Finding games on the home network

A host's game answers questions from its own home network, so a joiner can
list it without typing an address; the join is then the ordinary handshake,
with the host's code. This step is the Windows side and the network part; the
Co-op tab's list, the host buttons and the code pad are 14.3.
`iNetDisc.h/.cpp` holds the two messages, the
checks and the tables as pure code (fuzzed in-process, like `iNetProto`); the
I/O thread in `iCoop.cpp` owns the sockets.

**The two messages,** on UDP port **2172** (`kDiscPort`), never the game's
port, so the session parser never sees them and nobody forwards 2172:

| Message | Bytes | Layout (little-endian) |
|---|---|---|
| `DISCOVER` (joiner to port 2172) | exactly 128 | magic `TSDQ`, `disc_version` u8 = 1, flags u8 = 0, nonce[8], zero padding |
| `OFFER` (host to the question's source, unicast) | 45 to 60 | magic `TSDR`, `disc_version` u8 = 1, `proto_version` u16, nonce[8] (the question's), build ID's first 8 bytes, game-files hash's first 8 bytes, game port u16 (1024-65535), instance u32 (random per hosting, not 0), state u8 (0 waiting, 1 has a player), platform u8, scene u32 (0, or four of `A-Z 0-9`), name length u8 (1-16), the name (`name_valid`) |

- **The same prefix in every version:** magic, `disc_version`,
  `proto_version` and the nonce at offsets 0, 4, 5 and 7 of an `OFFER`. A
  version 1 `OFFER` is parsed strictly and canonically (it re-encodes byte
  for byte). An answer with a valid prefix, a known nonce and another
  `disc_version` is listed as "different version", with its address only.
  A question of a newer version (128 bytes, the same magic and nonce place)
  is answered with this version's `OFFER`, so a newer joiner still lists
  this host. A version 1 question must have flags 0 and all-zero padding.
- **Platform:** 1 Windows, 2 Android, 3 Switch, 4 Linux, 5 macOS. Any other
  value is listed as "other device", not dropped.
- **Not in the answer:** the code or password, or anything derived from it;
  any address (the datagram's source is the address); the partner's name or
  address; save data, positions, paths; the device's own name, account,
  serial or MAC; the commit. The name is the host's co-op name.
- **No amplification:** an answer (60 bytes at most) is always smaller than
  the question (128), and a newer version's must stay under 128 too.

**The host (responder).** It answers only while hosting with **Visible on
this network** on (`[coop] lan_visible`, on by default), never as a loopback
host (`[coop] bind = loopback`) and never as local co-op's host. Its socket
is IPv4, bound to `0.0.0.0:2172` with `SO_EXCLUSIVEADDRUSE` on Windows (no
other program can take the port), and no `SO_REUSEADDR` anywhere. If 2172
cannot be opened (another copy of the game, another program), hosting goes
on and the tab's status says that others can still join by address. Checks,
in order, each failure silent:

1. the size (128), the message (magic, version, flags, padding);
2. the source: IPv4, port 1024 or above, in 10/8, 172.16/12, 192.168/16 or
   169.254/16, **and** inside one of this device's own interface subnets
   (re-read every 10 s), but neither a subnet's network or broadcast address
   nor this device's own address, so a forged source cannot turn the answer
   into a broadcast or aim it at this device's sockets. Anything from the
   internet, for example through a port forwarded by mistake, gets nothing;
3. that address's rate: 2 answers a second, a burst of 4, from a table of 32
   addresses (the one heard from least lately is replaced);
4. everyone's rate: 20 answers a second.

A bucket keeps the time it has not yet turned into tokens, so packets that
come closer together than one token's time still add up to the full rate.

No allocation and no log line per packet; with `TSSM_COOP_LOG` a line every
5 s counts the answers and the drops (size, malformed, source, rate).

**The joiner (finder).** A search runs for a minute ("Search again" starts
another); hosting or joining ends it. Each second it sends one question (one
fresh nonce, from the system's random source) to: 255.255.255.255 and the
subnet broadcast of each interface, both every time (`disc_ask_targets`:
some systems take 255.255.255.255 into a VPN app's tunnel, others drop a
subnet broadcast), from a socket **bound to that interface's address** (so a
broadcast leaves by that interface and never by a VPN that holds the default
route); and to the last host joined
(`[coop] address`), but **only when that is a private IPv4 address**, so no
question ever goes to an internet host. An answer counts only if: it comes
from a private IPv4 address and from port 2172 (checked first, so strangers
cannot use up the rate); at most 64 are handled a second; it parses; and it
echoes one of the last 4 questions' nonces. The list holds 8 games, one row
per (address, game port, instance), so the same answer arriving over two
interfaces is one row, and at most 2 rows per address, so one device cannot
fill the list by changing its instance; a ninth is dropped; a row
goes 4 s after its last answer. Each row says **Ready** (same co-op version
and game files), **different version** or **different game files**, from
the two prefixes; the joiner's own game-files hash is taken when the search
starts.

**Interfaces** (`if_list` in the socket backends, filtered by
`iNetDisc.cpp`'s pure `if_filter`): up, hardware, broadcast-capable, neither
loopback nor point-to-point; their private IPv4 addresses with a prefix of 8
to 30 (not the network's own address or its broadcast, and only addresses in
use); a 169.254 address only on an adapter with no other (two devices on a
cable); at most 8.

- Windows: `GetAdaptersAddresses` and `GetIfEntry2`'s `HardwareInterface`
  (`iphlpapi`); tunnels, PPP and type 53 (the virtual adapters VPNs use)
  count as point-to-point. On the development PC that keeps the Wi-Fi
  adapter and leaves out the VPN adapter, which keeps `10.5.0.2/16` while
  disconnected. An adapter Windows does not mark as hardware is left out,
  so a PC whose address sits on a Hyper-V external switch finds no home
  network (LAN.txt says to join by address then).
- Android, Linux, macOS: `getifaddrs`, with `IFF_UP`, `IFF_RUNNING` and
  `IFF_BROADCAST`, without `IFF_POINTOPOINT` (tun VPNs) or `IFF_LOOPBACK`.
- Switch: nifm's one current network (`nifmGetCurrentIpConfigInfo`).

**Joining from the list** goes to the answer's source address and the game
port it gave. **The address is kept only once the session is up:** a join
from the tab (by address or from the list) writes `[coop] address` after
the host has proved the password, from the parsed numbers
(`192.168.0.23:2171`), never the typed text; a join that never connects
writes nothing. That is the one network value that reaches `config.ini`
(9, rule 14).

**Tests only** (loopback, so no test opens a socket the network or the
firewall sees):

| Variable | Meaning |
|---|---|
| `TSSM_COOP_LAN_PORT` | port: discovery on 127.0.0.1 at this port instead of 2172; the host answers 127.x sources only, and a loopback host is visible |
| `TSSM_COOP_LAN_TARGET` | `127.x.x.x[,...]` (with `TSSM_COOP_LAN_PORT`, up to 4): the finder asks these instead of broadcasting |

**The code** (for the Co-op tab, 14.3): `iCoopFindGames(on)`,
`iCoopGetFound`, `iCoopJoinFound(address, code, name)`,
`iCoopLanVisible` / `iCoopSetLanVisible`, `iCoopPlatformName`; the status's
`lanAnswering`, `lanNote` (why not visible, or why the list stays empty),
`finding` and `findLeftSec`. The tab's test actions (`TSSM_TEST_COOP_TAB`):
`find=on|off`, `pick=NAME`, `joinpicked`, `visible=on|off`.

**Tests:**

- `tssm_nettest` group [8]: both messages (every size, the magic, the
  versions, flags and padding, each field's range, the name rule, a NUL
  inside the name, trailing bytes, re-encoding); a newer version's offer
  listed as "different version" with its address only; an unknown platform
  listed as "other device"; the responder's silence for the internet, a
  private address on no network of this device, another subnet, a source
  port below 1024, loopback outside the test mode, IPv6 and every malformed
  question (with no rate-table work for it); one address's flood held to
  the burst and 2 a second, 40 addresses held to 20 a second, every answer
  smaller than its question; the finder's wrong nonce, the fifth question
  back, the wrong port and the internet dropped, the same answer twice one
  row, a ninth game dropped, expiry at 4 s, 64 answers a second; the
  interface filter over the development PC's recorded adapter list (Wi-Fi
  in, the VPN out, connected or not) and Android-style lists; the last-host
  probe skipped for public, IPv6, broadcast and loopback addresses; who is
  visible; and a responder and a finder over 127.0.0.1.
- Three fuzz targets (the messages; a question into a responder from a good
  source and four bad ones; an answer into a finder from the home network
  and the internet), in the built-in loop and libFuzzer, with seeds.
- `tools/coop_test.py --variant lan`: a guest finds the host through the
  finder (loopback test hooks), joins from the list with a wrong code
  (refused, nothing written), searches again and joins; a prober checks the
  host's answers and its silence for the hostile cases (the tool's
  help).

**Results** (scratch folder `lan`, co-op version `b5908be8`):

- `tssm_nettest` 739 of 739 on x64 and x86 (477 before), with ASan and
  UBSan, and with the 2,000,000-input built-in fuzz loop. libFuzzer:
  1,149,050 inputs in 181 s from 559 seeds, no finding.
- `--variant lan` 39 of 39, with the 64-bit guest and with the 32-bit one:
  the host listed as "Host (Windows, waiting), game port 24650: ready",
  joined from the list; one 48-byte answer to a good question, saying "has
  a player" once joined; silence for 9 kinds of malformed question and for
  source port 1000; 5 answers to 100 questions in a second from one
  address; the host's counters: answered 12, dropped for size 4, malformed
  5, source 1, rate 95.
- The two-copy set: 67 runs, 1,415 of 1,415 checks (online co-op 28, the
  fixes 17, local co-op 2 and its lifetimes 9, the 32-bit guest 5, the
  older versions 4, the list 2); 116 copies logged one co-op version. No
  firewall prompt.
- `-fsyntax-only` of the co-op files (18 now) for Android 24 (both ABIs) and
  devkitA64: no errors; `iNetCrypto.cpp`, `iNetDisc.cpp` and
  `iNetSockPosix.cpp` with `-Wall -Wextra`: no diagnostics.
- No decomp source changed, so the GameCube build is untouched.


### 14.3 The home-network tab

The Co-op tab (`gui/iGuiCoop.cpp`) on top of 14.2. With co-op off it shows,
under the player's name:

- **Join a game**: the list **Games on this network** and **Join by
  address** (folded; the internet's form, opened by itself when the game
  started in join mode without a password).
- **Host a game**: **Host on this network** and **Host over the internet**.

The players' guide is `docs/LAN.txt`; `HOSTING.txt` and `JOINING.txt` start
with a "same home network" part that points to it. All three are staged
beside the executable.

**The list.** The tab starts a search by itself when it opens with co-op off
(it was not drawn in the last frame, and more than half a second ago) and again when a
host or join ends; a search runs a minute, **Search again** starts another.
It stops once the tab is no longer drawn for three frames and half a
second (the overlay closed, another tab: `iGui::CoopFrame`, every frame; one
long frame, a load, while it is shown does not count), so the socket is open
only while the list is on screen. When a search that listed games ends, the
list says "The search ended after a minute: press Search again to look
again." instead of the checklist. A debug capture (`TSSM_GUI_CAPTURE`) starts none unless the loopback test
mode is on, so no capture run opens a network socket. Until the first answer
can be judged the header says "checking your game files...". Each row: the
host's name, its device (`iCoopPlatformName`), its level
(`iCoopSceneName`: the game's own name for the scene ID, "title screen" for
the menus, the four characters for an ID this game does not have, "not in a
level" for none), "waiting" or "has a player", and **Ready**, **Different
version**, **Different game files** or **Full**. Every network text is
drawn unformatted (`name_valid` names; scene IDs of `A-Z 0-9`). Rows are 1.7
font heights tall, 2.5 on a touch screen. The headers are plain text in a
header row, not cursor stops. A click, a tap or A on a controller picks a
row (the pick is checked against the list after the rows are drawn, so it
holds in the frame it is made). Picking a row that is not Ready says why in
a sentence:

| Row | The tab says |
|---|---|
| another version | "Different version: both need the same co-op version (yours `xxxxxxxx`, theirs `yyyyyyyy`)." The codes are the build prefixes' first 8 hex digits (`Found::build`), the same code the tab shows at its foot |
| other game files | "Different game files: both need the same release and region, and the same mods (or none). Game files codes: yours `xxxxxxxx`, theirs `yyyyyyyy`." |
| full | "This game already has two players. Co-op is for two." |
| a newer discovery version | "A newer co-op version: both need the same co-op version. Update this game to join it." (no Join: only its address is known) |

Join is still offered for a row that is not Ready; the handshake's refusal
then says why, as for a join by address (8.2).

**Joining.** A controller's A or a finger's tap on a Ready row opens the
code entry for that game at once (owner's test 2026-12-06: one press
fewer); a mouse click picks the row, and **Join** under the list, Start on
a controller while a row is picked, or a double click opens it: "Join NAME's game (Windows)", the code as typed in
large letters with a dash after every four (`XXXX-XXXX` before any), a **Join code** field and the
**code pad**. The pad opens by itself when the row was picked with a
controller (ImGui's last navigation came from a gamepad) or a finger (the
mouse source is a touch screen); **Code pad** opens it for a mouse. A mouse
and keyboard player just types: the field takes the keyboard focus.

- **The code pad:** a QWERTY keyboard (owner's test 2026-12-06): `1`-`0`,
  `Q`-`P`, `A`-`L`, `Z`-`M` in columns (1 Q A Z, 2 W S X, ...; a real
  keyboard's stagger would send the d-pad's down one key to the left, as
  ImGui scores a move down from the key's left edge). The letters a join
  code never has (I, L, O, U) are greyed and the controller's cursor passes
  over them; the rest stay where a keyboard has them. Then **Delete**,
  **Clear**, **Keyboard** and **Join**; at most 12 symbols (a longer
  password is typed). The keys fit the tab's width as well as its height.
  A controller's cursor starts on the first key. The d-pad moves (ImGui's navigation), A types, **B deletes**
  and on an empty code closes the pad, **Y** puts the keyboard in the field,
  **Start** joins (not while Back is held: Back+Start closes the overlay;
  not the Start that opened the entry, in the same frame).
  B, Y and Start are routed to the pad (`ImGui::Shortcut`, global route), so
  ImGui's own B does not drop the cursor. The pad scrolls into view when it
  opens.
- **The keyboard:** when the field becomes active the tab starts SDL's text
  input with `SDL_TEXTINPUT_TYPE_TEXT_PASSWORD_VISIBLE` (an Android keyboard
  neither learns nor suggests the code), capitals and no autocorrect; when it
  ends, the next field starts with the defaults again.
- The join goes through `iCoopJoinFound`: the listed address and game
  port, or the game kept when the entry opened (`iCoopKeepFound`), so the
  entry still joins after the search's minute ends and the list empties.
  The address form then holds that address and the code, and **Back** works
  as for a join by address. **Try again** after a list join the host
  refused opens the code entry again, empty, so a wrong code is not sent
  twice (each counts toward the host's lockout, 8.2); after no answer or a
  lost session it joins again with the same code. A refusal scrolls into view, as the view may
  still be where the pad was.
- The "Join by address" form opens by itself the first time the checklist
  shows.
- **The name pad:** **Name pad** beside "Your name" opens the same QWERTY
  keyboard for the name: every letter (small, or a capital after **Shift**;
  on by itself for the first letter), the digits and `. - _` after `M`,
  then **Shift**, **Space**, **Delete** and **Done**; at most 16
  characters. On a computer a controller's A on the name field opens it by
  itself (the field cannot be typed in without a keyboard). On a phone and
  the Switch every field of the tab opens its on-screen keyboard by a tap or
  A, with a small **Keyboard** button beside it for the system's (28). On
  a controller: A types, B deletes (on an empty name it closes the pad), Y
  is Shift, Start is done. One on-screen keyboard at a time: opening the
  name pad hides the code pad, and the code entry closes the name pad.

**Hosting.** **Host on this network** is one press: a new join code of 8
symbols (`K7QX-M2PD`, section 9 rule 6), "Visible on this network" on, the port `[coop] port`. **Host over the
internet** opens today's form (port, the code or a password of one's own,
**Start hosting**) and hosts with "Visible" off. While hosting the tab shows
the join code in large letters (a typed password is never shown), who others
see ("Others on this network see NAME (Windows) in their list"), the
**Visible on this network** checkbox (for this hosting; `[coop] lan_visible`
is for hosting from the start), this device's addresses on its home networks
with the game port ("On this network: 192.168.0.23:2171", from the interface
list of 14.2, read again every 10 s), and for internet hosting the port to
forward. On Android and the Switch it also says that leaving the game for
more than about 10 seconds ends the session.

**The code on screen** (`[coop] show_code`, on; Options: "When hosting on
this network, show the join code on screen"): while the host waits for a
player, the HUD layer draws "Join code: K7QX-M2PD" at the bottom right
of the picture, large, so a couch player reads it off the TV. Only for a
host that may be found on the network (the status's `lanHost`: never local
co-op's host, never a loopback host outside the loopback test mode) while
"Visible on this network" is on (so never for "Host over the internet"
unless it is ticked: a stream or a screen share shows no code), only for a
join code, hidden while the overlay is open and once a player is in.
The log says when it is shown or hidden, never the code.

**Texts** (constant):

| Situation | The tab says |
|---|---|
| no usable network | "No home network found: turn on Wi-Fi (or connect a cable). Over the internet you can still join by address." |
| nothing found for 5 s | "No games found yet. Check that:" both devices on the same Wi-Fi or network (not a guest network); the host is hosting, with "Visible on this network" ticked; any VPN is off (a VPN app on a phone: pause it); a PC host lets the game through Windows Firewall on private networks; a phone or Switch has Wi-Fi on. "Or join by address below: the host's Co-op tab shows it." |
| the search ended, games had been listed | "The search ended after a minute: press Search again to look again." |
| a host whose 2172 is taken | "Others on this network can't see this game automatically (port 2172 is in use by another program or another copy of the game). They can still join with the address below." |
| hosting, not visible | "Not in other devices' lists: they can still join with the address below." |
| a row | the table above |
| the phone or the Switch, hosting | "Leaving the game (Home, sleep) for more than about 10 seconds ends the session; the other player then joins again by themselves for a minute." |

"This phone is on mobile data" and "Wi-Fi is off (flight mode?)" need the
platforms' own network state and come with the phone (N4) and the Switch
(N5).

**The code** (`iCoop.h`): `iCoopFoundGame::version` and `::files` (the
host's codes; `Found` keeps both prefixes), the status's `lanHost`,
`lanAddressCount` and `lanAddresses`, `iCoopShowCodeEnabled` /
`iCoopSetShowCodeEnabled`, `iCoopThisPlatform`, and `iCoopSceneName` (game
side, in `iCoopPuppet.cpp`). `iGuiTestShot` (`gui/iGui.h`) writes one picture
of the overlay, or of the HUD layer alone, for the tests.

**The tab's test actions** (`TSSM_TEST_COOP_TAB`, up to 24 steps): besides
14.2's, `hostlan` (Host on this network; `host` is now the internet form's
Start hosting), `listed` (the rows in the log), `pick=NAME` (also logs the
row's sentence; it sets the pick directly, not through the row),
`click=NAME` and `tap=NAME` (a mouse click or a finger's tap on that row,
pushed as SDL mouse events, so the row's own widget picks it or not),
`joinpicked[=pad]` (the code entry, with the pad),
`pad=TEXT` (pressed on the pad's keys), `code=TEXT` (typed; the code field
lets go of the keyboard first, so either works in a later frame than
`joinpicked`), `joincode`, `padview` (whether the code pad, as last drawn, is
all on screen),
`vpad=a.right.b.start...` (a virtual SDL controller plugged in, pressing
those buttons 4 frames each with 4 between, then unplugged; its first press
only shows ImGui's cursor; once done the log names the pads' keys it
pressed, a test's own wrong code or name only), `open=on|off`
(the overlay), `shot=NAME` and `hudshot=NAME` (`TSSM_CAPTURE_DIR/NAME.png`).
No action logs a code. Every run of `tools/coop_test.py` sets
`TSSM_COOP_LAN_PORT` (the game port plus 100), so any search or visible host
in any run stays on 127.0.0.1. `tryagain` after a refused list join opens the
code entry again, as the button does.

**Tests** (`tools/coop_test.py`, all through the loopback test hooks; the
pictures in each run's `frames` folders):

- `lan`: both start with co-op off. The host presses **Host on this
  network** (its tab and the HUD's code captured). The guest's tab searches
  by itself and lists the host. Through the real widgets, a virtual
  controller moves down to the row and opens the code entry with A (its
  pad opens by itself), then types the first keys of a wrong code on the
  QWERTY pad (A on 1, right, A on 2, down, A on W, B deletes it: the log
  names `12W`); the rest on the pad's keys; refused (the list, the pad and the refusal
  captured). Back, the overlay closed (the search ends) and opened (the tab
  searches again); the test actions open the code entry, the search is
  stopped as when its minute ends (captured: "The search ended..."), and
  the right code on the pad and the controller's Start still join. Then 14.2's
  prober and the normal run's checks. The host's HUD code is shown while it
  waits and hidden once the guest is in; no code in either log or
  `config.ini`.
- `lan-pads` (owner's test 2026-12-06, items 1 and 2): a virtual
  controller's A on "Your name" opens the name pad (cursor on 1); down,
  right four times and A type a small `t` (1, Q, W, E, R, T), Start closes
  it, and the host knows the guest as `LanGuest`; a tap on the Ready row
  opens the code entry with its pad at once (no **Join**); the pad is all
  on screen; the host's 8-symbol code typed on the pad joins. Also with
  `--phone`.
- `lan-version`, `lan-files`: the row and its sentence with both codes;
  joining anyway is refused by the handshake. In `lan-version` a tap (SDL
  touch-mouse events) picks the row.
- `lan-full`: a third copy lists the host as "has a player", "Full", and its
  join is refused as full (after the client's own 6 s of asking again); the
  session goes on. A mouse click (SDL mouse events) picks the row.
- `lan-none`: the guest's list stays empty and shows the checklist; the
  host's discovery port is held by the test, so its tab says others can't
  see it; the guest joins by address.
- `lan-hidden`: **Host over the internet**: not listed; ticking **Visible on
  this network** lists it, unticking takes it off within 4 s; the guest
  joins by address. The host's corner code is shown only while it is
  visible.
- The 32-bit guest for `lan` and `lan-version`.
- Local co-op (`--variant local` and the lifetimes): Player 1's discovery
  test port gets questions while it waits and once Player 2 is in, and never
  answers; neither game's HUD shows a code.

**Results** (scratch folder `lan`, co-op version `431e1b19`):

- The six home-network variants: `lan` 46 of 46 with the 64-bit guest and
  with the 32-bit one; `lan-version` 9 of 9 (and with the 32-bit guest),
  `lan-files` 9 of 9, `lan-full` 13 of 13, `lan-none` 10 of 10,
  `lan-hidden` 10 of 10. Local co-op: 30 of 30 in BB02 and in DE01, each
  with 6 questions to Player 1 and no answer, and the 9 lifetime variants
  120 of 120.
- The two-copy set (`scratch/lan/all.sh`): 73 runs, 1,509 of 1,511 checks
  at the first pass (the list 152, the fixes 402 of 403, online co-op 613
  of 614, local co-op 60 and its lifetimes 120, the 32-bit guest 130, the
  older versions 32); the two misses, a timing row of `both-hit` and a
  same-moment position of `replay-show`, passed when run again (23 of 23,
  25 of 25). 127 copies logged one co-op version. No firewall prompt.
- `tssm_nettest` 742 of 742 on x64 and x86 (739 before), with ASan and
  UBSan, and with the 2,000,000-input built-in fuzz loop; libFuzzer 677,969
  inputs in 180 s, no finding. No message changed in this step.
- `-fsyntax-only` of the co-op files (18, `gui/iGuiCoop.cpp` among them)
  for Android 24 (both ABIs) and devkitA64: no errors.
- `regress --quick`: 19 of 22; the three frame comparisons fail, as they do
  on the build before 14.2 on this PC the same night.
- No decomp source changed, so the GameCube build is untouched.

**After the review** (scratch folder `lan/all-rev`, co-op version
`4db84e60`): the two-copy set again, 73 runs, 1,521 of 1,522 checks (`lan`
49 of 49 with the 64-bit guest and with the 32-bit one, `lan-version` 10,
`lan-files` 10, `lan-full` 14, `lan-none` 10, `lan-hidden` 11); the one
miss, the enemy's breath in `x86guest-arena` (it also misses now and then
on the bug-fix build), passed when run again (28 of 28). 127 copies logged
one co-op version, and `coop_id.cmake` gives the same. `tssm_nettest` 749
of 749 on x64 and x86 and with the 2,000,000-input fuzz loop; each of its
7 new rows fails on the code before the fixes. `-fsyntax-only` for Android
24 and devkitA64, strict `-Wall -Wextra` on the network core: no
diagnostic. `regress --quick` 19 of 22, the same three frame comparisons.
No firewall prompt.

### 14.4 The phone and the Switch

Since 0.9.9 the released app and `.nro` have co-op themselves: one download,
the normal package id, name, icon and updater. On the phone the Wi-Fi locks,
the network kind and the tab wording moved into the normal app, and the
save sharing below is no longer needed (the provider stays, for a co-op test
app installed earlier). The players' side is in `docs/LAN.txt`; the phone's
details in `docs/ANDROID.md` ("Co-op"), the Switch's below and in
`docs/SWITCH.md` ("Co-op on the home network"). The rest of this section
describes the separate co-op builds used for testing before 0.9.9.

Both were co-op builds of their own beside the normal game, on the normal
game's folders (8 of the plan, the user's decisions); the Switch's details
are in `docs/SWITCH.md` ("Co-op on the home network").

**The phone** (`port/coop.android`): the app `io.github.tssmport.game.coop`,
"TSSM co-op", installed beside the normal app `io.github.tssmport.game` and
signed with the same key. Its version name ends in the co-op version code,
as the Switch's does.

- The saves are the normal app's, which Android keeps private to it. The
  normal app (build 14, `port/android.int14`) shares them through
  `SaveShareProvider`, guarded by a signature permission, and every call
  checks the caller's certificate itself. The co-op app takes the save
  folder's one-copy lock through it, copies the saves into its own folder,
  plays on that copy with the unchanged save code, and sends each change
  back; the normal app writes it as the game does (temporary file, then
  replace, backups kept), and only over the file the co-op app last saw.
  A change not sent when co-op ends is sent at its next start, if the real
  save is still the one co-op last saw.
- `config.ini` is shared the same way: co-op starts from the normal app's at
  every start and sends its changes back over the file it started from.
- The game files are the normal app's folder, read where it is.
- Each app ends its process when its game quits from the menu, so the other
  can be opened at once.
- Overlay: three fingers on the screen, or Back+Start on a controller.
  Hosting on the home network needs Wi-Fi; on mobile data "Host on this
  network" is off.

**The Switch** (0.9.9 release, `switch` branch): co-op is part of `tssm.nro`
itself, with the normal name, icon, Updates section and `/switch/tssm/` folder
(saves, `config.ini`, game files, the log). The co-op version code is the
Co-op tab's; the NACP version is the plain release number, which the updater
compares. (The test program `tssm-coop.nro` of the 0.9.9 development, with its
own name, icon, `coop-log` folder and test kit, is not part of the release.)

- The program claims the save folder with a lock file held open for writing,
  so a second copy (one in title mode, one from the Album) closes.
- Sockets: six BSD sessions (three when six are refused), waits that never
  block, the sockets made again after sleep; the network thread off the
  game's core.
- The log server on TCP 28772 runs only under nxlink.
- Overlay: hold - and press +. The Wi-Fi safety text is in `LAN.txt` and
  `SWITCH.md`.

**What only the devices can show:** broadcast on the phone's and the
console's Wi-Fi, the keyboards' types, the time a co-op save takes on the
phone, the Quit-then-open-the-other case on the phone, whether Horizon
refuses the second write open, and the console's csrng, sessions and core.
Each platform's guide lists the first session's checks.

---

## 15. One world for host and guest (protocol version 9)

The aim: the level the guest plays is the host's level, as the host has it,
whatever the guest's own save says. Branch `port/coopsync`, on `port/lan`.
The work comes in steps, and this section grows with them: the host's level
block at every load (15.2) and solid shared things (15.3) came first, then
the level's state table (15.4), the guest's button presses (15.5), and Join
level from the title (15.6).

### 15.1 Why the two levels differed

- **A level's progress is a few switches in its save block.** When a level
  starts, `zGameSetup` reads the level's block from the game's in-memory save
  (`zSceneLoad`), then sends SceneBegin. The block holds only the things
  marked persistent: dispatchers, triggers, buttons, timers, counters,
  pickups (in all 28 levels: 234 dispatchers, 179 triggers, 6 buttons). The
  "after" world is mostly rebuilt by the dispatchers' SceneBegin links: a
  dispatcher switched on hides a wall and turns its collision off.
- **Up to protocol 8 the guest built every level from its own save.** A guest
  with less progress than the host got the level's "before" state. In PT01
  ("Welcome to Planktopolis... Minions") the host had pressed
  `SPIKEWALL_BUTTON_01`: on the guest the spikes' invisible hitboxes
  (`SPIKE_DAMAGE_SIMP_11..21`) stayed solid, the wall `WALL_DEST_SIMP_01`
  stayed up and the button unpressed, and the guest was defeated by spikes
  it could not see.
- **Shared platforms copied "shown" but not "solid"**, and breakables only
  "broken": a platform the host's level hid with its collision off was hidden
  but still solid on the guest.

### 15.2 The host's level block at every load

**What goes over.** The level's save block from the host's game: the game's
own 400-byte save client for the level (`xserializer.cpp`), or "none" when
the host's save has no block for it (a first visit).

**When.** At every load by the guest of a level the host is in or goes to,
at the guest's level-start barrier (`iCoopLevelStartBarrier`, between
`zGameInit` and `zGameSetup`):

- the host's level change (EV_LEVEL): before the guest's EV_READY, so both
  still start together;
- following the host, "Go to the host's level", and a reload to match (below);
- a portal of the guest's own into the level the host's newest state is in
  (at most 3 s old).

**How** (`iCoopState.cpp`):

1. The guest asks: EV_LEVEL_STATE_REQ (scene, request number) on the reliable
   channel, and waits for the block, keeping its window answering.
2. The host's game thread answers, only for the level it is in, at most one
   block every 250 ms:
   - at its own barrier (the host's level change, while it waits for the
     guest): the block its own `zSceneLoad` is about to read, copied from its
     buffer;
   - in a level it plays: the level as it is now, by the game's own
     `zSceneSave`; the host's player, counters and level blocks are copied
     aside first and put back after, so the host's buffer ends unchanged.
3. The host's I/O thread sends LEVEL_BLOCK in a datagram of its own (414
   bytes), again every 100 ms until the guest's EV_LEVEL_STATE_ACK, for 5 s
   at most. The guest's I/O thread takes only the block of the request it
   waits on.
4. The guest checks it (15.7), keeps its own block for the level aside, and
   writes the host's in. `zSceneLoad` then reads the host's block, and the
   level's own links rebuild the host's world: in PT01 the spikes and the
   wall hidden with their collision off, the hitboxes gone, the button
   pressed, the door's button on, the hint trigger off. The guest answers
   EV_LEVEL_STATE_ACK (taken, or refused).

The log says each step, for example
`tssm: coop: PT01: the host's level block taken (request 1, waited 29 ms, a
block, 211 persistent things, 2211 bits); the level starts as the host has
it`.

**The wait.** Normally one round trip. At most 5 s, stretched to 10 s while
the host's game reports a stall (its own load reports as one: on the host's
level change the guest can be loaded before the host is).

**When no block comes, or one is refused.** The guest loads with its own
block, and the level is "not synced". So is a level the guest was already in
when the session started or the host came (a reconnect counts as a new
session). In such a level the guest compares the level's persistent
dispatchers with the host's in the host's first state table message (15.4).
When one differs, the level loads again once ("Syncing the level with the
host..."), through its own portal, so the barrier takes the block, and the
guest is put beside the host. At most once per visit: if it still differs
after that, the level stays as it is (logged).

**The guest's save keeps nothing of it** (7.6, 13.3):

- the guest's own block for the level is kept aside before the host's goes
  in, and put back when the level is left (`iCoopKeepSceneSave`), also after
  the session ended and also when the guest follows the host on;
- no autosave runs in a level loaded from the host's block, and a save by
  hand there is refused, until the level is left;
- the first time the host is seen in such a level, `KeepOwnLevel` does not
  take the block again (it now holds the host's state); its pickups' own
  states are kept as before.

A level reset on the guest's own game (`zSceneReset`) saves the level as it
is and loads it again: it keeps the host's switches.

### 15.3 Solid shared things (WF_SOLID)

- The host's snapshot carries WF_SOLID (flag bit 6) for each shared mover
  (players collide with it: its `chkby` is not none) and breakable (its
  collision type is not none and players check it).
- The guest's copy of a mover takes it with its own CollisionOn or
  CollisionOff handler whenever it differs, quietly: the handler only, as
  `zEntEvent` calls it, without its links (their results come from the host).
- A breakable whole on both games is shown and solid as on the host: when
  the host's value changes, and once at arrival (a wall a dispatcher's link
  hid on the host). A change of the guest's own stays until the host's
  changes; one the guest broke itself stays broken (5.5).
- The host refuses a guest's hit on a breakable it has hidden: it would break
  it again and run its links.
- An enemy's WF_SOLID says whether players collide with it on the host (its
  `chkby` has the players' bit). The guest's copy runs no AI of its own, so
  an enemy that died on the host (its dead goal hides it and clears its
  `chkby`) was only hidden on the guest, its collision left on: a critter's
  touch hurts (`zEntPlayer.cpp`), so in PT01 the guest dropped where the
  host's jelly `JELLY_V3_ENEMY_1A` had died and was hit by nothing it could
  see. Now while the host's enemy has no players' collision, the copy's
  players' bit is taken (`MatchPlayers`), and given back when the host's has
  it again, or, for a copy that is shown, when the host's world stops being
  shown (the session over, or its states 3 s old) and the copy's own AI runs
  again (`GiveBackPlayers`). The rest of its collision stays as before. The
  guest's melee and SpongeBowl find enemies by tests of their own
  (`zEntPlayer.cpp`), not by this bit; a thrown thing collides as a player
  (`zThrown.cpp`), so Patrick's throws pass through such a copy, as they do
  through the host's enemy.

### 15.4 The level's state table: the host's changes while both play

The level block (15.2) covers how a level starts. While both play it, the
host's game changes things (a button pressed, a trigger used, a dispatcher
switched, its level reset after a lost chance), and the guest's game copies
those changes at once.

**Which things** (`iCoopState.cpp`). Both games make the same table when the
level starts, from the level's own data:

- every thing a link or a script's event of the level points at (a group's
  things, and its groups' things), every persistent thing, and every button
  (a guest's press names its button by its place in the table, 15.5; 25 of
  the 100 buttons of the 28 levels are neither persistent nor pointed at);
- of these kinds: buttons, triggers, dispatchers, scripts, timers, counters,
  conditionals, electric generators, hangables, steam vents, and the
  platforms and plain objects the shared table (5.2) does not take (not a
  breakable, not a thing Patrick throws);
- only the level's own: the scene also holds the in-game menu's counters,
  conditionals, timers and dispatchers (`mnui.HIP`, `mnuc.HIP`), and those
  stay each game's own (the level's own file is the one with its ENV);
- not the fields a camera's trigger writes: a link sent when the camera
  comes into or leaves a trigger (EnterCamera, ExitCamera) that shows, hides
  or switches a thing follows each game's own camera (PT01's goo surfaces,
  BB02's crowd and water, BB01's water park, PT03's sky). Those fields stay
  each game's own; a thing with no field left is not in the table. The log
  says how many: `tssm: coop: level PT01: 2 things a camera's trigger
  shows, hides or switches stay each game's own in that (0 of them left out
  of the table)`. Culling links (VisibilityCullOn/Off) change no field;
- by asset ID; both games hash the (type, ID) list and each thing's fields,
  and the guest takes nothing for another hash. At most 2,048 things; any
  past that stay each game's own, and the log says so.

PT01 has 324 (20 buttons, 54 triggers, 13 dispatchers, 35 platforms, 91
plain objects, 35 scripts, 25 timers, 7 counters, 6 conditionals, 20
generators, 18 vents). The log line: `tssm: coop: level PT01 state table: 324
things (...), table be4389df`.

**Five fields a thing**, each one bit, those that mean something for its kind:

| Field | Read as | Kinds |
|---|---|---|
| on | the base flag `enabled`: a dispatcher's switch, a trigger, timer or script on | all |
| shown | the entity's visible flag | platforms, plain objects, buttons, generators, hangables |
| solid | players collide with it: a platform's `chkby` (a breakaway platform at rest only: the collision it drops while it breaks under a player is each game's own), a plain object's collision type and `chkby`, a button's or a generator's `chkby` | platforms, plain objects, buttons, generators |
| active | a button pressed (or on its way down; not a pressure plate), a generator running | buttons, generators |
| vent off | a steam vent switched off (a running vent's cycle is each game's own) | vents |

**What goes over.** LEVEL_STATE: the scene, the table's hash and length, a
part number, a sequence number, and each field as a bit array, up to 1,024
things a part (658 bytes; two parts at most). The host's game checks every
thing once a frame while the guest is in its level, and sends a part when
something in it changed (at most every 50 ms), and every part every half
second anyway, in a datagram of its own. Every message is the whole state
of its part, so none is acknowledged: a lost one only delays a change, and
the guest takes only the newest of each part.

**How the guest takes it:**

- **In full** at the first message after it arrives in the level, after a
  reload, after a level reset of its own, and after a reconnect: every field
  it has otherwise is set as the host has it. Before anything is set, its
  own state of the level is kept aside, so its save keeps nothing of it
  (15.2).
- **After that, changes only**: a field is set only when the host's value
  changed since the guest last saw it. So a change the guest's own game made
  (a trigger it walked into, a button it pressed) stays until the host
  changes the same thing.
- **A generator the host's game switched** in this visit (not at the first
  message: there it is only how the host has it) runs as on the host from
  then on, every frame, while the host's messages come: the levels'
  looping scripts (TT01's arcs, PT01's bungee arcs) switch generators on both
  games, and the guest's own switching is undone at once, so the guest sees
  the host's cycle only, not both.
- **A press of the guest's the host refused** (15.5): every part is applied
  in full for 10 s, so the button and what its links and scripts switched
  on the guest's game go back to the host's.
- **Quietly**: each thing's own handler, as `zEntEvent` calls it, without its
  links (their results come from the host too): Enable and Disable;
  Visible and Invisible; CollisionOn and CollisionOff; a button's own Press
  handler (it goes down and shows pressed, its reset delay from then) and
  Unpress handler (back up); a generator's On and Off; a vent's SetStateOff
  and SetStateIdle. A thing is switched on before its other fields are set
  and off after them. A button on its way back up is pressed once it is up.
- At most 256 fields a frame; the rest the next frame.

**The check, and the reload.** A level the guest did not load from the
host's block (15.2) is checked against the host's first state message of the
visit (and of each session): when one of its persistent dispatchers is
switched otherwise than the host's, the level loads again once to take the
host's block ("Syncing the level with the host..."). Up to step 1 the guest
asked for the host's block for this check; the state table replaces that.

**Logged with `TSSM_COOP_LOG`** (tests): each change the host sends and each
field the guest sets (64 of each a visit), and every 2 s on the guest
`tssm: coop: state check: N of M things as the host has them; differ: ...; S
set, U not taken` (U: fields whose handler did not take the value).
`TSSM_TEST_STATE_LIST=1` lists the whole table at its making.

**Not in the table** (each game's own, as before): positions of platforms
that are not shared, timers and scripts while they run, counter values
(except those a text shows, 13.4), talk and task boxes, sounds, particles,
the camera, fog and the sky, and which parts of the level geometry are
drawn.

### 15.5 A guest's button press

Up to this step a button the guest pressed ran its links on the guest's
game only. In PT01 the button's script lowers the spikes, but the spikes are
platforms the host's game drives (5.2): they stayed up on both games, and the
guest's next drop onto them defeated it. Now the press goes to the host too
(`iCoopPress.cpp`).

**On the guest.** A hook in `zEntButton_Press` (PLATFORM_PC only; it returns
at once when co-op is off), where the game's own press is about to happen
(the attack's bits match the button's and the button is ready):

- the press goes on as ever: the guest sees the button's camera show and is
  teleported as the level says, and its own world changes at once;
- when the button is one of the level's state table (15.4), not a pressure
  plate, and the host's state for that table has come this visit, EV_PRESS
  goes to the host on the reliable channel: the table's hash, the button's
  place in it, the attack bits (the game's own mask: `0x8` the SpongeBowl,
  `0x40` and `0x80` Patrick's throws, ...), and the guest's player's place.

**On the host.** The checks, in this order (`iNet::press_answer`, pure, in
`tssm_nettest`):

1. its level and its state table;
2. a button of the table, not a pressure plate;
3. attack bits the guest's character makes (SpongeBob: melee, bounce, bash,
   SpongeBowl, cruise bubble, bungee; Patrick: melee, bungee, throws, smash,
   belly, cartwheel) and the button takes;
4. the button switched on, shown and solid on the host;
5. ready (`state` 0); else "pressed already";
6. the place in the event within 10 of a place of the guest's the host
   believed in the last 3 s (its states as they came), and none while the
   host ignores the guest's place after two moves faster than a player can
   within 2 s (5.4); else "not a place the guest was seen at". The guest's
   newest state alone is not enough: a button whose links teleport the
   presser at once (JK01's and JK02's TV buttons) moves the guest in the
   press's own frame, before the host reads the press;
7. within the attack's reach of the host's button plus 3 (7 for a hit from
   where the player is, 15 a bungee drop, 45 a throw, 60 the SpongeBowl, 150
   the cruise bubble); else "out of reach";
8. at most 4 presses a second.

A press the host refuses (but for "pressed already") leaves the button and
what its links changed on the guest's game only, and the host never changes
them; so the guest applies the host's state in full for the next 10 s
(15.4): the button goes back up and what its script switches there (within
those 10 s) goes back to the host's.

Then it presses its own button: the button's own Press event, as the host's
own press sends it, and the button's sound at the button (not the player's
one-liner). It answers EV_PRESS_ACK: pressed, or refused with the reason.
Both sides log it, for example `tssm: coop: press: the guest's press of thing
277 (dd7812d7, attack 00040, 14.4 away) applied in PT01: 8 events ran in its
scope, 3 of them not handled here`. The state table then brings the button
and what its links changed to the guest; what is the same there already
changes nothing.

**The partner's scope.** A hook at the top of `zEntEvent` (PLATFORM_PC only;
one flag test, and the flag is set only on a host while something of the
guest's press runs). The press runs "started by the partner": its Press
event and everything it sends on at once (links, groups, dispatchers,
counters, conditionals), and every script or timer it starts (Run or Reset)
with its own timed events and its end, until it stops or ends. A script or
timer the host's own game starts or stops again is the host's from then on.
One that runs already when the press's Run or Reset reaches it is not
started by it (a Run does not start a running script again) and stays the
host's: its later ControlOn or UnfreezePlayer are for the host's player and
are handled.
Inside the scope the host's game does not call the handler of an event meant
for its own player, camera or screen (the event's links still run, and each
of their targets is judged on its own):

| Target | Not handled in the partner's scope |
|---|---|
| Player | everything but GiveShinyObjects and GivePowerUp (one progress, 13.3): ControlOff/On, FreezePlayer/UnfreezePlayer, OutOfBounds, CelebrationAnimPlay, Visible/Invisible, SetLightKit, the Patty Wagon's engine, GiveHealth |
| Camera marker | everything but Enable and Disable: Switch, StartConversation, EndConversation |
| Portal | everything but Enable and Disable: TeleportPlayer |
| Dispatcher | everything but Enable, Disable, Reset, the music (MusicNewSong, MusicTempSong, MusicTempSongStop) and SceneBegin/End, RoomBegin/End: SetFollowCameraOrientation, Dispatcher_StoreCheckPoint, the pause and game states, fades, the HUD, PlayMovie, ForceSceneReset, the car's animations, FireCruiseBubble, sound and pad settings, camera shakes |
| Fly-through, camera tweak, talk box, screen fade, rumble (all three kinds), fog | everything but Enable and Disable (StartFade, StartRumbleEffect, StartConversation/EndConversation, TalkBox_StopWait, a fly-through's or a camera tweak's Run and Stop, fog On/Off) |
| Cutscene manager | everything but Enable, Disable and Preload |
| Task box | StartConversation, EndConversation (its state, such as TaskBox_SetSuccess, goes on) |
| NPC (Mindy) | StartConversation, EndConversation, MindyStart, MindyEnd |
| Boulder generator | LaunchBoulderAtPlayer (the presser's own game launches its own) |
| Platform | SetSkyDome |
| Environment | SetLightKit |

**Everything that changes the world runs**: platforms, plain objects,
buttons, triggers, dispatchers' switches, scripts, timers, counters,
conditionals, enemies (scared, switched on or off, killed), generators,
vents, boulders, particles, sounds and the music, text boxes, pickups,
teleport boxes (OpenTBox opens the box itself), the level geometry's
visibility counts (`JSPVisibilityIncrement/Decrement`, kept because they
come in pairs: dropping one half would leave the host's level drawn wrong).

**Where the list comes from.** Every (target kind, event) pair the 28 levels'
links and scripts send, with each DYNA thing resolved to its kind and targets
outside the level's file looked up in the packages loaded with it
(`scratch/coopsync/step3/scan3.py`, `scan3.txt`), and which of them a
button's Press reaches: at once, or through a script or timer it starts.
Reached from presses: camera Switch, StartConversation and EndConversation
(9 levels), the player's ControlOff and ControlOn (9 levels), TeleportPlayer
(7 levels), SetFollowCameraOrientation (2 levels), a talk box's
EndConversation (1 level) and rumbles (3 levels); all are in the table. What a
platform's or an enemy's later event (an arrival, a death) sends is out of
the scope and runs as the host's own: in the 28 levels that is one enemy's
Enable. The 11 links whose target is in no package the level loads are
never reached from a press.

**A button that is pressed already.** After the level block (15.2) and the
state table the guest's copy is pressed too, so its press cannot happen
(`state` is not 0). A press that crosses the host's own is refused as
"pressed already", and the state table sets the guest's button as the
host's.

**Not in this step** (each game's own, by decision): pressure plates (a
button pressed by standing on it) and triggers the guest walks into.

### 15.6 Join level from the title

A player who wants to join without a save of their own (a new device, the
phone, a brother who never played) no longer has to start a new game and
walk into a level first. In the Co-op tab at the title, one button takes
them into the host's level with the host's progress, and none of the
session's progress is ever saved on their device (`iCoopJoin.cpp`; the save
folder keeps only `coop_files.cache`, the game files check every co-op run
keeps there). Decided on
2026-11-16: the joiner has no save of its own in the session; the game's
own New Game without saving, with the host's progress in memory.

**Where and when.** In the Co-op tab's partner box, where "Go to the host's
level" is in a level, the same on the PC, the phone and the Switch. It shows
only to a connected guest whose game is at the title screen itself (none of
its load, save or options screens open):

| The button | When |
|---|---|
| "Join <host> in <level>" | the host plays a level this game has; under it: "Your game starts a new game without saving and goes to the host's level with the host's progress. Nothing of it is saved on this device." |
| "Join <host>", greyed: "The host is at the title. This lights up when they are in a level." | the host's game is at its title too |
| greyed: "Waiting for the host's game..." | nothing from the host for 3 s, or the host's game reports a stall (a load) |
| greyed: "The host's level can't be loaded by this game." | a level ID this game has no level for |
| "Getting the host's game...", greyed | pressed, until the parts come or the try ends |

On a phone the button is a finger's height and the tab's width, and scrolls
into view when it appears or the tab opens; the Switch's line says "A
joins."; a controller reaches it with the d-pad on every device.

**The title's own co-op step.** The title screen runs no game loop, so up to
this step a game there sent nothing and read nothing: the partner box and the
network list kept the last level. Now `zMenuLoop` calls `iCoopMenuFrame`
(PLATFORM_PC, before `zMenuUpdateMode`; at once back when co-op is off) on
both sides:

- this game's state goes out 30 times a second "at the title": the flag
  `PS_TITLE`, scene 0, nothing else; the partner box on the other side says
  "At the title", and a guest in a level does not follow a host there (it
  follows the host's next level as before);
- the partner's state comes in, so the tab knows the host's level;
- the partner's events are taken: its look is kept, the rest (about a level
  this game is not in) are dropped, so nothing waits unacknowledged;
- the network list's answers give no level, and its Level column says "at
  the title";
- while co-op is on, the title starts no attract movie (`zMenu.cpp`,
  PLATFORM_PC: `iCoopHoldsTitle`), and one that plays when co-op comes on
  (the Co-op tab opened over it) ends at once, as a skip would end it (the
  PC movie player, `iCoopCutsTitleMovie`): the movie stops the menu loop,
  and with it this step (the state going out, Join level's answer and its
  time limit).

**What a press does.**

1. **The request.** The guest sends `EV_JOIN_REQ` (the host's level as it saw
   it, a request number). The host's game thread makes two parts of its save
   as it is now, with the game's own save into its buffer and the buffer put
   back as it was after (as the live level block, 15.2): the progress
   (`PLYR`: tokens, shiny objects, chests, upgrade points spent, moves) and
   the menu counters (`CNTR`: the task list). Its I/O thread sends them
   (`SAVE_PART`, one datagram each) every 100 ms until the guest's
   `EV_JOIN_ACK`, 5 s at most. The host handles a request at most every 250
   ms (answered or not), only while the guest's newest state says it is at
   its title, and not one older than 10 s. The guest waits 5 s for them (10 s
   while the host's game reports a stall), and takes none that come after;
   if they do not come it stays at the title and the tab says "Couldn't
   reach the host's game. Try again." A request left when the title is left
   another way (the player's own save) is dropped there.
2. **The checks** (15.8), then the title is left the way the game's New Game
   does when the player picks not to save (`zSaveLoad.cpp`, state 11): no
   save slot (`currentGame` -1), autosave off, and the autosave's slot
   forgotten (`xsavegame.cpp`). The save buffer is as empty as the title
   left it (`zMain.cpp` wipes it before the title). A portal of co-op's own
   names the host's level, and `zMenuLoop` turns it into play.
3. **The host's progress goes in.** The menu's way into a level had no hook
   between `zGameInit` and `zGameSetup`; `iCoopGameStart` is it (PLATFORM_PC,
   at once back when co-op is off). The two parts go into the buffer (the task
   counters checked against this level's own list again), then the level
   start barrier takes the host's level block as at every arrival (15.2).
   `zGameSetup` loads them: the host's tokens, shiny objects, moves, health
   and chests, its task list, and the level as the host has it.
4. **The arrival** is a follow's: put beside the host after a second of plain
   play, the shared progress and the state table as for any guest. The host's
   level block is not sent with the parts: the level's own load asks for it,
   so it is never older than the load.

**No save, for the whole run.** From leaving the title until the game is
back at the title, the run is "joined from the title": it never autosaves
and its save screen closes with "you joined without a save: this game does
not save; the host's game saves for both", connected or not
(`iCoopNoAutoSave`, `iCoopNoSave`). There is no save slot either, so a check
missed would have nothing to write to, and nothing reaches the phone's save
provider.

**Afterwards.**

- The host changes level: the guest follows (7.2) and gets that level's
  block at the barrier.
- The host goes to its title: the guest stays in its level; its partner box
  says "At the title". When the host plays a level again, the guest follows
  it there (with following on).
- The session ends for good (the host leaves or stops, a kick, Leave, or the
  minute of joining again after a lost connection, 8.3, goes by): the guest's
  game goes back to the title, in plain play (not in a cutscene or a pause),
  by the game's own exit. The tab says there: "The session ended. Your game
  wasn't saved (you joined without a save)."
- The guest quits to the title by itself: as in the game. The run's mark
  ends at the title, and a next Join level starts clean.

**A guest that loaded its own save** (decision of 2026-11-16: still
allowed): as before, its save is not written in the session and its blocks
are put back. The menu's way into a level now also takes the host's level
block when that level is the host's (`iCoopGameStart`), as a level change in
play always did.

**In the log** (both sides): `tssm: coop: Join level pressed: asked the host
for its game (request 1; it is in PT01)`; on the host `the guest asked to
join this game from its title (request 1, it saw PT01); sent this game's
progress and task list for PT01` and the progress; on the guest `the host's
save parts taken (request 1, waited 49 ms, 1505 bits of progress); leaving
the title for PT01 as a new game without saving: no save slot, autosave
off`, `PT01: the host's progress is in this game's save buffer, and its task
list too (114 task counters)`, `arrived in PT01 from the title; its progress
as loaded: ...`, and at the end `the session is over; this game joined from
the title, without a save, so it goes back to the title`.

### 15.7 On the wire (protocol version 9)

| Message or event | From | Fields | Rules |
|---|---|---|---|
| `LEVEL_BLOCK` (type 14), 411 bytes | host | scene u32, request u16, layout hash u32, flags u8, 100 words u32 (little-endian) | a level ID; request not 0; flags only "has a block"; with a block its first bit set, without one every word 0; exactly 411 bytes |
| `EV_LEVEL_STATE_REQ` (12), 7 bytes | guest | scene, request u16 | a level ID; request not 0 |
| `EV_LEVEL_STATE_ACK` (13), 8 bytes | guest | scene, request u16, answer u8 | request not 0; answer 1 taken or 2 refused |
| snapshot flag `WF_SOLID` | host | bit 6 | bit 7 reserved, 0 |
| `LEVEL_STATE` (type 15), 15 + 5 x (n + 7) / 8 bytes (658 for a full part) | host | scene u32, table hash u32, things u16, part u8, sequence u32; then for each field (on, shown, solid, active, vent off) the part's n things' bits, thing i bit i % 8 of byte i / 8 | a level ID; things 1-2,048; part below (things + 1023) / 1024; n = the part's things (1,024 but the last); sequence not 0; no bit past the part's last thing; exactly that length |
| `EV_PRESS` (14), 27 bytes | guest | scene, table hash u32, place u16, attack bits u32, place (x, y, z) f32 | place below 2,048; attack bits not 0 and only the presses' (`0x281FF`); the place finite and within the world |
| `EV_PRESS_ACK` (15), 12 bytes | host | scene, table hash u32, place u16, answer u8 | place below 2,048; answer 1 pressed, 2 pressed already, 3 another level or table, 4 not a button, 5 another attack, 6 off, hidden or not solid, 7 out of reach, 8 too many, 9 not a place the guest was seen at |
| `SAVE_PART` (type 16), 342 or 414 bytes | host | request u16, part u8, scene u32, layout hash u32, then the part's words u32 (little-endian): 82 for the progress (`PLYR`, part 0), 100 for the menu counters (`CNTR`, part 1) | request not 0; part 0 or 1; a level ID; the progress's layout hash 0; the part's first bit set; exactly that length |
| `EV_JOIN_REQ` (16), 7 bytes | guest | scene, request u16 | a level ID; request not 0 |
| `EV_JOIN_ACK` (17), 8 bytes | guest | scene, request u16, answer u8 | request not 0; answer 1 taken or 2 refused |
| `PLAYER_STATE` flag `PS_TITLE` | both | bit 5 | with it the scene is 0 and no other flag is set; without it a level ID; bits 6-7 reserved, 0 |

Protocol 8 and 9 refuse each other at the handshake ("the host's game is a
different version"); the co-op version code changes with the protocol. The
PC, the phone app and the Switch `.nro` all update together.

### 15.8 Checks on the block, the state table, the presses and the save parts

The guest feeds the block to the game's own load, so nothing of it is used
before it passes these (`iNet::block_check`, pure, in `tssm_nettest`):

- only a block the guest asked for: its scene and request number, from the
  host, and the guest's current level;
- the layout hash: both games list the level's persistent things (type and
  ID, in the level's order; at the barrier fly-throughs and taxis count, as
  `zSceneSetup` marks them before `zSceneLoad`) and hash the list; another
  hash is refused;
- every value field, walked as `zSceneLoad` reads it, thing by thing with
  its kind's bits: the screen offsets finite and within 0.2; a pickup in one
  state at a time; a timer's state 0 or 1 and its time finite, from -10 s to
  its asset's longest plus a second; a counter's state 0 or 1 and its count
  within 9999; a task box's state 0-5 or 255 (the game's own "none"); a
  teleport box's player state 0-4, then set to 0 (outside: it was the
  host's player); a race timer's best time finite and within 100000;
- reads past the block's 3200 bits give 0, as the game's own do (DE01's
  pickups go past them).

A refused block is answered "refused" and logged with the check and the
thing; the level then loads from the guest's own block (15.2).

A state table message (`iNet::level_state_valid`, then the game) is taken
only for the guest's current level, with its own table's hash and length;
another table is ignored, logged once ("is not this level's") and counted
in the Co-op tab's "The host's level differs" line. Only the fields a
thing's kind uses are read. Of each part only the newest (by its sequence
number) is kept, so a flood leaves at most one part of each waiting a frame,
and the guest sets at most 256 fields a frame.

A guest's press (`iNet::press_answer`, then the game): its scene and table
hash must be the host's own before its place is looked up in the host's own
table; the attack bits are checked against the guest's character and the
button; its place is only compared with places of the guest's the host
believed (the last 3 s of its states, kept as they came: 512 at most);
four a second. The host's answer is logged on the guest, and a refusal
makes it apply the host's state in full for 10 s.

**The guest's mailboxes** (its I/O thread, `iNet::block_inbox_*`,
`part_inbox_*`, `state_inbox_*`, pure, in `tssm_nettest` [2j] and a fuzz
target): a level block is taken only for the request its game thread waits
on (scene and number), its first copy, once; save parts only for the
request waited on, each part once; a state part only when newer than the
last of its part. Later copies are dropped quietly, the rest ("not asked
for") logged 4 times a session; nothing that fails the message's own rules
is taken.

**Logs a peer can cause are capped**: the host's lines about the guest's
block requests and join requests at 24 a session each (and each request
handled counts against the 250 ms, answered or not), the guest's lines about
breakables set as on the host at 32 a level.

The host's save parts (Join level, 15.6), before the guest's game reads a
bit of them (`iNet::plyr_check`, `iNet::cntr_check`, pure, in
`tssm_nettest`):

- only parts the guest asked for: its newest request's number, both parts of
  it, from the host, for one level that this game has;
- the progress, as `zSceneLoad` reads it: shiny objects any count (a save
  made with `manliness_max` keeps more than 99,999), tokens at most 999, chests found and opened at most 1,980, upgrade points
  spent -15 to 15, each level's chests at most 99 and its pickups at most
  9,999, moves 0-7 at most 2 and the health ones (8 and 9) at most 3 (the
  game's maximum health is 3 more);
- the menu counters: the task counters' layout hash must be this game's own
  (the IDs of `TASK COUNTER GROUP`, 114 in the game's files), each counter's
  state 0 or 1 and its count within 9,999; the cheats the host's save keeps
  are set to 0 (the game ORs them into its own: the guest keeps its own and
  takes none of the host's);
- the bits the game never reads are set to 0, and reads past a part give 0,
  as the game's own do.

A refused part is answered "refused" and logged with the check; the guest
stays at the title ("The host's game sent progress this game can't use").
Task counters refused only at the level's load (the title had none to check
against) leave the game's own task list and are logged. The host's
`EV_JOIN_REQ` is answered at most every 250 ms, with a game's own save into
memory, and only from a level.

### 15.9 Tests

- `tssm_nettest` [2f]: both events from the guest only, request 0 and bad
  scenes refused; the reserved ids refused both ways; LEVEL_BLOCK round
  trips, its size, side, flags, first bit, "none", a block alone in a
  datagram reaching the guest's game; the checker's every rule (a NaN and an
  infinite timer, a task box state of 200, a pickup in two states, offsets
  of 0.25, a teleport box state of 5, reads past the block); the layout hash.
  The fuzz loop has a target for the checker and seeds of every new message.
- `TSSM_TEST_WATCH=first-last/every:id,...` logs the player and the listed
  objects' state (enabled, shown, collision, chkby, a button's state).
- The PT01 repro (`scratch/coopsync/repro/repro.py`, run on this branch's
  build): the host presses the spike button, enters the door's trigger,
  breaks the wall and resets its level; then it hosts and the guest comes
  in.
  - The guest in BB02 joins and follows the host into PT01: it takes the
    host's block in 29 ms. Its spike hitboxes, wall, button, door button and
    hint trigger are as the host's (the button pressed, the hitboxes and the
    wall hidden with their collision off). Dropped on the spikes' spot it
    lands on the ground at full health; put on the wall it falls through.
    With the protocol 8 build it stood on the wall and the spikes defeated
    it.
  - Both in PT01, the guest joins later: a second after, it finds 3 of the
    level's 10 dispatchers switched otherwise, loads the level again once
    (the block in 155 ms) and is put beside the host. The wall is hidden and
    not solid from the first snapshot (15.3). Its drops on the spikes, also
    after its own level reset, land on the ground at full health.
- First run of this step (two copies on one PC, `scratch/coopsync/step1`):
  BB02 22/22, PT01 23/23, DE01 follow 26/26 (with a 32-bit guest too),
  levels 44/44 (each level change takes the block, "none" on a first visit,
  in about 20 ms), breakables 22/22, boxes 23/23; protocol 8 and 9 refuse
  each other both ways (8/8 each); `tssm_nettest` 805/805 on x64 and x86 with
  2 million fuzz cases each, and under AddressSanitizer; `regress --quick`
  22/22; the GameCube `main.dol` unchanged (sha1 `f772db7f`).

- Step 2 (the state table, `scratch/coopsync/step2`): `tssm_nettest` [2g]:
  part counts and sizes (1, 1,024, 1,025 and 2,048 things; 658 bytes a full
  part), a thing's fields in and out, round trips, the wire layout, from the
  guest refused, cut short and one byte long refused, a part longer than its
  things say, no level, 0 and 2,049 things, a part past the last, sequence
  0, a bit past the last thing in each field, a full part beside a player's
  state, a part alone in a datagram reaching the guest's game; the guest's
  rule (`level_state_due`): in full, then changes only, a change of the
  guest's own kept, fields a kind does not use never due. The fuzz loop has
  a target for the rule and seeds of the message.
  `tools/coop_test.py` checks in every two-copy run that both games made the
  same state table, that the guest took the host's level state in full, and
  that every field it set took.
- The PT01 repro (`scratch/coopsync/step2/repro.py`):
  - Both in PT01, the host presses the spike button while the guest is
    there, then loses a life (its level reset): the guest's button goes
    down and shows pressed, the spike wall's dispatcher switches on, and
    after the host's reset the spike hitboxes' collision goes off on the
    guest's game as on the host's. The guest's drops on the spikes' spot
    after the press and after the reset land on the ground at full health.
  - Both in PT01, the guest joins later: the first state message shows 3 of
    the 10 persistent dispatchers switched otherwise, and the level loads
    again once (the block in 28 ms).
  - The guest in BB02 joins and follows the host into PT01: the block in
    23 ms, then the first state message sets the 11 things the host's game
    changed since it played the level.
  - Each game's table is the same thing by thing (`TSSM_TEST_STATE_LIST`).
    What the guest's own trigger set off (it falls through
    `ELEC_ARC_TRIG_01` on its way to the spikes, which hides three crates
    and starts a generator) stays its own, as the rule says.
- Final run of step 2 (co-op version `75d52f25`, `scratch/coopsync/step2/final`):
  `tssm_nettest` 840/840 on x64 and x86 with 2 million fuzz cases each, and
  under AddressSanitizer; `tssm_configtest` 19/19; BB02 24/24, PT01 25/25,
  DE01 follow 28/28 (with a 32-bit guest too), levels 46/46 (DE02's 1,125
  things in two parts), breakables 24/24, boxes 25/25; `regress --quick`
  22/22; the GameCube `main.dol` unchanged (sha1 `f772db7f`).
- Step 3 (the guest's presses, `scratch/coopsync/step3`): `tssm_nettest`
  [2h]: both events from their own side only, round trips, the wire layout,
  the place (2,048 refused), the attack bits (0 and every bit outside the
  presses' refused, each press bit taken), NaN, infinite and far places,
  eight presses in one message, every answer and nothing else; the host's
  rule: each character's bits, each attack's reach, each refusal, the
  order, NaN and negative distances. The fuzz loop has a target for the rule
  and seeds of both events.
  `tools/coop_test.py --variant press` (PT01): the guest (Patrick) presses
  `SPIKEWALL_BUTTON_01` with a throw (`TSSM_TEST_PRESS`, the game's own
  `zEntButton_Press`); the host's button goes down and its links run there
  (the spikes go down, `SPIKEWALL_DISP_01` switches on), while the host's
  player keeps its place, its control and its camera: ControlOff, the
  camera's StartConversation and Switch, then the script's later ControlOn,
  EndConversation, TeleportPlayer and SetFollowCameraOrientation are not
  handled there. The guest sees its own camera show and is teleported.
  `--variant press-pressed`: the host presses the button itself; the
  guest's copy goes down with the state table, its own press then does
  nothing, and a claim forced through the test hook (`TSSM_TEST_PRESS`'s
  `force`) is refused as "pressed already".
  `TSSM_TEST_WATCH`'s player line also gives its control and the camera.
- Final run of step 3 (co-op version `4101ea14`, `scratch/coopsync/step3/final`):
  `tssm_nettest` 901/901 on x64 and x86 with 2 million fuzz cases each, and
  under AddressSanitizer; `tssm_configtest` 19/19; BB02 24/24, PT01 25/25,
  DE01 follow 28/28 (with a 32-bit guest too), levels 46/46, breakables
  24/24, boxes 25/25, press 28/28 (with a 32-bit guest too), press-pressed
  27/27; protocol 8 and 9 refuse each other both ways (8/8 each); `regress
  --quick` 22/22; the GameCube `main.dol` unchanged (sha1 `f772db7f`).
- Step 4 (Join level, `scratch/coopsync/step4`): `tssm_nettest` [2i]: a state
  at the title (scene 0 only, no other flag; scene 0 without it refused),
  both events from the guest only, request 0, bad scenes, short, and every
  answer but taken and refused refused; each part's round trip, size, side,
  request, scene, first bit, the other part's number, a word past the
  progress, a layout on the progress, one byte long; a part alone in a
  datagram reaching the guest's game, and beside a state and a full pickup
  table; the progress check's every range (100,000 shiny objects, 1,000
  tokens, 1,981 chests, 16 points spent, 100 chests in a level, 10,000
  pickups, a move at 3, health at 4) and its clearing; the counters check
  (state 2, counts 10,000 and -10,000, the cheats set to 0, 200 counters read
  past the part). The fuzz loop has a target for both checks and seeds of
  the new messages and the title's state.
  `tools/coop_test.py --variant join-title` (PT01): both start at their
  titles and connect there; the guest's Join level is greyed ("The host is at
  the title") and the host sees the guest's state at the title; the host
  goes into PT01 from its title (`TSSM_TEST_SCENE` works there now), has its
  moves upgraded (`TSSM_TEST_POWERUP`) and presses `SPIKEWALL_BUTTON_01`; the
  guest's Join level lights up and is pressed: the parts are sent and taken,
  the guest's progress as loaded is the host's (moves 2), its task list goes
  in (114 task counters), PT01 loads from the host's level block with the
  button pressed, the guest is put beside the host, its autosave is skipped
  and its save folder holds no save (only `coop_files.cache`); when the host leaves, the guest goes back
  to its title and the tab says the session ended and nothing was saved.
  The tab is pictured greyed, lit and back at the title.
  `TSSM_TEST_COOP_TAB` actions `joinview` and `joinlevel`.
- Final run of step 4 (co-op version `9606bc2f`, `scratch/coopsync/step4/final`):
  `tssm_nettest` 956/956 on x64 and x86 with 2 million fuzz cases each, and
  under AddressSanitizer; `tssm_configtest` 19/19; BB02 24/24, PT01 25/25,
  DE01 follow 28/28 (with a 32-bit guest too), levels 46/46, breakables
  24/24, boxes 25/25, press 28/28, press-pressed 27/27, join-title 24/24
  (with a 32-bit guest too), title 10/10, tab 13/13, lan 51/51, stay 26/26;
  protocol 8 and 9 refuse each other both ways (8/8 each); `regress --quick`
  22/22; the GameCube `main.dol` unchanged (sha1 `f772db7f`). The phone's
  layout of the tab was looked at with the phone branch's touch switch
  (`TSSM_GUI_TOUCH`) on a scratch build: the button the tab's width and a
  finger's height, scrolled into view.

- Review fixes (15.11; co-op version `6de8a830`, `scratch/coopsync/fix`):
  `tssm_nettest` 986/986 on x64 and x86 with 2 million fuzz cases each, and
  under AddressSanitizer: [2h] the new answer "not a place the guest was seen
  at", [2j] the guest's mailboxes (a block or a part nobody asked for, an
  older request, another level, copies, a request given up on, a newer one
  before the older was taken, parts that are not valid, older and wrapping
  state numbers), a fuzz target for them against a model and the rig's
  delivered messages through them; `tssm_configtest` 19/19. The full
  two-copy set, 90 runs: all pass (2,009 rows), with `press-refused` 26/26
  (the guest's button back up, and the dispatcher its own script switched on
  6 s later off again), local BB02 30/30, keep-reset 27/27. The PT01 plan's
  runs (`scratch/coopsync/test/plan.py`): follow, already there, Join level
  from the title (also with a 32-bit guest), live press and reset, late join
  (also at 20% loss), the host's save, the session's end, an 8 s blackout,
  all pass; the title's attract movie that played when the guest's co-op
  came on ends ("the title's attract movie ends: co-op is on"), and a Join
  level press during a cut connection says "Couldn't reach" and a later one
  joins. The user's own path (the host's save from disk, Join level) 15/17
  twice: the guest lands on the ground at the spikes' spot (their hitboxes
  not solid) but is hit once on the way down: not by the arc its own trigger
  `ELEC_ARC_TRIG_01` starts, but by the host's dead jelly (fixed below). The
  tab-states run 11/13: every Join level row passes; its two rows of the
  home network's list do not (the list was read before the first answer
  came, and again while joined, when the tab does not search; the run's
  timing is fixed below). The parity runs of BB01, BB02, PT01, PT02, PT03, TT01, SC02 and DE02:
  the same table on both games, every level from the host's block, and at
  the end only timers and the guest's own walk-in triggers differ (BB01's
  BLUES_BROS_TIMER, BB02's SB_COMMENT_TRIG_01 and HELICAM_TRIG_01). `regress
  --quick` 19/22 twice: the three frame comparisons fail, as they do twice
  for port/lan's own builds run beside them (this PC was slower that day:
  3,300 frames in 64-70 s, 60 s when they passed); the rest pass. The
  GameCube `main.dol` unchanged (sha1 `f772db7f`).
- The guest's enemy collision (15.3, 15.11; co-op version `ba9db08a`,
  `scratch/coopsync/fix2`). The user path's hit, watched
  (`JELLY_V3_ENEMY_1A` added to the plan's watch): in the host's game the
  jelly that patrols near the spikes dies about frame 1,950 (its dying goal
  clears its `chkby`, then hides it where it lies, at the spikes' spot); the
  guest's copy was hidden there with its `chkby` still `18` (players and
  enemies), and the guest's drop onto it was the critter's touch
  (`zEntPlayer.cpp`'s CRITTER to BUCKETJELLY knock-back), knocking it about 3
  units away. A single-player game doing what the host does (plan.py's new
  `spdrop` case) has the jelly dead at that spot too, and its drop there at
  the guest's time is not hit. In the 17/17 run before the review fixes the
  host's jelly had lived on and patrolled elsewhere (when it dies is the
  level's own timing). With the fix the guest's copy keeps `chkby` `08`
  there: the user path 19/19 three times (16 checks and 3 rows of
  information, two of them the jelly), follow 17/17, Join level from the
  title 19/19, the single player drop 5/5. The tab-states run reads the list four times in each
  search and, after its first join, stops and lists again (the host now in
  PT01) before joining again: 16/16. `tssm_nettest` 986/986 with 2 million
  fuzz cases, `tssm_configtest` 19/19, local BB02 30/30, PT01 25/25, combat
  28/28, respawn 27/27, arena 30/30, tokens 27/27, join-title 24/24; bowl
  and both-hit each passed 1 of 3 and missed one row otherwise, for reasons
  the fix does not touch (found in the next pass, below): in bowl only one
  of the guest's applied bowls took the spinner's health (the others came
  while it spun, when its own code leaves it unhurt), so the spinner was
  still standing when it defeated the guest, whose bowls then stopped (no
  copy lost its collision in those runs); in both-hit the host's spin once
  missed the walking robot (the robot's first hit reaction, which the check
  took for the host's hit, was the guest's), and once the guest's first
  spin came 566 ms after that reaction, outside the check's 500 ms (the
  passing runs 433 to 472 ms; the robot's copy loses its collision only as
  it dies).
  `regress --quick` 22/22 for this branch and 22/22 for
  port/lan's builds beside it, 3,300 frames in 61 s each and no sound device
  lost (in the 19/22 runs Windows reported 1 to 4 sound devices removed in
  each run, on both branches, with the slow frames). The GameCube
  `main.dol` unchanged (sha1 `f772db7f`).
- The review of that pass (co-op version `aaef4652`, from that build's
  uncommitted files; the committed `ebd0ce2` gives `7ca0a5c5`;
  `scratch/coopsync/fix3`). The host's line for a guest's applied hit now
  gives the enemy's health before and after (its `HealthRatio`) and how long
  before it the host's own last hit on it landed. In bowl the spinner has 4
  health: `1.00 to 0.25`, then twice `0.25 to 0.25` (bowls that came while
  it spun, anim `b142ff17`: its spin attack's goal takes its SpongeBowl
  vulnerability, `zNMETypeStdSpinner.cpp`, as in a single-player game),
  then defeated. So the bowl run's guest now keeps its health
  (`TSSM_TEST_HEALTH_KEEP`, as the other fights' bystanders do) and bowls
  until the spinner is down: 27/27 three times. both-hit: the check takes
  the host's hit from its own landed line, and the time between the two
  hits from the second one's line (the enemies' game time), in either
  order; the guest spins from its 1435 (15 frames earlier), so its claim
  comes while the robot still reels from the host's spin and lands as that
  ends, 449 to 454 ms after it (held 49 to 183 ms); the host is placed
  beside the robot through its spin: 25/25 three times. A shown copy gets
  its players' bit back when the host's world stops being shown (15.3); in
  the runs where it stops (stay, the 5 s blackout) no shown copy had lost
  it. The tab-states check takes, after the stop, the first read that lists
  the host (as the plan says): 16/16. Again: the user path 19/19 three
  times, follow 17/17, Join level from the title 19/19 twice (a first run
  9/18: the host's game ran at 34 ms a frame then, so the guest joined about
  5 s after its scripted press; 16.7 ms in the two runs after),
  `tssm_nettest` 986/986 on x64 and x86 with 2 million fuzz cases each,
  `tssm_configtest` 19/19 on both, combat 28/28, arena 30/30, far-area
  26/26, PT01 25/25, stay 26/26, blackout 31/31, join-title 24/24; 26 copies
  logged one co-op version.

### 15.10 Limits of this step

- **What the guest's own game sets off stays its own** until the host's
  game changes the same thing: a trigger it walks into and a pressure plate
  it stands on (by decision, a later step). A button it presses goes to the
  host (15.5); one the host refuses goes back up on the guest, with what its
  script switched in the next 10 s (a script that runs longer can switch a
  thing on the guest's game later, until the host changes it).
- **A counter puzzle can end otherwise on the guest.** The guest's own press
  chain counts on the guest's own counters, which do not see the host's
  presses (the state table sets a button's state without its links): with
  presses from both players in PT03's counter puzzles the guest's game can
  reach a result the host's never has, and it stays until the host changes
  the same things. A result decided on the host reaches the guest.
- **A timer's own loop that hides and shows things** (SC02's water
  reflections, `WATER_XBOX_GROUP`) runs on both games and the host's changes
  come on top: they flip on the guest. Only how they look.
- **A press's attack bits are checked against the guest's character, not
  its learned moves** (a changed guest could claim a cruise-bubble press it
  has not learned), as a hit's are (`EV_HIT`).
- **Scripts and timers run on each game**; the table copies only whether
  they are on. A level-start script still running on the guest (the guest
  came later) can switch a thing the host has switched back since; it stays
  so on the guest until the host changes it again.
- **Things moved by the guest's own trigger** (the ambush crates in PT01
  above) differ until the host changes them.
- **A press runs on the host as the host's level has it.** A conditional its
  links evaluate reads the host's game (its player, its counts); the
  partner's scope covers what the press and the scripts and timers it starts
  send, not what a platform or an enemy sends later when it arrives or dies.
- **A script the guest's press starts that the host's own game then runs
  again** (two senders of one Run) is the host's from then on (15.5); one
  the press starts and the host's own game never touches is the partner's
  until it stops or ends.
- **One-time hints and triggers the host used are used up for the guest
  too**: the level is the host's.
- A guest already in the host's level, with other switches, loads it once
  more when the host's first state message comes, and is put beside the
  host.
- On the host's level change both games wait for the block at the barrier:
  one round trip; at most 5 s more on a bad connection, then the level is
  checked and loaded again once.
- After a level loaded from the host's block, the guest's pickup bookkeeping
  (`PutPicksBack`) counts the host's pickups as the guest's own. It matters
  only if the host leaves while the guest stays (following off).
- **Join level** (15.6): the task list comes once, at the join. What the
  host's game marks done later reaches the guest's task list only through
  the levels' own blocks, not its pause menu's list. Tokens, shiny objects
  and moves follow the host all along (13.3).
- Join level is offered at the title screen itself only: not from its load,
  save or options screens, and not in a level (where "Go to the host's level"
  is).
- A guest that joined from the title and whose host goes to its title stays
  in its level; there is no save to go back to, so when the session ends it
  goes to the title, not on alone.
- While co-op is on, the title plays no attract movie (15.6).

### 15.11 Review fixes

The tests of the whole step (`scratch/coopsync/test`) and a gameplay and a
security review found these; all fixed on `port/coopsync` (the details in
the sections named):

- **A guest's press refused for the wrong reason, or refused at all**, when
  the guest moved twice within 2 s, or when the button's own links teleport
  the presser in the press's frame (JK01, JK02): the host now compares the
  press with the guest's places of the last 3 s, and "not a place the guest
  was seen at" has an answer of its own (15.5).
- **A refused press left the guest's world different for good**: the guest
  applies the host's state in full for 10 s (15.4, 15.5).
- **What each game's camera shows or hides was copied from the host's
  camera** (PT01's goo with its collision, BB02's crowd and water): those
  fields are out of the table (15.4). SC02's water reflections, which flip by
  a timer's own loop, stay a limit (15.10).
- **A generator a looping script switches ran two cycles on the guest** (its
  own and the host's): it runs the host's once the host switched it (15.4).
- **An enemy that died on the host still hurt the guest**, unseen: its copy
  was hidden but kept the players' collision, and a critter's touch is a hit
  (the user's own path, PT01's jelly at the spikes' spot). The copy now takes
  the players' collision as the host's enemy has it (15.3), and a shown copy
  gets it back when the host's world stops being shown.
- **The host's line for a guest's applied hit did not say whether the
  enemy was hurt**: it gives the enemy's health before and after, and how
  long after the host's own last hit it came (15.9).
- **A host could be left without control**: a guest's press that ran a
  script the host's game was already running marked it as the partner's, so
  its ControlOn for the host's player was not handled; now only a script the
  press starts is (15.5). The scope's depth can no longer go below 0.
- **The title's attract movie stopped Join level's step**: no attract movie
  while co-op is on, and one playing when co-op comes on ends (15.6).
- **Join level**: the host answers only a guest at its title, and counts every
  request against its 250 ms; a request left when the title was left another
  way is dropped; parts that come after the time limit are not taken (15.6).
- **Logs a peer could fill**: capped (15.8).
- **The I/O thread's checks of blocks and parts nobody asked for** are pure
  functions now, with `tssm_nettest` cases and a fuzz target (15.8).
- **Tests**: `coop_test.py`'s keep-reset check reads protocol 9's line; local
  BB02's checks start after Player 2's first half second of the host's world
  (Player 2 now skips its own opening, which Player 1's block marks used); the
  press runs put the guest in place once and leave out sync moments right
  after a game's stall; a new `--variant press-refused`. The bowl run's
  guest keeps its health; both-hit takes the host's own landed hit and
  either order (15.9).

### 15.12 A guest's hit on a mover or a plain object (protocol version 15)

Owner's test 2026-12-06: the guest's Bash did not flip DE01's flip platforms
(`FLIPPLAT_MECH_01..06`, platforms of subtype 4 whose Bash links run
themselves and their pillar). The guest's copy of a mover is posed from the
host's snapshots (5.5), so its own links ran but moved nothing, and only
enemies, breakables (13.2) and buttons (15.5) were claimed. The same held
for every mover or plain object a hit starts, by the level data:
`WOODPLAT_SIMP_01/02` and `TOWER_1_COLLAPSE_SIMP` (DE01), DE02's sign
platforms, BB01's motorist platform, BB03's door and organ platform, JK01's
toaster, PT01/PT03's eye and paddle wheels, PT02's domino statue, TR02/TR03's
sea-monster heads, the eyestalk boss and the bridge paddle, B401's table.

- **Guest.** `zEntEvent` (a `PLATFORM_PC` block in `xEvent.cpp`, one flag
  test while co-op is off): an event with no sender (the game's own code
  sent it: an attack's hit, a throw's, the cruise bubble's), or one this
  player's SpongeBowl ball sent (since 26.1), that is one of
  the game's hit events (`HE_*`: the plain hit, melee, bounce, Bash, bowl,
  slam, throw, cruise bubble, cartwheel), to an enabled entity with a link
  that starts on it, is also asked of the host when the thing is a mover of
  the shared table the host's snapshots pose (`THT_WORLD`), or a plain
  object or platform of the state table (`THT_STATE`). One claim per thing
  and hit event in 250 ms. The guest's own event goes on, as a button press
  does.
- **EV_THING_HIT** (guest to host, 25 bytes): the scene, the table's hash,
  the thing's place in it, the hit event, the table kind, and the guest
  player's place.
- **Host** (`thing_hit_answer`, pure, with `tssm_nettest` cases): its level
  and table; a mover with no destructible (`THT_WORLD`) or a plain object or
  platform that is no shared thing (`THT_STATE`); a link of the thing's
  starts on that hit; enabled, shown (the host's own camera's cull does not
  count) and taking attacks (`moreFlags` 0x10, or a plain object:
  `zEntPlayer`'s own test); the guest's place one it was believed at in the
  last few seconds and the guest not defeated, paused or in a cutscene;
  within the hit's reach of the thing's bound (as a press's: 7, a throw 45,
  the bowl 60, the cruise bubble 150, and 3 of slack); four claims a second
  with the presses, and one per thing and hit event in 250 ms. Then the
  host's own thing gets the hit (with zEntPlayer's `{ 1, 9 }`) in the
  partner's scope (15.5), so its links run once and nothing meant for the
  host's player, camera or screen is handled. The snapshots and the state
  table bring the result to the guest. A state table thing's claim is
  answered with EV_PRESS_ACK (its place, a `PRA_*`), and a refused one makes
  the guest apply the host's state in full for 10 s, as a refused press.
- **Tests**: `coop_test.py --variant thing-hit` (DE01): the guest bashes
  `FLIPPLAT_MECH_03` (`TSSM_TEST_EVENT`'s `bash`, the Bash's own hit event
  from below) and then `WOODPLAT_SIMP_01` standing on it; the platform turns
  on both games (`TSSM_TEST_WATCH` now logs each object's up axis) and the
  wood platform is gone on the host. `--variant thing-hit-bowl` (PT01, 26.1):
  the guest's SpongeBowl ball hits `SECRET_PADDLE_MECH_01`.

## 16. On the 0.9.4 base: one set of Xbox extras for both games (protocol version 10)

Co-op now runs on the port's 0.9.4 game (`port/lan.094`): the Xbox extras, the
Xbox water, GameCube files, mouse look, the launcher with every tab. The game
code both players share changed, so the co-op version did too, and one new
event went on the wire.

### 16.1 Which extras the guest takes, and which stay its own

| `[extras]` | What it changes | In co-op |
|---|---|---|
| `frame_lock` | six levels run at 30 frames a second or at the cap | the host's |
| `spotlights` | which lights are on in BB02, B401 and TT01 | the host's |
| `crowds` | whether the crowds of BB01 and BB02 move | the host's |
| `water` | how the water is drawn | each player's own |
| `glow` | how the glow is drawn | each player's own |

The first three change what a level's objects do, or when; the host's game
owns the world, so the guest's game runs them the host's way while it is
joined (`iCoopExtras.cpp`). The last two are only drawn.

- **The host says** (`EV_EXTRAS`, a reliable event): its three settings now,
  and the ones its level loaded with. Once a session, as soon as a guest is
  in, and again when a setting changes or it has loaded another level (at most
  every 250 ms).
- **The guest takes them for the session** (`iExtrasSessionSet`, `iExtras.h`):
  `iExtrasSetting` answers with the host's choice instead of config.ini's.
  The frame lock follows at once; the spotlights and the crowds when a level
  loads, as when the player changes them in Settings. The guest's config.ini
  is never written. The Settings tab's rows stay the player's own and say
  under each of the three that the host's choice is in use.
- **No level of the host's loads before they came.** Following the host and
  Join level both wait for the first `EV_EXTRAS` of the session
  (`iCoopExtrasHeard`); events are delivered in order and the host queues it
  before anything else of the session, so the wait is a frame or two.
- **A guest already in the host's level** loaded it its own way. When that
  level is one where it matters (BB01, BB02, B401, TT01:
  `iExtrasSceneDiffers`) and its spotlights or crowds are not the ones the
  host's level loaded with, the guest's level loads again, once a visit, the
  way 15.2's reload does ("Loading the level again with the host's Xbox
  extras..."). It waits for plain play (no cutscene, pause or defeat) and
  gives up after 30 s.
- **Given back when the session ends**: the player's own settings answer
  again, the frame lock at once and the other two from the next level. A
  guest that is joining again by itself keeps the host's until the new
  session's `EV_EXTRAS`.
- Both games need the same game files to play together at all (4.4), so the
  same settings give the same level on both.

### 16.2 On the wire (protocol version 10)

| Event | From | Fields | Rules |
|---|---|---|---|
| `EV_EXTRAS` (18), 7 bytes | host | scene u32, settings u8, level's u8 | scene a level ID, or 0 for a host at its title; each mask only bits 0-2 (`XB_FRAME_LOCK`, `XB_SPOTLIGHTS`, `XB_CROWDS`; set is Xbox) |

Refused from a guest, by the parser and the encoder. The guest keeps the
newest (`extras_inbox_take`: three stores) and compares the event's scene
with its own; nothing else of it is used. What a hostile host can do with it
is what its own settings can: choose between two versions the game has. The
one costly thing, the reload, is once a visit.

Protocol 9 and 10 refuse each other at the handshake. PC, phone and Switch
update together, as before.

### 16.3 The rest of 0.9.4 in co-op

- **The Co-op tab is a row of the shared tab list** (`gui/iGuiTabs.cpp`), so
  the launcher shows it too. Before the game runs it has the tab's switches
  (config.ini's `[coop]`) and the co-op version; hosting and joining need the
  running game (its files checked, a level to be in) and say so in one line.
  The overlay opens it by name (`iGui::TabFind("coop", 4)`).
- **Mouse look** is each player's own, as the camera always was: nothing of
  it is sent. Escape and F2 free the pointer as in single-player; a pause is
  still each game's own (the other player sees it in the state's flags).
- **The Xbox water draws the partner** where it draws the player: in the
  refraction (`iXboxWaterSetPartnerDraw`, filled by `iCoopPuppet.cpp`), so a
  partner wading in the water keeps their legs. The reflection draws neither
  player, as on the Xbox.
- **The save screens' words** (`[game] save_text`) are each game's own text.
  A joined guest does not save, so its screens with them do not come up.
- **A mod's level without a HOP** loads as in single-player; both players
  need the same files, as for any mod.

### 16.4 Tests

`tssm_nettest`: the event's round trip, each field's rule, the other side
refused, the inbox, and the fuzz target's invariant. `tools/coop_test.py
--extras HOST:GUEST` gives the two copies different settings and checks that
the host's are in force on the guest, that the last level both loaded has the
same three on both, the one reload, the guest's untouched config.ini, and the
settings back after the session.

## 17. On 0.9.9: the host's cheats and gameplay changes (protocol version 12)

Co-op moved from the 0.9.7 local line onto 0.9.9's game (`v099-coop`, from `v099-dev` with
0.9.8 as published). The game code both players share changed, so the co-op version changed,
and the protocol is 12: a 0.9.7 or older co-op build and this one refuse each other at the
handshake, and PC, phone and Switch update together, as before.

### 17.1 What the guest takes from the host

`EV_EXTRAS` has carried the host's `iCheatsShared` record (24 bytes, `iCheats.h`) since
protocol 11: the port's cheats, the game's cheat word, the Extras items and the points
multiplier. The guest follows it for the session, does not re-enter codes (so no unlock,
point cost or one-time effect happens again) and has its own back when the session ends
(`iCheatsGameReleaseHost`). Protocol 12 fills the rest of the record's port word:

| Setting | Bits of `port` | In co-op |
|---|---|---|
| `[cheats] no_damage`, `fly`, `unlock_extras` | 0-2 | the host's |
| `[developer] super_guitar` | (the cheat word's 0x20000000) | the host's |
| `[developer] always_portal`, `character_switch` | 16, 17 | the host's |
| `[gameplay] manliness_max` | 18 | the host's; from protocol 14 `PROGRESS` and Join level's `PLYR` carry a count past 99,999, and a guest's shiny counts on the host up to the host's cap |
| `[gameplay] slide_drive_health` | 19 | the host's |
| `[game] patrick_air_spin` | 20 | the host's |
| `[game] patrick_flop_button` = `r` | 21 | the host's (needs the spin) |
| `[game] bash_momentum` | 22 (protocol 14, section 19) | the host's |
| `[game] patrick_smash_cancel` | 23 (protocol 14, section 19) | the host's |
| `[game] springboard_boost` | 24-29: the percent, 0 or 5 to 50 | the host's |
| `[game] spongebob_air_bash` | 30 (protocol 14, section 19) | the host's |
| `[game] spongebowl_instant` | 13 (protocol 17, section 19) | the host's |
| `[game] spongebowl_multiple` | 14 (protocol 17, section 19) | the host's |
| `[gameplay] manliness_quiet`, `[developer] safe_area` | - | each player's own (only heard or drawn) |
| `[video] draw_distance`, `race_timer_60ths`, `ui_edges_paused`, `[camera] *_cam_off`, `[input] dpad_move_off`, the startup and movie settings | - | each player's own (picture, camera, controls) |

The game reads the ten gameplay changes (five from protocol 12, the bash momentum, the smash cancel, the air bash from 14, and the SpongeBowl's two from 17) through `iGameplayShared.h`
(`iGameplayInForce`, `iGameplaySpringboardPercent`), which answers with the host's while
`iCheatsFollowing`, as `iDevExtraInForce` does for the Developer tab. The guest's config.ini
is never written; its Enhancements and Developer rows show the host's, greyed, under a line
saying so.

### 17.2 On the wire (protocol version 12)

`EV_EXTRAS` is 31 bytes: the 7 of 16.2, then the record. The parser (`event_valid`) allows
version 1, a port word within `kCheatsPortBits` (= `ICHEATS_SHARED_PORT_BITS`, held equal by a
`static_assert` in `iCoopExtras.cpp`) with a springboard percent of 0 or 5 to 50
(`cheats_port_valid`), and a multiplier of at most 2. What a hostile host can do with it is
what its own settings can.

### 17.3 Tests

`tssm_nettest`: each byte of the record's version, port word and multiplier, accepted and
refused, and the known answers of the build ID at protocol 12; the fuzz target's invariant
checks the same. `tssm_tweaktest`: the bits, a host's own settings as sent, a joiner
following and its own back after.

## 18. The challenge and replay options (protocol version 13)

0.9.9's Enhancements tab gained Challenges (`docs/CHALLENGES.md`), Replay (`docs/REPLAY.md`) and
the Popper and Spinner rows of Gameplay changes. Each is decided by the host in co-op:

| Setting | In co-op | How |
|---|---|---|
| `[rings] next_rings`, `checkpoints`, `no_time_limit`, `[time] show_both`, `both_tokens` | the host's | the record's `challenges` word, below |
| `[replay] tasks` | the host's | a joiner starts no replay of its own (`iReplay.cpp`'s `CoopGuest`); a guest's pickup in the host's replay counts as the host's own would (`iCoopCombat.cpp`'s `Credit`: no token for a task done before, no chest) |
| `[gameplay] popper_sneak`, `spinner_dizzy`, `spinner_dizzy_seconds` | the host's | the host's game runs the enemies; a joiner's rows say **Host decides** |

The `iCheatsShared` record is version 2 and 28 bytes: the 24 of 17.1, then `challenges`, whose low
three bits are the rings shown at once less one (0 to 4) and bits 3 to 6 the four switches
(`ICHEATS_SHARED_CH_*` in `iCheats.h`, `kCheatsChallengeBits` in `iNetProto.h`, held equal by a
`static_assert` in `iCoopExtras.cpp`). `EV_EXTRAS` is 35 bytes. The parser allows version 2 only,
and a `challenges` word with no bit above 6 and at most five rings; `iCheatsSharedUnpack` checks
the same. The game reads the five settings through `iChallengeConfig.h`, which answers with the
host's while `iCheatsFollowing`. A joiner writes no `.challenges` records file and hands out no
held Macho Time token (`iChallengeHostDecides`): the host's game keeps the best times and gives the
tokens. A 0.9.9 co-op build of protocol 12 and this one refuse each other at the handshake.

Tests: `tssm_nettest` (each byte of the word, accepted and refused; the build ID's known answers at
protocol 13), `tssm_cheattest` (the 28 bytes, version 1 and bad words refused), `tssm_tweaktest`
(a host's own word as sent, a joiner following it, its own back after) and `tools/coop_test.py
--variant settings` (two copies with different challenge, replay and enemy settings: the guest's
log shows the host's word while joined and its own after the kick).

## 19. Bash momentum, Skip all movies and the time trial ghost (protocol version 14)

Three more 0.9.9 options:

| Setting | In co-op | How |
|---|---|---|
| `[game] bash_momentum` | the host's | bit 22 of the record's port word (`ICHEATS_SHARED_GP_BASH_MOMENTUM`, in `kCheatsPortGameplay`), read through `iGameplayShared.h` as the other Gameplay changes (17.1); a joiner's Bash row shows the host's, greyed |
| `[game] patrick_smash_cancel` | the host's | bit 23 of the record's port word (`ICHEATS_SHARED_GP_SMASH_CANCEL`, in `kCheatsPortGameplay`), the same way; a joiner's Patrick's smash row shows the host's, greyed. Protocol 14 was never published, so the bit joined it in place; the co-op version (the build ID) tells the builds apart |
| `[game] spongebob_air_bash` | the host's | bit 30 of the record's port word (`ICHEATS_SHARED_GP_AIR_BASH`, `kCheatsPortAirBash`: bits 18 to 23 were taken and 24 to 29 are the springboard's percent, so it sits above them), the same way; a joiner's SpongeBob's bash row shows the host's, greyed. It joined protocol 14 in place as the smash cancel did |
| `[game] spongebowl_instant`, `[game] spongebowl_multiple` | the host's | bits 13 and 14 of the record's port word (`ICHEATS_SHARED_GP_BOWL_INSTANT`, `ICHEATS_SHARED_GP_BOWL_MULTIPLE`, `kCheatsPortBowl`): above bit 18 only bit 31 was left, and the tests keep it as the bit no host may send, so the two sit in the room below 16 that the port's three cheats (bits 0 to 2) leave; the same way. They came in protocol 17: they were made beside 21's protocol 15 and 16 and joined it after, so a protocol 16 build, which refuses these bits, says the other game is a different version at the handshake instead. A joiner's SpongeBowl rows show the host's, greyed. Each game bowls its own balls: a guest's older balls are its own game's, as its first one is, and each hit of theirs on a host's enemy is a claim (`EV_HIT`, `ATK_BOWL`; the upgraded ball's zap `ATK_ZAP`) checked and applied as in 6.2, with its limits (one claim per enemy per 0.3 s on the guest, 12 claims a second on the host): those are claims, not balls. From protocol 18 each game draws the other's balls, the first one and every older one, and their pops, explosions, lightning and zaps (`BOWLS`, section 22); what it draws hits nothing |
| `[game] skip_all_movies` | each player's own | a movie plays inside each game's own `iFMVPlay` (a level script's PlayMovie runs in the game whose script it is; 15.5), and the session rides out the other game being inside one (`STALL`, 5.11), so a skipped movie is the same as a player pressing X. Since protocol 20 a guest's setting does not skip the host's story movies (29) |
| `[ghost] time_trial` | each player's own | each records and keeps their own runs, beside their own save |
| `[ghost] coop` | the host's | the host's MODE says it at the start of every session and whenever it changes, ghost on or off (and its BEST, `kBestMine`); a guest's row is greyed from the moment it joins and shows it (`docs/GHOST.md`, "Co-op") |

**GHOST (type 17, either side).** The time trial ghost's exchange (`iGhostNet.h`: each player's
best time for a challenge, and the ghost itself only when the other asks for it) needs its messages
whole, in order and once. Each goes in a `GHOST` of its own, in a datagram of its own: `id` u16
(the sender's number for it, from 0 each session), `ack` u16 (the next number the sender expects
from the other side), then the message, 1 to 976 bytes; `id` 0 and no message is an
acknowledgement alone. The parser takes a body only when the ghost's own decoders do (BEST 19
bytes, WANT 10, PART 16 plus 1 to 960, MODE 2; tasks 1 to 5, times finite and within an hour, sizes within
the ghost's cap, reserved flags zero: `iNetGhost.cpp`), so the message is canonical like every
other. `iNetProto.h`'s `GhostOut` and `GhostIn` are the link's two ends, pure: at most 16 messages
on their way, each sent again after 250 ms, then 500 ms, 1 s and every 2 s until acknowledged (the
wait goes back to 250 ms whenever an acknowledgement moves on: only a partner that takes nothing is
backed off from, not a lossy link); the receiver takes only the next number (later ones come
again). The I/O thread (`iCoop.cpp`) sends at most 4 a pass and 120 a
second (the receiver's rate limit is 240), an acknowledgement alone within 20 ms of a message, and
keeps at most 32 that came for the game thread, which takes them in `iCoopFrame` (and at the title
in `iCoopMenuFrame`) and hands them to `iGhostCoopReceive`; a full inbox takes no more (they stay unacknowledged and come again). The
exchange itself limits the ghost to 64 KB a second, so a 4-minute race's ghost (about 145 KB) takes
about two and a half seconds, once per challenge, and only when the partner is faster.

`iCoopStatus::session` changes with every session, so the ghost starts its exchange over on a
rejoin even between two frames. The co-op version's fingerprint (`tools/coop_id.cmake`) covers
`iNetGhost.cpp`, `iGhostNet.*` and `iGhostData.*` too: the ghost's file form and messages must be
the same on both sides. A 0.9.9 co-op build of protocol 13 and this one refuse each other at the
handshake.

Tests: `tssm_nettest` (the bash bit in the port byte; every kind of `GHOST` body, each malformed one
refused by the body check and the parser, 100,000 random bodies taken only when canonical, the link's
window, acknowledgement, resend, backoff and wrap, and 600 messages each way in order over a loopback that
loses 30% and reorders; the build ID's known answers at protocol 14; the fuzz target reaches the
`GHOST` paths), `tssm_tweaktest` (a joiner follows the host's bash and has its own back after), and
`tools/coop_test.py --variant settings` (the host's bash on, the guest's off) and `--variant ghost`
(`docs/GHOST.md`, "Co-op").

### 19.1 Review fixes: leaving a session in the level, same-level reloads, movies

The 0.9.9 co-op review (findings 1, 2, 4, 5 and 6 of the gameplay review, N1 of the network
review) found ways the session's world and progress outlived it on the guest. Protocol 14 is
unchanged (no message changed); the co-op version changes with the code.

- **A session that ends with the guest still in the level** (a kick, the host leaving, joining
  again giving up) while it is in a level it was in by itself when the host's world came (a level
  not loaded from the host's block, so not one of 5.7's followed levels): the level goes back to
  the guest's own before the guest's game saves. `KeepOwnLevel` took the level's block from the
  guest's own state the first time the host was there (`sInPlaceScene`); once the session is over
  (`iCoopCombatProgressDone`), in plain play, the game's own level reset runs (a lost chance: the
  player at its last checkpoint), and its save of the level puts the kept block in
  (`iCoopCombatEndKeep` in `iCoopKeepSceneSave`), so the reset loads the level as the guest's game
  had it: switches the host pressed are up again, pickups and task boxes as they were. Nothing is
  reset when the level is already as kept. Until then a save by hand is refused with a notice
  ("your level goes back to your own game's first") and autosaves are skipped; leaving the level
  meanwhile writes the kept block too. A level the host left for 3 s (13.3: the guest's own again,
  its pickups count) is not reset later. Local co-op's Player 2 and a run joined from the title
  never save, and are not reset. A new session before that reset (the guest kicked in a pause or a
  cutscene, then joining or hosting again): joining a host in that level, the block kept the first
  time stays for the new session (`KeepOwnLevel` takes no new one from the old host's world);
  hosting, the reset runs in the host's first plain play (`iCoopCombatFrame`).
- **The task counters.** The menu's task counters (`TASK COUNTER GROUP`, saved in `CNTR`) are kept
  aside with the guest's own progress, the first time the host's world or progress reaches a level,
  and put back with it (leaving the level, the host 3 s away, the session over). A task the guest's
  script finished in shared play (its token is the host's) no longer stays finished in the
  guest's save without its token.
- **A pickup still flying to the guest** when the guest's own progress comes back (one the host
  gave: a chest, a shiny object; not a token, whose reward is given at once, nor health, which is
  the guest's own) gives nothing when it lands (`iCoopPickupNoAward` in `zEntPickup_GivePickup`):
  the host's save counted it. A level reset ends every flight without its reward
  (`zEntPickup_Reset`), so it clears every such mark, co-op on or off
  (`iCoopCombatSceneResetAlways` in `iCoopWorldSceneReset`): the pickup, back in the level, gives
  its reward when it is taken again.
- **The host's cheats and settings** are given back as soon as no session is left: joining again
  keeps them (8.3), and when joining again gives up or is refused the session epoch changes, so the
  session's reset runs again (`iCoopWorldReset`, `iCoopExtrasReset`); `iCoopExtrasFrame` gives them
  back on any frame without a session, and `iCoopNoAutoSave` before a save is allowed
  (`iCoopExtrasSessionOver`). A guest's save never keeps the host's cheat word (`CNTR`).
- **The same level again** (7.2): a task's transport or replay to the level the host is in reloads
  it on the guest too, instead of leaving the guest in the old visit.
- **A movie that holds the game thread** (a story movie, an upgrade's film) no longer keeps the
  heartbeat going: `iFMVPlay` calls `iCoopMovieBusy` every pass, so the game is reported stalled
  (`STALL`) and the partner holds its shared world (5.11) until this game's frames and snapshots
  come again, instead of letting go of the host's world 3 s into the host's movie. The minute's
  limit counts from the process's own beat (`sAliveBeat`, which a movie keeps going), and a movie
  is reported for its first minute only, under the session layer's 75 s (`kPeerStallLimit`).

Tests: `tools/coop_end_runs.py` (two copies, Xbox files; each run with a save is followed by a
solo load of the guest's slot). `pt01-switch`: the guest joins in PT01 by itself, the host presses
the spike wall's button and kicks it; its level is reset to its own (the button up) and its save
by hand is written; the solo load finds the button up (before: pressed, state 3). `bb01-task`: the
guest's script finishes Mindy's first task (the host gets the token), kick, the guest leaves for
AM01 and saves; the solo load's world 3 counters are `2 1 1 1 0 0` with no token, as the
`bb01-control` run without co-op (before: `3 2 1 1 0 0`). `am01-again`: the host's task transport
to AM01 again: the guest loads AM01 again, asks for the host's block and starts with the host's
EV_GO (before: it stayed in the old visit). `bb01-movie`: the host plays story 4 and the guest
keeps the host's world (before: posed off after 3 s). `n1-blackout`: the guest's connection is cut
for 80 s with the host's double points; after joining again gives up its own cheat word and
multiplier are back and its save has none (before: the host's stayed). A pickup in flight
(`iCoopPickupNoAward`) is covered by the code path only: in the runs tried, a shiny object the
host gave landed within a frame or two of the grant, before the session could end. The kick
(12/12), settings (13/13, Xbox and GameCube), extras (29/29), save (27/27), PT01 press (28/28),
BB02 (24/24, Xbox and GameCube) and DE01 (26/26) runs of `tools/coop_test.py` and
`tools/gameplay_runs.py` (143 rows) pass; in the kick run the guest's BB02 is reset to its own.

### 19.2 The 0.9.9 port cheats and the shared cheat record

0.9.9's Cheats tab gained 25 more port cheats (`docs/CHEATS.md`, "More port cheats"). All but the
character switch change how the game plays, so the host decides them, through two more words of
the `iCheatsShared` record, which is now version 4 and 36 bytes (the 28 of section 18, then
`switches` and `values`):

| Setting | Where in the record | In co-op |
|---|---|---|
| the 19 switches from `infinite_health` to `teleport_box` | `switches`, bit (cheat - `ICHEATS_FIRST_SWITCH`), bits 0-18 | the host's |
| `spongeball_swap` | `switches`, bit 19 | the host's |
| `no_hans`, `player_speed`, `spin_stall` | `values` bits 0-1, 2-3, 4-5: 0 to 2 (`player_speed` 0 or 1) | the host's |
| `nitro_limit` | `values` bits 8-14: 0 to 99 | the host's |
| `character_switch`, `character_switch_button`, `quick_death_button` | - | each player's own (in co-op, co-op's own switch on LB is used, as before) |
| `spongeball_swap_button` | - | each player's own |

The game reads them through `iCheatsInForce`/`iCheatsValue`, which answer with the host's while
`iCheatsFollowing`; the guest's own keys wait, its rows show the host's, greyed, and its own are
back when the session ends. Cheats on a button (moon jump, super jump, quick death, the points
button) share only on/off: each game reads its own player's buttons and acts on its own character.
The Points button's **Give points** in the tab gives the guest's own points (its request is taken
while following, `iCHEAT_REQUEST_POINTS`), only while the host's cheat is on. Co-op's LB follows the
single-player switch's rule (`iCheatsWhiteWith`): an LB press with black, Back, Y, LT or RT down
is neither a character switch nor a costume change, and with hold to dash on LB a long press is
the dash's (no costume change).

When the host enables the swap, each player rolls independently. The player's snapshot uses
model 26 for the SpongeBall and carries the ball's roll and pitch in the animation ID field.
The receiver loads the model from its own PLY4 package and interpolates the ball's rotation.

`kCheatsVersion` is 4 and `EV_EXTRAS` is 47 bytes with section 20's player options word. The parser
accepts version 4, a `switches` word within `kCheatsSwitchBits` and a `values` word within
`kCheatsValueBits` with each choice at most 2 (player speed at most 1) and the nitro limit at most 99 (`cheats_values_valid`; `iCheatsSharedUnpack` checks the same with
`iCheatsSharedValuesValid`, held equal by `static_assert`s in `iCoopExtras.cpp`). Protocol 14 was
never published, so it changed in place; the co-op version (the fingerprint of the shared code,
`tools/coop_id.cmake`) changes, so a build from before (45edf790) and this one refuse each other
at the handshake.

Tests: `tssm_nettest` (each byte of the two words, accepted and refused; the event's 43 bytes, now 47),
`tssm_cheattest` (the 36 bytes both ways, versions 1 through 3 refused, a 28-byte record refused,
bad switches and values refused, a joiner following the host's and keeping its own character
switch, its own back after), the fuzz target's invariant, and `tools/coop_test.py`.

## 20. Player options (protocol version 14)

0.9.9's Enhancements tab gained **Player options** (`docs/GUI.md`, `src/SB/Core/pc/iPlayerOpts.h`),
Proboscis-2's suggestions:

| Setting | In co-op | How |
|---|---|---|
| `[gameplay] fogger_size` | the host's | the player options word, below. The host's game runs the enemies; a guest's copy of a host's Fogger (whose `Process` is not run, 5.5) is sized by `zNMEFogger_PcApplySize` from `iCoopWorld.cpp`, so both screens show the host's size. |
| `[gameplay] hold_dash` | the host's | the word's bit 8: the guest dashes only with the host's on. Twice the top speed (`PcRunScale` in `zEntPlayer.cpp`); the only "hold to run faster" feature (the cheat `player_speed` has no hold choice) |
| `[gameplay] dash_button` | each player's own | a button choice; each game reads its own player's buttons |
| `[upgrades] karate_spin_off` ... `throw_off` | the host's | the word's bits 0 to 7, by PowerUp slot. A guest's moves are the host's save's already (13), so both play the same levels of them. |
| `[upgrades] menu_button` | each player's own | it only presses Back for the game (the upgrade window, as in 13) |

**The word.** `EV_EXTRAS` is 47 bytes: the 43 of 19.2, then `bits` (u32, little-endian): the moves
whose bought upgrade is turned off in bits 0 to 7, the dash in bit 8, and the Fogger size in percent
in bits 16 to 24 (0 for 100, else 25 to 400). The parser (`event_valid`, `player_opts_valid`) allows
no other bit and no other size; `iGameplayOptsSetHost` checks again and takes a bad word as all
off. `iNetProto.h`'s `kPlayerOpts*` and `iGameplayShared.h`'s `IGAMEPLAY_OPTS_*` are held equal by a
`static_assert` in `iCoopExtras.cpp`. The host sends the word with the cheat record (a change of
either sends both); the guest hands it to `iGameplayOptsSetHost` before `iCheatsSharedSet`, and the
game reads it through `iGameplayShared.h` (`iGameplayUpgradesOff`, `iGameplayDash`,
`iGameplayFoggerScale`), which answers with the host's while `iCheatsFollowing` and with
config.ini's otherwise. The guest's config.ini is never written; its Player options rows show the
host's, greyed, under a line saying so. When the session ends its own are back (logged:
"player options: this game's own are back").

Protocol 14 was never published, so its `EV_EXTRAS` grew without a new number. The co-op version
covers `iPlayerOpts.*` and every file changed here (`tools/coop_id.cmake`), so a build without the
word and one with it refuse each other at the handshake ("the host's game is a different version").

Tests: `tssm_nettest` (each byte of the word, accepted and refused, the 47 bytes, the round trip),
the fuzz target's invariant, `tssm_tweaktest` (the word as config.ini gives it, a joiner following
the host's, a bad one taken as all off, its own back after) and `tools/coop_test.py --variant
settings` (the host's Fogger 2x, dash and Karate Spin off; the guest's 0.5x, SpongeBowl and Throw
off: the guest's log shows the host's word while joined and its own after the kick).

## 21. The owner's test of 2026-12-06: music, rejoining, shared talks and movies

The owner's test (phone as guest, Switch as host) listed 13 problems. Where each change is described:

- Join code and keyboards: "Host on this network" makes an 8-symbol code (`K7QX-M2PD`, short to
  type; the host's guess limits keep it safe); the code pad and a new name pad are QWERTY, in straight
  columns so a d-pad moves straight down (14.3).
- The guest's crash buying an upgrade: its film waited for nothing and read the film table at level
  0 - 1; it now plays once the host's progress brings the new level (13.3).
- Boxes and buttons hung under balloons, and rocks on boulders, sat apart from their carriers on
  the guest: culled groups, the pause's last frame and a lost scale (5.5).
- The guest's bash did not flip flip platforms: its hit now goes to the host (15.12, protocol 15).
- A guest on a challenge pad froze: its press is dropped, and a refused portal gives control back
  (7.2).
- Talks, story movies, music after a defeat and Rejoin: 21.1 to 21.4 (protocol 16); review fixes
  in 21.5; the talks the guest sees whatever the distance, and Skip all movies, in 29
  (protocol 17 on `v099-c3-talks`, part of 20 here, 31), with their review fixes in 30.
- Not reproduced, no change: the host's camera stuck after hitting a target (the owner was asked
  which target). The owner's answer about the target (the guest's, in DE02) and about DE01's
  opening talk: 27.
- Crates stopping a slide: the owner's answer was the guest's sled in Rub-a-Dub-Dub (DE02), all
  boxes; 24 (protocol 19).

### 21.1 The guest's music after a defeat

A defeat turns the music down to a tenth at once (`zEntPlayerFX::SFX::PlayFailure`, called while the
player's health is 0; Hans's out-of-bounds grab and the car's wreck go the same way). In single
player the lost chance that follows resets the level, and `zSceneReset`'s `zMusicKill` starts the
song again at full volume. A guest in the host's level comes back beside the host instead (6.4),
with nothing reset, so its music stayed at a tenth until a talk or a level change: near silence on
a phone's speaker. `GuestRespawnNow` (`iCoopCombat.cpp`) now brings the song that plays back up
over half a second, to full or, with a talk box open, to the talk's dialogue level; only the
defeat's own level (0.1) is undone, so a temporary song's slot is left alone. Logged: "the music
comes back after the respawn: target 1.00 (was 0.10)". Test: `coop_test.py --fight respawn`.

A cutscene the host started that does not start on the guest (`zCutsceneMgrEventCB` pauses the
music before it finds it cannot create the cutscene, original behaviour) no longer leaves the
guest's music paused: the co-op start that asked for it unpauses it again.

### 21.2 Rejoin

Owner's test 2026-12-06: "a rejoin button for exiting and rejoining when you get stuck or
encounter a weird glitch". A joined guest's Co-op tab has **Rejoin** next to Leave (a button, so a
tap or a controller's A reaches it). It posts `CMD_REJOIN` to the I/O thread (`IoManualRejoin`):

- The guest says goodbye (`Client::leave`), so the host lets its place go at once ("the other
  player left"), and joins the same host again through the joining-again path of 8.3 (`IoRejoin`,
  the join's own address, password and name kept in memory; refusals as FULL or BUSY are asked
  again; a minute at most). The phase meanwhile says it joins again, and until two seconds after
  the new session is up `iCoopJoiningAgain` stays TRUE, so the game thread keeps the session: no
  own-level reset, no save, the host's extras and cheats kept.
- Once the new session is up (`iCoopTakeRejoined`), the guest loads its level again from the
  host's block (`iCoopWorldReloadLevel`, as 19.1's same-level reload) as soon as its game plays
  (a cutscene or fly-through of its own is ended first), and is put beside the host. The reload is
  what clears a stuck camera, a lost control owner, a stuck talk box or fade. A host in another
  level by then is followed instead (a load all the same).
- Leave, a new join, a kick or a refusal during it end it as they end any joining again.

Test: `coop_test.py --variant rejoin` (DE01: the guest's control taken by a ControlOff, its walk
does nothing; Rejoin; it is back 0.3 s later, loads DE01 from the host's block, is placed beside
the host and walks; the host saw one leave and two joins). `TSSM_TEST_COOP_REJOIN=frame` presses
the button; `TSSM_TEST_EVENT`'s `controloff` sends a ControlOff.

### 21.3 Talks follow the host's pace (protocol version 16)

Owner's test 2026-12-06: "The host should essentially be controlling the guest's talk with Mindy,
the text and voices should be synced and the text boxes", and, in DE01's opening, the guest could
walk while the host still talked to Mindy, and the guest's camera went to the level's start in the
middle of the talk. Until now talk boxes were each player's own (7.3).

- **The talk table.** Each level's talk boxes, in its own entity order, with a hash (built with the
  show table, `BuildShows`).
- **The host** (`PLATFORM_PC` blocks in `zTalkBox.cpp`): when a talk starts (`start_talk`, at its
  end) it sends **EV_TALK** `TALK_START` with the box's place; each time its wait moves on
  (`coop_update` around the wait state's update) `TALK_STEP` with the step's number and the answer
  (yes to a yes-or-no question, quitting); when it stops, `TALK_STOP` with the steps it took. Only
  while the guest is in its level or arriving with it, as for shows.
- **The guest.** When the host's talk box is the one running here (both games run the level's
  same scripts, so a level's opening, a talk after a shared cutscene or one both walk into starts on
  both), it **follows** it: its wait state no longer moves on by the guest's buttons, times or voice
  waits, only by the host's steps, each with the host's answer, one step for each of the host's
  (a copy that started late catches up at once). The text, the pages, the voice lines (sound tags),
  the camera shots and Mindy's moves (signal links) come from the guest's own copy in the same
  order. When the host's talk stops and the copy here has taken the same steps, it stops too. A talk
  of the guest's own that starts while the host is in its level waits 1.5 s for the host's word
  (the host's start may still be coming); then it is the guest's own, at its own pace. The guest
  never starts a talk only the host has (a talk the host walks up to alone stays the host's).
  Since protocol 20 (29) only a talk that does something is sent, and the guest shows it even
  where no copy of its own runs; a talk that only chats is each game's own. Since protocol 21
  (35) a task's reminder talk (Mindy's when she is spoken to again) is sent too, and one the
  guest starts is led by the host.
- **Placing and the rest wait for a talk** (`iCoopFlowTalkBusy`): putting an arriving guest beside
  the host (also while something holds the guest's control, such as a talk's countdown), the
  reload that matches the host's level (15.4) and the automatic character switch wait while a talk
  box runs on the guest, or the host's talk runs there.
- Nothing of the talk's own links changes: rewards in a talk's signals go through the host as
  before (13.3).

Tests: `tssm_nettest` (EV_TALK's fields, round trip, refused from the guest), `coop_test.py
--variant talk` (DE01: the guest presses B early and walks while the host reads; the guest stays in
the talk, frozen, and its talk ends with the host's, the same 7 steps, within 60 ms) and `--variant
follow` (the opening talk followed, the guest placed after it).

### 21.4 Story movies follow the host (protocol version 16)

Owner's test 2026-12-06: "Same with movie cutscenes." The level's in-engine cutscenes and
fly-throughs already followed the host (7.3). Story movies (the dispatcher's PlayMovie, which
blocks the game thread in `iFMVPlay`) did not: a movie only the host's script starts (a level's
end, a power-up's) never played on the guest, and the guest skipped its own copy of one both start.

- **The host** (`zDispatcher.cpp`, a `PLATFORM_PC` block): before the movie it sends **EV_MOVIE**
  `MOVIE_START` with the movie's number, after it `MOVIE_STOP` (played out or skipped).
- **The guest.** Its I/O thread keeps the host's newest movie (`iCoopHostMovie`), since the game
  thread may be held in a movie. A start the guest's game has not played plays through the same
  `zFMVPlay` call. While a movie here is the host's (started by the host's word, or this game's own
  start of the same movie while the host plays it), the guest's skip is refused (a log line says
  so; a movie of its own that started 1.5 s ago while the host is in the level counts as the
  host's until its word comes) and the host's end ends it (`iCoopMovieCut`, checked every frame of
  `iFMVPlay`). A start of the guest's own script for the movie it just played as the host's is not
  played again, and the host's start of one the guest already played with it is not either.
- A guest with **Skip all movies** on skips them as before (its own setting wins); a host with it
  on ends the guest's copy at once. Since protocol 20 (29) the guest's setting no longer skips
  the host's movies (the owner: "Follow host always").
- The upgrade film and the title movies are not the dispatcher's and are never shared.

Test: `coop_test.py --variant movie` (DE01: the host's GIVE_POWERUP_SCRIPT plays movie 20 on both,
the guest's A presses are refused, both end within 20 ms; then BB02's opening movie 50, started by
both: the guest's is taken for the host's and ends with the host's skip, within 40 ms).

### 21.5 Review fixes (2026-12-07)

A review of the owner's-test fixes (items 1 to 13) found two real bugs and a few small ones. No
wire change: still protocol 16 (v099-combo's combined tree is 17: section 26; this merged tree is 19:
section 25).

- **A talk step or stop the host could not queue was lost.** The guest's copy of a followed talk
  waits for the host's later steps and its stop, with no time limit (21.3), so a lost stop froze the
  guest in the talk until the host left the level or the guest pressed Rejoin. That happened when
  the reliable queue to the guest was full (64 events waiting for their acknowledgement: a host
  skipping a long talk under lag), or when more than 120 talk events came within a second (the
  guest's rate limit). Now the host keeps a talk event that does not fit, in order, and tries again
  each frame (`FlushTalkBacklog` in `iCoopFlow.cpp`); a step without an answer takes the place of a
  kept step before it, since steps count up from the start, and the guest clears the answers of
  steps it did not hear. What is kept for a level goes out before the level change, or is dropped
  with it (the guest's copy then ends as the host leaves). The guest's rate limit no longer drops a
  talk's stop. The old log line said the guest "goes on at its own pace", which was never so.
  Test: `coop_test.py --variant talk-full` (as `talk`, with `TSSM_TEST_COOP_TALK_FULL=40`: the host's
  first 40 tries to queue a step or stop find the queue full; the guest's talk still ends with the
  host's, the same steps).
- **The network fuzzer did not know EV_TALK and EV_MOVIE.** `validate_payload`
  (`tests/netfuzzcore.cpp`) now checks them as the parser does (only from the host, a valid level,
  the talk's place, kind, step number and flags, the movie's number and kind), and the fuzz seeds
  have a talk's start, an answered step, its stop and a movie's start and end, so `tssm_nettest`'s
  fixed-seed fuzz loop reaches them.
- Small: `gCoopGuestHits` is cleared when co-op stops (`iCoopWorldReset`), as `iCoop.h` promises;
  in `iFMV.cpp` the attract-movie comment is back above its own check; the `lan` variant compares
  the home-network answer's protocol with `kProtoVersion` in `iNetProto.h` instead of a fixed 9.
- Found in the full test run after: 21.3's talk rule had gone into `SwitchWhyNot`, so an LB or tab
  switch was refused for the whole of a talk that does not freeze the player (BB02's talk 3, which
  now lasts as long as the host's): the `look` variant's second LB failed. Only the level's
  automatic switch waits for a talk now; a talk that freezes the player still stops a switch asked
  for (its ControlOff), as before 21.3. The `carried` check of 5.5 wanted 5 children even in a level
  with 3 (BB01, AM01); it now wants every one the host logged there.
- Also found there: after the guest's own level reset (a lost chance), the reset gave 5.5's
  carriers the asset's flags back and its cull pass put the far ones to sleep, so the guest held
  them at the level's start until later passes woke them (the `keep-reset` variant's pose check: up
  to 4.6 off), and the same when posing came back after the host was not heard (`blackout`: 3.7
  off). `KeepCarriersAwake` now runs one cull pass whenever it sets a carrier's flag (a level's
  start, after a reset, posing back after a gap), so their groups wake before the next update;
  `iCoopWorldSceneReset` calls it.
- And a test fix: the `levels` variant's `carried` check failed (0.938) on a DE01 balloon box the
  host never came near. Its group stayed culled on the host, so the box still sat where the asset
  put it, while the guest's (awake) had settled on its balloon, where the host's own settles too
  once it wakes (DE01 `normal` shows the host's moving that way). The `carried` log line now ends
  `culled 0/1`; the check takes only the host's awake lines and every guest line, so a guest child
  left behind still fails.

Left as they are: after a respawn the guest's song comes back at full volume even where a level's
script had set it lower (rare; an owner question), and a host's talk or movie start that reaches a
guest still loading another level is dropped (the guest's own copy then runs at its own pace after
1.5 s; nothing gets stuck).

Open from the full run of 2026-12-07: the `maintoken-death` variant defeats the host at its frame
1640, meant to land inside the guest's 5.8 s token reward, but when the guest's copy runs ahead
the token is taken earlier (take to defeat: 4.8 s in the one passing run, 6.4 to 7.6 s in four
failing ones, the same on a build from before 21.5's carrier changes), so the defeat comes after
the reward. Two of those runs show a lead worth a look: a host defeated after the reward's level
signal but before the level's end (its talk 8 had started) never left DE01; the reset undid the
end and nothing sent it again. Not fixed here (it is outside the review's findings, and it is
not yet known whether the single-player game behaves the same if its player is defeated then).

That lead, since: in single player a player defeated in that fade loses the level's end the same
way (the portal at the fade's end takes the player only with health left, and the reset after
the defeat does not start the end again), but it all but never happens there: while a reward
holds the player, the game keeps `ControlOffTimer` at one second, and when it lets go that second
runs out while the main token's one-second end fade plays, and the game ignores damage until it
has. Only a hit on the fade's last frame lands. The host was never in the guest's reward, so its
timer was 0 and any hit in the whole fade cost both players the level. When the host sends the
end of the guest's reward (`HostTokensDone`) it now gives its player that same second (never less
than it already had; a fall still defeats it, as in single player). Test: `coop_test.py --variant maintoken-fade` (the host's kill 6.25 s after
it counted the token, inside the fade).

## 22. Each player sees the other's SpongeBowl balls (protocol version 18)

The owner asked "Should co-op show the partner's balls?" and answered "Yes". Before this, each
game bowled its own balls and drew only its own: the partner is a puppet (2.3), so the partner's
SpongeBowl, the first ball included, was not on the other screen at all. Now each player sees the
other's balls, the first one and, with "Multiple bowling balls" on, every older one: where they
roll, when they pop (a hit, a wall, their time, set off), an upgraded ball's explosion, and the
newest upgraded ball's lightning and zaps, each with the thrower's look (the plain ball or the
upgraded one).

### 22.1 One source of truth: what a game draws of the other's balls hits nothing

Nothing about who hurts what changes. The host's own balls hurt the host's enemies on the host's
game; a guest's own balls run on the guest's game and each of their hits on a host's enemy is a
claim the host checks (6.2, 19), as before. What either game draws of the partner's balls is only
drawn: a copy of this game's own scene ball (`BUBBLEBOWL`, or `BUBBLEBOWL2` for an upgraded one)
with a frame and model of its own, drawn by the game's own `xEntBoulder_Render` (its shadow too)
and never updated, in no grid, colliding with nothing and sending no event, so a host's enemy is
never hit twice (once by the guest's claim and once by what the host draws). The `bowl-many`
fight checks it: the host bowls none, draws the guest's balls, and its own balls' counters
(`TSSM_TEST_BOWLLOG`'s rolling, released and hits) stay at 0.

### 22.2 On the wire: BOWLS (type 18, either side)

`BOWLS` goes in the datagram of the sender's `PLAYER_STATE` (30 a second) and is taken only with a
newer one (newest wins, as the state); a `PLAYER_STATE` without a `BOWLS` says the sender has no
ball out, so the receiver's balls end with the sender's (whatever ended them there) within one
state. It is sent only while the sender has a ball rolling or a pop to tell.

| Offset | Field | Type | Rule (otherwise the datagram is refused) |
|---|---|---|---|
| 0 | scene | u32 | `scene_valid`: the sender's level (the receiver draws only its own level's) |
| 4 | count | u8 | 1 to 32 (`kMaxBowlBalls`); none is said by leaving `BOWLS` out |
| 5 | zaps | u8 | 0 to 16 (`kMaxBowlZaps`, the game's own most); more than 0 only with a lightning ball |
| 6 | balls | 23 bytes each | `serial` u16 (the sender's number for that bowl, one a release, the same while it rolls; strictly ascending, so no repeats), `flags` u8 (`BB_UPGRADED` 1, `BB_LIGHTNING` 2, `BB_POPPED` 4; bits 3 to 7 zero; lightning only on an upgraded ball that has not popped, and on one ball at most; at most 16 balls popped, `kMaxBowlPops`), place f32 x 3 (finite, within 100,000), turn i16 x 4 (a quaternion scaled to 32767 as `SE_ROT`: not all zero, no -32768) |
| 6 + 23 x count | zaps | 6 bytes each | where each of the lightning ball's zap bolts ends, i16 x 3 in hundredths of a unit from that ball (no -32768) |

The message's length must be exactly what its counts say. `bowls_valid` holds the rules for the
encoder, `get_bowls` checks them while parsing (the counts against their limits and against the
length before a ball is read), and `tests/netfuzzcore.cpp`'s `validate_payload` checks every
accepted one again with seeds from both sides (a plain ball, a popped one, the lightning ball and
its zaps, with and without a `PLAYER_STATE`, and the largest: 32 balls and 16 zaps, 841 bytes;
and 16 popped beside 16 rolling, the most pops).

At most 16 balls in a message may have `BB_POPPED` (`kMaxBowlPops`): the sender keeps only its
newest 16 pops (`sPops`) and sends each number once a message, so an honest one never has more; a
message with more is refused, so a partner cannot bring more new pops a message than an honest one
could (22.3's bounds handle the rest). This is a rule on what is accepted, not a change of the
layout, so the protocol number stays 18.

Room: the sender takes at most 400 bytes (`kBowlsBudget`): its pops first (newest first), then the
balls rolling, newest first, while they fit (about 17 balls, 12 with 16 zaps). The host's snapshot
leaves that much room in its datagram (`iCoopWorldOutgoing` adds `iCoopBowlOutBytes` to its
reserve), so it carries fewer things while many balls are out; what it leaves out comes in the
next ones (5.3). A datagram that still does not fit (it does not happen) goes without its snapshot
and its balls.

A pop goes along for half a second (`kPopKeep`) with `BB_POPPED`, so one lost datagram does not
lose it; the receiver plays each number's pop once. The game numbers each bowl as it leaves his
hand (`BbowlTossEndCB`, the release count); the scene's ball keeps it while it rolls and a copy of
"Multiple bowling balls" takes it with the ball (`zEntPlayer.cpp`: `zEntPlayerPcBowlBalls`,
`zEntPlayerPcBowlZaps`, `zEntPlayerPcBowlTakePop`, read only). A ball's pop is the game's own kill
of it (`xEntBoulderEventCB`'s `eEventKill`, whose only call of `zEntPlayerExplodeBowl` notes it):
its time, a hit, a wall, set off with the button, a newer bowl popping it. A ball ended without
its pop (a level reset, the level's end) just goes.

Protocol 17 to 18: `BOWLS` is a new message, so a protocol 17 build would refuse a datagram with
one (an unknown type is a protocol error); the two refuse each other at the handshake by version.

### 22.3 What the receiver draws (`iCoopBowl.cpp`)

- **Where.** 100 ms in the past, as the partner itself (`iCoopPuppet.cpp`): each ball between the
  two states around that moment (place in a line, turn by slerp), not slid across a gap of 400 ms
  or a jump of 10 units, the newest held while the partner's game stalls (5.11). A ball appears
  when its first state is reached and goes when a state no longer has it.
- **The look.** The upgraded ball is this game's `BUBBLEBOWL2`, the plain one `BUBBLEBOWL` (both
  levels' players load them; a level with neither draws none). The lightning ball goes red while
  it has zaps, as the game's `UpdateFlashing` does.
- **Pops.** Each where it popped, once: the game's pop (`zFX_SpawnBubbleHit` at the ball's middle);
  an upgraded ball's also its explosion (`zEntPlayerFX`'s `PcPartnerExplode`: the game's rings,
  sparks, shock wave and its sound on a handle of its own) and the see-through sphere for the
  explosion's second (a copy of the game's `ExplosionSphere`, drawn as his own). A pop that comes
  more than 1.5 s late is not played. No rumble: the partner's ball does not shake this player's
  controller.
- **Pops are bounded.** A state's pops are looked at until each is played or let go, then that
  state is not looked at again (`sHistPopsDone`, one flag a kept state); the numbers played are
  remembered 512 deep (16 kept states of 32 balls); at most 8 are played a frame (the rest wait for
  the next frames, oldest first) and at most 16 logged a second (a `pops:` line counts those played,
  let go and not logged). An honest sender has at most 16 pops in a message and resends the same
  ones for half a second, so this never holds one back; a modified partner that fills every
  `BOWLS` with new popped numbers costs at most 8 pops a frame. Before the review of v099-bowlcoop
  the receiver walked every kept state's pops each frame against the newest 64 numbers, so with
  more than 64 new ones every pop played again on every frame (hundreds a frame).
- **Lightning.** The lightning ball (the newest upgraded one, as on the thrower's screen; 21's
  answer: only the newest upgraded ball shows it) gets the game's 16 bolts about it, a new random
  spread every half second, and one bolt to each zap, with the game's own looks
  (`SuperMachoBowlLightning::LightningInfo`; a zap's thicker, as `sBowlLightningAddInfo`). After
  its pop they spread to 4 units for the explosion's second, as his own do. The bolts come from the
  game's 80, which bosses, hazards, enemies and this player's own ball share, so the partner's take
  one only while more than 40 (`kBoltReserve`: one ball's 32 and more) stay free; a ball that gets
  none says so in the log. A level's reset or load frees every bolt at once (`zLightningReset`,
  `zLightningInit`): `gPcLightningResets` tells `iCoopBowl.cpp` its bolts are no longer its own.
- **No sound but the explosion's.** The partner's rolling loop is not played (the partner's puppet
  plays none of its sounds either, 2.3).

### 22.4 The balls end as the thrower's do

On the thrower's game they end as before (19, "Multiple bowling balls"): control taken (a
cutscene), defeat, goo, a level reset, the level's end. The other screen then has a state without
them and draws none. On the receiver: a cutscene on either side (`PS_CUTSCENE`, or its own
`globals.cmgr`), the partner in another level or not heard for 3 s, and no partner hide them and
let their pops go unplayed; a new session (Rejoin, a join, a kick, the session's end) forgets them
(`iCoopBowlReset` from the puppet's new-session check); leaving the level frees the copies and the
bolts (`iCoopBowlSceneExit`, from `iCoopWorldSceneExit`, first thing in `zSceneExit`).

### 22.5 "Multiple bowling balls": the button follows the upgrade

The owner's answer to "Should setting off the upgraded ball move to another button?" was "It
should follow your current upgrade status. No button." Read as: no extra button; with the upgraded
SpongeBowl (bought, and not turned off in Player options) a press while his ball rolls sets it off,
as in the original, and without the upgrade the press throws another ball. So "Multiple bowling
balls" leaves older balls rolling only from the plain SpongeBowl. The choice is one line,
`kMultiBowlUpgradedPressThrows` in `src/SB/Core/pc/iPlayerMoves.h` (`false`); `true` is the other
reading (the press always throws, and upgraded balls go off only by themselves), which is how
v099-bowl first had it. With the option off everything is the original's. In co-op the host's
option decides, and the upgrade is the host's save's (13), so both players' buttons do the same.
The SpongeBowl suite's `bowlup_multi` and `bowlup_both` rows now check one ball at a time and that
presses set balls off (`TSSM_TEST_BOWLLOG`'s new `setoff`), and the plain rows that none is.

### 22.6 Tests

- `tssm_nettest` [2h4]: `BOWLS` is type 18 from either side; a `PLAYER_STATE` with three balls
  and two zaps round trips from each side, byte layout included; the largest (32 balls, 16 zaps)
  fits a datagram with a `PLAYER_STATE`; each rule refused by the encoder and by the parser
  (patched bytes): no balls, 33 balls, 17 zaps, counts that do not match the length, a bad level, a
  number twice or out of order, reserved flags, lightning on a plain or popped ball, two lightning
  balls, zaps without one, a place past the limit or not a number, a turn of zeros or -32768, a
  zap of -32768, 17 popped balls (16 accepted). [2e]: the build ID's known answers at protocol 18
  (19 since the merge, 25).
- `tools/coop_test.py`: `--fight bowl-see` (TT01, both SpongeBob, both options on, both bowl from
  one place down one lane, put back there every 400 frames) and `--fight bowl-see-up` (the same upgraded): each copy's balls reach the other as
  sent (every `bowls partner` line equal to the sender's `bowls self` line of that frame), the
  other draws as many as rolled 100 ms before (90% of its drawn frames, the rest at the edges of a
  ball's life) and each within 0.25 units of the sender's own way, several at once with the plain
  ball, and plays each pop once where it popped; upgraded: one ball at a time and set-offs on both
  (the button rule in co-op), each pop an explosion on the other screen, the lightning drawn
  there, and its zaps when the thrower had some. The `bowl` and `bowl-many` fights check the
  host's view of the guest's balls the same way, and `bowl-many` the one source of truth (22.1);
  the `zap` fight (BB02, the guest's upgraded ball at enemies) that the host draws the guest's
  lightning and a bolt to each of its zaps.
- `tools/coop_test.py --fight bowl-flood` (TT01): from its frame 1300 to 2300 the guest fills every
  `BOWLS` it sends with 16 made-up popped balls, each a new number (`TSSM_TEST_COOP_BOWL_FLOOD`;
  over a thousand in all). The host plays each at most once (none replayed), logs at most 16 a
  second, and its `pops:` count line shows at most 8 played a frame and no more played and let go
  than were sent. It failed before 22.3's bounds (every pop replayed each frame).

## 23. The partner's Patty Wagon leaned fully over (protocol version 19)

Owner's test 2026-12-07 (phone as guest, Switch as host, Xbox files on both): "there's a bug where
the other player in the driving levels, the model is leaned all the way over." Both screens showed
it: the drawing of the partner is the same code on either side.

**Why.** The partner's model is posed from its animation state and time only (2.3).
`xAnimPlaySetState` sets the state's two blend weights (`xAnimSingle::BilinearLerp`) to 0, and
nothing set them again. The Patty Wagon's drive animations are a three-way blend on the first
weight (`zCar::UpdateAnimState`: `animLean`, 1.0 upright, 0 and 2 the two full leans into a turn;
`animJumpOpeness` in a jump), so the partner's car was always drawn at the fully leaned end: its
bones about 21 degrees off the owner's own car at rest and up to about 50 in a turn (measured on
BB01 and PT02; TT02 and GG02, the other driving levels, draw it with the same code). Its root was
also built from the yaw alone, so on a slope or in the air it stood upright (7 degrees off on
BB01's road west of the start, 10 on TT02's ramps). The slide sled
(`1 + SlideTrackLean`) and a character's run lean (`LeanLerp`) use the same weight and were drawn
at 0 the same way.

**What changed.** `PLAYER_STATE` carries two more fields (4.4): `rot`, the model's whole
orientation as a quaternion (as a snapshot's `SE_ROT`; all zero for none, drawn upright as
before), and `lean`, the root animation's two blend weights in 64ths. The sender reads them from
its own model (`ReadLocal`: the root matrix, its rows made unit length; the root animation's
`BilinearLerp`). The receiver slerps the orientation and lerps the weights between the two states
around the drawn moment (the weights only between two states of one animation, else the nearer
state's), turns the puppet's root by the orientation and gives its animation the weights after
the state and time are set (`DrawBody`). Nothing else of the puppet changed: it still takes a new
animation at once, without the transition's blend. Single player and co-op off are untouched
(`iCoopPuppet.cpp` and the wire only); no decomp file changed.

On the wire: protocol 18 to 19, `PLAYER_STATE` 43 to 53 bytes; `kSnapBodyMax` 1,094 to 1,084 so
the largest snapshot still fits a datagram with the state, a `PING`, a `PONG`, a `STALL` and a
`REL_ACK`. The parser refuses a `rot` part of -32,768 (the fuzz invariant: accepted input
re-encodes byte for byte); any `lean` byte is a weight of 0 to 3.98, which the animation clamps
to its own blends (`xAnimFileEval`). `tests/netfuzzcore.cpp` checks the rule and has a seed with
both fields.

**The pose log and check.** With `TSSM_COOP_LOG`, each game logs its own model's pose on its
logged frames (`pose self`) and the partner's pose drawn from the state of such a frame, the first
time it is drawn from it (`pose drawn`): the root's up vector, the bones' up vectors summed in the
model's space (the body's lean, the wheels), the two weights, the animation and whether it is in a
transition's blend. `coop_test.py --variant drive` now goes on after the crates: both cars drive
and turn (the guest with a boost), then both are put on BB01's 7-degree slope west of the start
(1620) and stand there until 2000. `pose_checks` matches each screen's drawn partner car with its
owner's own at the same frame: the root's up within 3 degrees always; the body within 10 degrees
and the weights within 0.1 where the owner's car plays the drawn animation and is not in a blend
(the puppet's own way since M1); at least 20 frames compared, 5 on flat ground, 5 tilted 4 degrees
or more and one leaning into a turn (a weight 0.25 or more off upright), on each screen. The 20
frames after a test's `TSSM_TEST_PLACE` move are not compared: the move makes the car's lean jump
(the game's bun lags behind it), and the drawn car is between the states before and after. Fixed,
the worst seen were 1.0 degree up, 7.2 degrees of body (a car settling on its springs on the
slope) and 0.05 of weight; before, 21 degrees of body at rest (48 in a turn), a weight 1.0 off
at rest (2.0 at most), and the slope's 7 degrees up. The owner's own bones are the pose its
screen shows, evaluated before the car sets that frame's lean (`zCar::UpdateAnimState`; at a
full swing the logged bones match the weight of the frame before), so they run one frame behind
the weight sent; where the lean swings fully in one frame (a car put back after a wreck, 32 degrees in
`car-wreck`) the two differ for that frame. That is why the check is on the drive variant only.

Tests (2026-12-07, Xbox files): `tssm_nettest` 1,437 of 1,437 on x64 and x86 (ctest 25 of 25 on
both); the co-op-off build builds; `coop_id_test.py` passes; `coop_test.py` `drive` 29 of 29
(the pose rows: 182 and 105 frames compared, 48 and 29 tilted, worst 0.8 degrees up, 5.7 of
body, 0.031 of weight), the same with a 32-bit guest 29 of 29, and 27 of 29 on a build without
the drawing change (only the two pose rows fail: 7.3 degrees up, 48 of body, a weight 2.0 off);
`car-wreck` 28 of 28, `car-health` 27 of 27, `DE01 normal` 27 of 27, `levels` 47 of 47. Studies
with both cars driving, turning and boosting (the host's infinite nitros) on BB01, TT02, GG02 and
PT02 pass the same pose rows wherever the car moved (PT02: boosting, and a car tilted 28 degrees on
a ramp drawn within 1.5). Characters are unchanged in practice: in `DE01 normal` both stay upright
and their weights are 0, as before.

Not covered: the puppet still takes a new animation at once, without the transition's blend
(2.3); the partner's car is drawn whole, without its damage models and smoke, and its propeller
turns only with its animation (the owner's turns by code, `zCar::UpdatePropellor`). The slides'
sled gets the same weights and orientation but was not tested here.

## 24. The guest's slide through crates (protocol version 19)

Owner's test 2026-12-06, corrected: "The crates and Rub-a-Dub-Dub kill the momentum of the guest not
the host", and, asked which crates, "Rub a dub dub, all boxes." DE02's crates are `WOOD_CRATE_100`
to `109` (Tiki enemies): a line of three on a slide (102, 101, 100 in the order the sled meets
them) and a stack of seven.

**What single player does.** The sled's slide is an attack: every frame a sphere a little ahead of
the player (`zEntPlayer.cpp`, the `PLYR_ATAK_SLIDE` look-ahead after the move) hits what it touches,
and a crate's `zNMETiki::Damage` sends it to its dying goal at once; it is hidden and stops being
solid one or two frames later, about 1.7 units before the sled reaches it. The sled goes through
all three crates of the line without losing speed (a run placed 7 units before crate 102 at 12
units a second: 11.4, then 12.9 at crate 100, the slide's own pull).

**The guest, before this change.** The crate is the host's (5.5): the guest's `Damage` hook sends
the hit to the host (`EV_HIT`, attack 8, the slide) and leaves its copy alone. The host applies it
on the next frame and the crate breaks there, but the guest's copy stays solid until the host's
world shown on the guest has it hidden: half a round trip, the next snapshot, and the 100 ms the
guest draws the host's world back (`kInterpDelayMs`). Meanwhile the sled runs into a solid box. On
one PC (`coop_test.py --variant slide`) the guest's crate log has crate 102 solid for 9 frames
after the hit: the sled's speed falls from 12.1 to 2.1 units a second, then it slides along the
box's side at 8.7 with its way pinned, and goes on only when the box vanishes; with
`TSSM_COOP_NETSIM=80,20,5` the box stays solid 19 frames (320 ms). A head-on hit is a full stop
for that long. The slide's own speed (`SlideTrackVel`) is not lost on this track (the sled stays on
it, so `zEntPlayerTSlideUpdate` does not take the speed from the blocked movement); what the
player sees is the stop and the push aside at every crate. The host's own slide is not affected
(its crates are its own).

**Now.** When the guest's slide hits a crate the host owns and the claim goes out
(`iCoopGuestHit`), the guest's copy stops being solid for this player at once
(`iCoopWorldPassStart`: the players' bit of its `chkby`, as 13.1's `MatchPlayers` takes it), so the
slide goes on as in single player. The host still decides:

- **`EV_HIT_ANSWER`** (new, host to guest): after every guest hit on a crate, the host says whether
  the crate is whole (`HA_WHOLE`: there, open to hits and solid for players, so the claim was
  refused or did nothing) or not (`HA_BROKEN`: broken by this hit or before it). At most 30 answers
  a second (`kAnswersPerSec`), so a flood of claims cannot fill the host's event queue.
- **Broken:** the slide goes on; the copy stays passable until the host's world shown here has it
  broken (its splinters play then, as before), and is then the host's again, as any copy (solid
  again if the host's comes back, as after a level reset).
- **Whole:** the copy is solid again and this player is put back where its slide hit the crate,
  with the slide's speed at 0, as a crate that stays stops the sled; for a second its later hits
  on that crate do not let it through again (they are still sent, so the crate breaks once the
  host takes one). Not put back from more than 40 units away (it was moved since). The crates its
  slide went into after this one and still waiting for their answers end there too (solid again,
  no new pass for a second): they are behind it now, and their own "whole" answers would otherwise
  move it on to where it met them, past this crate or inside it (`passSeq`, the order passes began
  in). Their answers, when they come, find no pass and are only logged.
- **No answer** in 1.5 s (a broken link): the copy is solid again; this player is left where it is.
  When the host's world stops being shown, every such crate is solid again at once, this player
  left where it is: the host's states gone stale, the link dropped (Rejoin's retries included) or
  the session over (`GiveBackPlayers`, which all three call; `GuestPasses` does not run while the
  link is down or after the session).

Only the slide does this (the attack that carries the player on through what it breaks); the
other attacks stop where they hit, as before. The Patty Wagon's crashes (`ATK_CAR`) and Patrick's
Cartwheel may meet the same short block on a guest's crate; not changed here (owner question).

On the wire (protocol version 19): `EV_HIT_ANSWER` (type 22, 12 bytes): `scene u32`, `table u32`
(the level's shared table), `net ID u16` (below 1,024), `answer u8` (1 broken, 2 whole). From the
guest it is a protocol violation; the guest acts only on an answer for its current level's table
and a crate it is waiting for, and logs the others. `tssm_nettest` [2h5] (round trip, layout,
refused from the guest, cut short, the ID's and the answer's ranges), and `tests/netfuzzcore.cpp`'s
`validate_payload` and fuzz seeds (two answers beside a state).

Tests:

- `coop_test.py --variant slide` (DE02): both players held at the level's start
  (`TSSM_TEST_HOLD`); the guest's sled is put 7 units before crate 102 and sent into the line at 12
  units a second (`TSSM_TEST_SLIDE`, the sled's own speed for its first frames); while the host's
  game is paused (start) it slides into the stack; then the host's level reset (a lost chance,
  `TSSM_TEST_RESET`) makes the line whole and the host's sled does the same slide. Rows: the host
  answered broken for the line; for each crate of the line the guest's speed in the 10 frames
  after it within 10% of the host's on the same crate, the time from 3 units before to 3 units past
  it within 15%, and its slowest frame there at least 75% of the host's; and while the host was
  paused, the host answered whole, the guest was put back and did not get past the stack's row.
  The host's pause (its frames 1250 to 1500) comes well after the guest's line (its 900 to 1000)
  and covers the guest's stack (its 1250), the guest's frames running behind the host's. Before
  this change the line's rows fail (slowest frame 2.3 against the host's 11.4 at crate 102, 8.9 and
  9.0 against 12.0 and 12.5 at 101 and 100; 0.10 s lost at crate 102) and the stack's row fails (no
  answer, no put back); after it all pass (slowest frames 11.9, 12.5, 13.0; the host's equal single
  player's on the same path: 11.4, 12.0, 12.5). The same under `--variant netsim --fight slide`
  (answers after 200 to 233 ms; the stack's put-backs 0.25 to 1.65 units) and with a 32-bit guest
  (`--guest-exe`).
- `coop_test.py --variant slide-late` (DE02, review fixes): the host's answers come 600 ms late
  (`TSSM_COOP_NETSIM=600,0,0` on the host only, so the claims still arrive at once; 800 ms made the
  join's 10 s handshake fail now and then) and its game is paused while the guest is at the line,
  so every answer is "whole". The guest's sled is placed before crate 102, held 1.7 s and sent into
  the line: it goes into 102 and 101 before 102's answer. Rows: two or more passes before the first
  put-back; the first put-back is at the first crate met, and no later crate's answer puts the guest
  back again before its next pass; no jump over 1.5 units between frames in that time. (The sled's
  own speed is then held at 0 so it only creeps back into 102: a placing and a put-back of several
  units within 2 s look like a teleport to the host, which then ignores the guest's place for 2 s.)
  Then the same slide again, and the guest presses Stop (`TSSM_TEST_COOP_TAB`) about 16 frames
  after going into 102, with no answer yet: the crate log's next state of 102 must be solid, within
  3 frames, with the player still by it (not the sled's own hit a frame later, which breaks it as
  this game's own crate now, nor the level's reset to the checkpoint that follows a session's end
  when the level is not as the guest's game had it: both would hide a crate left passable). Before
  these fixes the last three rows fail (a later crate's answer moved the guest 4.8 units in a frame;
  after the Stop crate 102 stayed passable until the reset); after them all pass, also with a 32-bit
  guest.
- `TSSM_TEST_PLAYERLOG`'s line ends with the slide's speed, its sliding bits and the frame's time;
  `TSSM_TEST_CRATELOG=first-last` logs the crates near the player when they change (shown, solid,
  open to hits); `TSSM_TEST_HOLD` and `TSSM_TEST_SLIDE` take up to four windows.

## 25. Four pieces in one build: protocol version 19

v099-int puts four co-op pieces built apart into one build: v099-bowlcoop (22, protocol 18) with
v099-combo's newer commits, v099-mtd (the host's second of protection after a guest's token, the
end of 21.5), v099-c3-car (23) and v099-c3-slide (24). Each of car and slide changed the wire and
called its format 17, and 17 (v099-combo's SpongeBowl port bits, 19 and 26) and 18 (22's `BOWLS`) already
named two others. The number is how two games refuse a partner whose messages differ (4.4), so no
two formats may share one: the merged format is 19, which is 18's with `PLAYER_STATE`'s `rot` and
`lean` (53 bytes, 23) and `EV_HIT_ANSWER` (event type 22, 24). The two did not overlap: car added
no message or event and slide no message, `MSG_BOWLS` is still 18 and `EV_HIT_ANSWER` the only 22.
v099-combo's later commits came in last; one of them is 26.1 (a guest's ball on the host's movers),
with no wire change. Its section 26 was written as 22 on v099-combo and is numbered after 25 here.
`kSnapBodyMax` stays 1,084: the snapshot's room is counted with the 56-byte `PLAYER_STATE` and its
message header, and `BOWLS` (at most 400 bytes, `kBowlsBudget`) is taken out of it as the host's
snapshot reserve (22.2), as before; the largest `BOWLS` (841 bytes) still fits a datagram beside
a 53-byte state (`tssm_nettest` [2h4]).

The co-op version the Co-op tab shows is not a constant: it is the first 8 hex digits of
SHA-256("tssm-coop build/2 <fingerprint> proto <kProtoVersion>") (`iNet::build_id`,
`version_code`), where the fingerprint is `tools/coop_id.cmake`'s SHA-256 of the git object IDs of
the game code's trees and the covered co-op and protocol files (14.1). The merged tree's covered
files differ from every branch's and its protocol is 19, so its code is new on both counts; the
known answers of `tssm_nettest` [2e] were at protocol 19 there; since 31 the tree is protocol 20 and
[2e]'s answers are at 20.

## 26. The combined 0.9.9 tree (protocol version 17)

This section describes `v099-combo`'s tree before the merge into this tree; its 17 is `v099-combo`'s
number; the merged tree was protocol 19 (25) and is 20 since the talks came in (31).

`v099-combo` puts 21's co-op fixes (`v099-coop2`, protocol 16), the SpongeBowl's two options
(`v099-bowl`) and the mod text, movie test and start-up work (`v099-sbmr`) together on `v099-dev`.
`v099-bowl` had put the SpongeBowl's port word bits 13 and 14 (19, 17.1) into protocol 14 in place,
while 21 moved the protocol to 15 and 16, and a protocol 16 build refuses those bits. So the
combined tree is protocol 17 (`kProtoVersion` in `iNetProto.h`); nothing else on the wire changed
for it. A build of 21's branch alone and a build of this tree refuse each other at the handshake (a
different version), and the co-op version code is new, so the PC, the phone and the Switch are
built from this tree together.

### 26.1 A guest's SpongeBowl ball on the host's movers (no wire change)

A review of the combined tree found that 15.12's hook took only hits with no sender. A rolling
SpongeBowl ball sends its two hits (BubbleBowl, then the plain hit) with itself as the sender
(`xEntBoulder_Update`), so a guest's ball never asked the host: only the upgraded ball's blast,
sent with no sender, did. The movers and plain objects whose only link starts on the SpongeBowl's
hit (by the level data: PT01's `SECRET_PADDLE_MECH_01`, PT03's paddle wheels, TR02's bridge paddle,
sea-monster heads, `WALLSURF_CANNON_SIMP_0` and `MONSTER_2_SIMP`, TR03's eyestalk boss and
sea-monster heads) moved only in the guest's own game, and the host's snapshots put them back.
Every ball was like this, the first one included; it did not come from "Multiple bowling balls".

Now `zEntEvent` passes the sender to `iCoopGuestThingHit`, which also takes a hit whose sender is
this player's ball (`zEntPlayerGetBBowl()`, which is the older ball whose update runs, with
"Multiple bowling balls"); any other sender is still left alone, so a level's own boulder never
makes a claim. Nothing changed on the wire or on the host: the claim is 15.12's `EV_THING_HIT`,
checked with 15.12's bowl reach (60 from the guest, as its enemy claims have, and 3 of slack; the
game ends a ball 60 from SpongeBob) and its limits. The guest's log line ends "(by the SpongeBowl
ball)". Single player and co-op off are unchanged: the hook is one flag test, never set then.

Test: `coop_test.py --variant thing-hit-bowl` (PT01; the guest is SpongeBob by its own `[coop]
character` and is put on the paddle; `TSSM_TEST_EVENT`'s new `bowl` sends the ball's two hits as
`xEntBoulder_Update` does): the guest asks the host and the host's paddle runs its link. Before
the fix it failed there ("asked: no; applied: no").

## 27. The owner's answers of 2026-12-07: DE02's tower and DE01's opening talk

Written as 21.6 on `v099-coop3` (protocol 16, no wire change) and numbered after 26 here.

The owner said where the stuck camera was: "after hitting the second target in rub a dub dubb after
the spiral mountain by the first extras chest. The guest hit the target and it played the tower
destruction animation. The guest remained stuck and the camera remained stuck too" (the owner's
build: co-op version bd7f4a84, protocol 14, `v099-dev` `d7d31f4c`); and that in DE01's opening the
guest's camera stayed stuck after the host's talk with Mindy, with the talk's exit-button prompt
left on screen, until the host started the spitter's cutscene.

**DE02's towers.** Plankton's five horn towers each fall by a script. Taken as "the second target":
tower 1, the sign at -72.6 34.5 -111.2 that the slide runs through (`TOWER_1_START_FALL_TRIG`, a
trigger walked into; tower 0, near the start, is the first, and the chest `TCHEST_PWRUP_03` stands by
tower 1's top). The five:

| Tower | Started by | The player's control and camera | Given back by |
|---|---|---|---|
| 0 (7.5 15.5 -15) | `TOWER_0_START_FALL_TRIG` | not taken | - |
| 1 (-72.6 34.5 -111.2) | `TOWER_1_START_FALL_TRIG` | `TOWER_1_FALL_SCRIPT_01`: FreezePlayer, Invisible, StartConversation, camera Switch | `TOWER_1_FALL_SCRIPT_02` at 4.25 s, which only the tower's boulder reaching `TOWER_1_BLDR_TRIG_03` runs |
| 2 (-132.5 26.3 161.3) | its sign's Hit | `TOWER_2_DOMINO_SCRIPT` | the same script at 10.4 s |
| 3 (82.2 34.5 -118.0) | its sign's Hit or `TOWER_3_START_FALL_TRIG` | `TOWER_3_FALL_SCRIPT` | the same script at 7.6 s |
| 4 (92.8 42.0 51.9) | its sign's Hit | not taken | - |

Tower 1 is the one whose end waits on something the game simulates rather than on its own clock
(as DE01's camera-show targets and towers 2 and 3 do): `TOWER_1_FALL_SCRIPT_01` launches
`TOWER_1_BLDR` from `TOWER_1_BLDRGEN` at `TOWER_1_BLDR_MP_01` (1.25 s); `TOWER_1_BLDR_TRIG_02` throws it
on to `MP_02`, and `TOWER_1_BLDR_TRIG_03` runs `TOWER_1_FALL_SCRIPT_02` (the tower's fall, then the
player and camera back). The generator's object is `TOWER_1_FAKEBLDR_SIMP`, a plain object of each
game's own that rides the shared `TOWER_1_TRACK_PLAT_11` (5.5's carriers).

**Cause, in the owner's build.** The guest posed that carrier at unit scale (5.5, fixed since by
"poses frames at their own scale", `GuestPose` in `iCoopWorld.cpp`), which pulled its rider in by
the change of scale: the fake boulder sat at -93.9 41.3 -141.3 instead of -93.1 43.7 -144.5. The
boulder is born at its generator's object and takes that object's matrix (`xBoulderGenerator_Launch`);
launched from there, the guest's boulder flew a high arc of about 5 s instead of 1.25 s (which of the
two, the place or the matrix, bent the arc was not traced), stopped at -108.2 38.5 -75.2, short of
`TRIG_02`, and `TOWER_1_FALL_SCRIPT_02` never ran there: the guest stayed frozen and hidden
with the show's camera (two cameras, the shown one priority 192) for the rest of the run, the host
near or far. The host's own slide through the sign plays out on both builds. Shown three ways: the
owner's build (`old-x64`), stuck; this branch, the show ends in about 550 frames; this branch with
only that scale set back to 1 (an experiment build, not kept), stuck again, with the `carried`
check 9.3 off. So there is no new change for it here.

**Left as it is** (by 15.5's decision that a trigger walked into is each game's own): the guest's
slide through tower 1's sign runs only the guest's copy of the show. The host's tower stays up and
its trigger stays on, and the tower's moving parts, being shared movers, keep the host's poses on
the guest's screen. The guest's boulder still meets the carrier's collision as the host has it
(on), which did not stop it in any run.

**DE01's opening (a).** Since 21.3 the guest's copy of the host's talk follows the host's steps and
stops with it; the owner's case (the guest walking during the talk, then pressing through boxes the
host had closed) cannot happen. The `talk` variant now also checks, on the guest, after the host's
talk ends and the guest's B presses that follow: no text box of the talk shown (its text, prompt or
quit box; `TSSM_TEST_CAMLOG` now lists the text boxes shown), its control back, its camera group
down to the follow camera, and that it walks. Nothing waits for the spitter's cutscene.

**Test fixes found on the way.** `coop_test.py`'s music check (item 10 of 21) had been put in front
of the `talk`, `talk-full`, `movie` and `own-show` checks as an `if` that the rest hung on as `elif`,
so those variants ran only the music check; they run all their checks again. `TSSM_TEST_HOLD` takes
up to four ranges.

**Seen, not changed:** in DE02 a teeter's dressing (`TEETER_DRESS_SIMP_61_1` on
`TEETER_TOP_PLAT_61`) creeps on its carrier on both games, the host's one way and the guest's the
other (about 0.002 units per 300 frames each), until a level reset puts it back. In a DE02 run
whose host lives past about frame 2500 the `carried` check (0.1) fails on it; the host's own game
drifts too, so it is float drift of a carried child, not a lost movement. And `--scene DE02 --variant
follow` can end with the guest's sled just off the track, its song at the defeat's tenth before its
respawn, which the music check of 21.1 counts as a failure.

Tests: `coop_test.py --variant tower-fall` (DE02: the guest slides through tower 1's sign, then the
host from a few steps behind; each one's show gives its control and camera back within 650 frames,
the follow camera alone, the sled moving on; the guest's fails on the owner's build). An earlier layout of the same run
(the host's own slide 700 frames after the guest's, the guest held behind it) showed the host's show
leaves the guest's camera alone. `--variant talk`: the checks above.

## 28. An on-screen keyboard for every field on the phone and the Switch

Written as 21.6 on `v099-c3-pad` (the GUI only, protocol 16 unchanged) and numbered after 27 here.

Owner's test 2026-12-06: "Phone and switch need to have an on screen keyboard for everything, with a
small button for opening the system keyboard." Until now only the name and the join code had the
port's QWERTY pads (21, 14.3); on Android and the Switch a controller's A on "Your name" opened the
system keyboard (`NamePadForController` returned FALSE there, `gui/iGuiCoop.cpp`), and every other
field (the join form's address and password, the internet host's password and port, the Codes tab's
code box, name and filter, the Mods log's filter, a typed binding, the number boxes) had only the
system keyboard, which covers the lower half of a phone's screen and so the field it types into.

- **One pad for every field** (`gui/iGuiPad.cpp`, `docs/GUI.md` "Typing"): the name and code pads
  became one shared pad. Every text field goes through `iGui::TextField` (numbers through `IntField`
  and `FloatField`). On Windows, Linux and macOS that is ImGui's own field, unchanged, and the
  Co-op tab keeps its **Name pad** and **Code pad** buttons and the controller's A on the name.
  With `iGui::PadFirst()` (Android, the Switch, or `TSSM_GUI_TOUCH=1` on a computer for tests) the
  field is drawn read-only, so ImGui never asks for the system keyboard; a tap or A on it opens the
  pad right under its row (`iGui::PadHere`), and the small **Keyboard** button beside it makes the
  field editable and opens the system keyboard in it (the pad closes; the field goes to the top
  third of the screen). The pad lights the keys the field's own character filter takes: the name
  (letters with Shift, on by itself for the first; digits; `. - _`; Space), the address (`0-9`,
  `a-f`, `.`, and `: [ ]` on the symbols' page), the passwords and the Codes tab (every printable
  character: a symbols' page, `#+=`), a number (digits, `-`, `.` for seconds). The code pad keeps
  its keys and its Join. It types at the end of the text and Delete takes the last character; the
  code box's pad has Enter. A controller: the d-pad moves, A types, B deletes (on an empty field
  closes the pad), Y is Shift (the system keyboard on the code pad), X the symbols' page, Start is
  Done (Join). The pad never covers its field: it is drawn under the field's row and, for five
  frames after it opens, the window scrolls so the field and the whole pad are on screen; on a
  short screen the keys get shorter (and keep their width), as tall as fit with the field in what
  the window shows (the code box shows fewer lines below the shortest; see the end of this
  section). Sliders take no typed value with
  `PadFirst()` (a held A would open the system keyboard over them).
- **The code pad and the system keyboard together** (the risk v099-coop2 noted): with `PadFirst()`
  the code entry always opens with its pad, and its field never takes the keyboard focus by
  itself, so the system keyboard opens only from **Keyboard**, and the pad closes then.
- **After the review:** a number typed on the pad is applied key by key (as ImGui's `InputInt`
  applies typed digits), so tapping another field, **Use** or **Start hosting** without Done keeps
  it; - and + mark their edit (as `InputScalar`'s own do), so a Spinner's seconds changed by them
  are saved when the button is let go, and with the pad open they refresh the pad's copy of the
  number, which Done used to put back. A field left with the system keyboard goes back to the pad
  when the overlay closes or the field is not drawn for three frames, and the Keyboard button puts
  the cursor at the end of the text with nothing selected (ImGui's focus selects all).
- Nothing on the wire changed (still protocol 16). No decomp source changed.

Tests (`tools/pad_test.py`, one copy of the game; `tools/coop_test.py`): `TSSM_GUI_PAD_TEST`
drives the overlay with real SDL events (taps as SDL's touch mouse sends them, a virtual
controller). `coop_touch` (phone layout): the name, the address (the colon from the symbols' page),
the join password and the host's password (both matched without logging them) and the port (its
number pad) typed by taps, each pad and its field all in view, the system keyboard off throughout,
then the Keyboard button turns it on; `coop_pad`: A on the name opens the pad with the cursor on 1,
the d-pad and A type, Y is Shift, B deletes, Start is done; `codes_touch` and `codes_pad`: the
code box's two lines with Enter, Delete and Done, its name and the list's filter, by taps and by
the controller; `desktop`: on a computer's layout a tap puts the real keyboard in the field and no
pad or Keyboard button appears. `coop_test.py --variant lan-typed` (both layouts): the host's code
`1QAZ2WSX`; the controller's A on the Ready row opens the entry and its pad, the d-pad and A type
`1QAZ`, taps type `2WSX` and press the pad's Join: the guest joins; a `check` after the typing
reads SDL's own text-input state, which must be off. `lan-pads` and `lan-retry`
also check that the code's field stays in view above the pad. `numbers` (Spinners' seconds: + saved
with the pad closed, + with it open and Done, 25 typed and the pad closed without Done) and
`coop_numbers` (the port typed then another field tapped; the Keyboard button's text going on at
the end; the close path letting go of the system keyboard) cover the review's fixes.

**The two rows left open** (`v099-i2-pad`, on the merged tree): `codes_touch` (the code box's pad 1
pixel past the window) and `coop_touch` (a typed character lost now and then).

- **`codes_touch`.** The keys' height was worked out from the whole window's height (its title, tabs
  and the buttons under them counted as room) and then corrected frame by frame by how far the pad
  overshot; the correction could not go below the shortest key (a line and a half of text), and at
  1200x540 and scale 1.5 a three-line box (86 px), its spacing and a pad of the shortest keys (225
  px) need 321 px of the 320 the tab shows. Now `KeySize` takes the tallest whole-pixel key whose
  pad (`PadHeight`, the same arithmetic `DrawPad` lays out) fits under the field in what the window
  shows (`InnerClipRect`; a popup keeps its screen estimate), and the code box shows three lines,
  fewer when three would not fit over a pad of the shortest keys: 2 lines and 40 px keys there
  (36 the shortest). The shortest stays a line and a half of text: the key's letter still fits it
  with a margin, the keys keep their width, and it is reached only in windows under about 450 units
  tall, which no device's automatic scale gives (the Switch is 720 or 1080 units tall, phones about
  600).
- **`coop_touch`.** A real dropped tap, and one test weakness. The Co-op tab's "No games found yet"
  checklist appears 5 s (wall time) after the tab opens, 204 px at scale 1.5, above the join form;
  the pad scrolled it back only on the next frame, so on that one frame every key was 204 px lower.
  A tap whose release (or press) reached ImGui on that frame missed its key (2 of 10 runs of the
  merged build with a frame log: the release came where the key had been). On that frame the pad is
  now drawn where it was (the flow under it goes on where it would be), and its field and Keyboard
  button are hit-tested where they were, so the field does not take a press aimed at the top row.
  The test weakness: `type` aimed each tap at the previous frame's spots, which could be that one
  frame's (1 run of 10 tapped where the key had been for 16 ms); it now waits a frame after one in
  which what is above the pad moved. A third flake in the same run: the Keyboard button's row read
  SDL's text-input state, which ImGui's backend starts only in the window with the keyboard focus,
  and a test window can open behind another one (9 of those 10 runs; every time with the window
  shown without the focus, `SDL_WINDOW_ACTIVATE_WHEN_SHOWN=0`, on the merged build: SDL's text
  input off, the field typed in); `check` now also says whether the overlay asks for the system
  keyboard and whether the window has the focus, and "on" is SDL's text input on, or the overlay
  asking for it in a window without the focus ("off" is now stricter: neither).
- **Tests.** Every key `type` taps is checked to have typed its character; `view` reads the keys'
  height against the shortest and a box's lines. `taps_moved` grows the space above the address
  field by 204 px on a key's release frame, shrinks it on the next press, grows it by 40 (the
  field then lies over the top row's old place) on a press and shrinks it on a release: all four
  keys type (with the fix turned off in a control build, all four were lost). `size_switch`,
  `size_docked`, `size_phone` (a 3120x1440 phone at its automatic 2.375, as 1560x720 at 1.1875)
  and `size_short` (1200x500 at 1.5) open the Codes tab's three pads at the devices' sizes.

## 29. Which talks the guest sees, and Skip all movies (protocol version 20)

Written as 21.6 on `v099-c3-talks`, whose wire format was called 17 there, and numbered after 28 here;
in this tree its two wire changes are part of protocol 20 (31).

The owner was asked whether the guest should also see talks the host starts alone (21.3 shared
only a talk both games ran). The answer (2026-12-07): "No, just the mandatory ones at the
beginning. In I'm ready depression though, the Mindy talk there should be synced. Any talks that
actually do anything should be synced even at far distances." And for a guest with Skip all
movies on: "Follow host always."

Since protocol 21 (35, the owner's answer of 2026-12-08) a task's talk at its reminder or end
stage is shared as well, whoever starts it; the rule below still decides every other talk.

**The rule** (`TalkDoesSomething` in `iCoopFlow.cpp`, decided by the game that starts the talk, at
its start, from the talk's own data; `tools/coop_talks.py` has a copy and lists every level):

- A task box's talk whose end moves the task on does something: its **description** (the task
  starts), **success** or **failure** stage. Its begin, reminder and end stages are judged by
  their links, below.
- Else it does something when one of the links its text can send leads to something that is not
  the talk's own look, sound or framing. The links taken: the talk box's own on its start and
  stop, on a yes-or-no's answers (only when its text asks one), and on the signals its text has
  (`{signal:N}`; a talk with no text of its own: every signal). A pad's press on a prompt is not
  taken: the one who presses decides what follows (a level's challenge pad leads away, 7.2; a
  ring challenge's pad starts its own task talk, judged when it starts).
- Followed through a few steps (four, 32 things at most, as `LeadsAway`): a script or timer it
  runs, a condition it evaluates, a group's members, and what a trigger, timer, script, counter,
  condition or group does when the talk switches it on or off, resets or stops it (its own links
  and events); a dispatcher switched on or off likewise.
- The talk's **look and sound** (what a guest's copy of it sends, `TalkLooks`): cameras, sounds,
  text boxes and HUD texts, an NPC's talk moves (MindyStart, MindyEnd, its StartConversation and
  EndConversation, shown or hidden), the world's geometry hidden around it (JSPVisibility) and
  the dispatcher's music. Its **framing** (chat too, but not sent by a guest's copy,
  `TalkFrames`): the player's control, a teleport within the level, a screen fade, another talk
  box (it is judged when it starts) and a task box's talk, the pause and task screen, the HUD
  shown or hidden, a camera shake, particles, and a thing shown or hidden.
- Anything else does something: a move given (GivePowerUp), a gate run, a movie, a cutscene
  preloaded, a race or ring challenge started, a trigger or dispatcher switched that does
  something, a level reset, the Patty Wagon's engine, an arena's enemies let go.

So the level-start talks the owner called mandatory (a level's opening Mindy talk, an arena's
start) are all task descriptions or let something go, and are synced; a level's tutorial hints,
the challenge pads' prompts, the fly-throughs' captions, the boss's taunts and a task's reminder
that only repeats it are chat. No per-level list was needed: the rule decides every talk of every
level. In BB03 (I'm Ready... Depression), Mindy's talk, which her trigger forces on whoever
walks up, does something the first time (its description gives the Cartwheel task) and when the
tokens are there (its success opens the gate, gives the move and plays the movie); her reminder
and her end talk only repeat it.

**The host** (`iCoopTalkStarted`, hooked at the end of `start_talk` with the start's text and
callback): a talk that does something is sent (`TALK_START` with its text's asset ID, found by
the text's place among the loaded text assets) while the guest is in its level or arriving, then
its steps and its stop as in 21.3; one that only chats is not sent at all (logged: "only chats;
it stays this game's own"). Each frame (`HostTalkFrame`): a talk that ended without its stop (a
level reset after the host's defeat ends a talk past the stop's hook) sends its stop now; a talk
that runs when the guest comes into the level (or back into it, after a reconnect or a Rejoin) is
told again, its start and its steps so far. The host's `PLAYER_STATE` carries **PS_TALK** while
the talk the guest sees runs.

**The guest:**

- Its own copy of the same talk with the same text runs (a level's opening starts it on both):
  it follows the host's pace as in 21.3, and its links run as they always did there.
- Else, after 0.5 s (its own copy may still start), the host's talk is **shown**: the guest's
  game starts the same talk box with the host's text. A talk of its own that runs closes first
  (`stop_talk`, its own stop links run): the host's wins. The shown copy waits for the host's
  steps and answers (21.3), so its pages, voice lines and camera shots come in step; it takes the
  guest's control as a trap talk does (unless the host's talk_control cheat is on), and does not
  move the guest's player (`{teleport}` does nothing on it). Its links send only the talk's look
  and sound (`iCoopTalkShownEvent`, called by `zTalkBox`'s `trigger`): what the talk does comes
  from the host (the world through the state table, 15.4; moves, tokens and chests through the
  one progress, 13.3; its movies, 21.4; cutscenes, 7.3; a level change, 7.2). Each link held back
  is logged ("the host's talk shown here does not send event N to ID here").
- A talk of the guest's own that does something waits 1.5 s for the host's word (21.3); one that
  only chats is the guest's own at once.
- The level's automatic character switch waits for a talk (21.3, `iCoopFlowTalkBusy`), and a
  host's talk shown here may outlast the switch's own 30 s (seen in BB03, whose opening
  fly-through and Mindy's talk together took longer). The talks' branch made it in the 5 s after
  the talk; since 32 the 30 s count play only, so it is made whenever the talk ends.
- A movie of the guest's own (its own script's) ends when the host's talk that does something, or
  another movie of the host's, starts after it (`iCoopMovieCut`, from the I/O thread's count of
  the host's talk starts); a talk of the guest's own closes when the host's movie plays on it.

**A guest is never left frozen.** The shown copy ends, and what it opened is closed (the cameras'
talk, Mindy's, the hidden geometry: `CloseOpened`), when the host's stop comes and its steps are
taken (or 3 s after the stop came, if they are not); when the host leaves the level or is not
heard for 3 s; when the session goes (`iCoopFlowOffline`, also for a guest joining again: a copy
of its own that followed goes on at its own pace) or co-op stops; at a level change (the talks
are the level's); after a Rejoin (the reload). A stop that never came (a lost one, or one the host
could not send) ends it too: once the host's own state, fresh and in this level, has said for
1.5 s that it runs no talk the guest sees (no PS_TALK); the host's talk then counts as over there
too (30). The host's defeat ends its talk with the level reset, and its stop is sent then
(above).

**Skip all movies.** A guest with `[game] skip_all_movies` on still plays the host's story movies,
which the host's start and skip lead (21.4): `iFMVPlay` skips a movie by the setting only when it
is not the host's (`iCoopMovieFollowsHost`). The setting still skips the movies the guest plays
alone (its own script's start of a movie the host does not play, the upgrade film, the title's),
and a host with it on skips its own movie at once, which ends the guest's copy at once (21.4).

**On the wire (protocol 20).** `EV_TALK`'s `TALK_START` carries the text's asset ID in `bits`
(0: the box's own text; any value is taken, the guest shows the talk only when it names one of
its own loaded TEXT assets, 30); `level` stays 0. `PLAYER_STATE`'s flags bit 6 is `PS_TALK`, refused
from the guest by the parser and never written by the guest's encoder; bit 7 stays reserved.
`tests/netfuzzcore.cpp`'s `validate_payload` checks both, and its talk seed has a start with a
text and a host's state with PS_TALK.

**Tests.** `tssm_nettest` ([2] reserved bit 7, [2e] protocol 20's IDs, [2h3] a start with its text,
PS_TALK from the host only). `coop_test.py`:

- `--variant talk-depression` (BB03): the host's game runs Mindy's trigger script
  (MINDY_FORCE_SCRIPT, `TSSM_TEST_EVENT`): her description talk teleports the host to her, about
  110 units from the guest at the level's start. The guest shows it (no copy of its own), stays
  frozen and in place while it presses A and walks, its copy holds back the talk's teleport and
  scripts, ends with the host's (the same steps, within a second), and the guest walks after it.
- `--variant talk-far` (TT01): the host, put at the ring challenge's pad 120 units away, starts its
  task talk (`TSSM_TEST_EVENT`'s new `talk`: StartConversation) and answers yes; the guest shows
  it as above, takes the yes but holds back the challenge's start (RingChallengeStart on OnYes);
  then the host opens the combat arena pad's prompt, which only chats: not sent, and the guest
  walks meanwhile.
- `--variant movie-skipall` (DE01): as `movie`'s first part with the guest's Skip all movies on:
  the host's movie 20 plays on the guest and ends with the host's skip; the guest's own start of
  the same script later is skipped by its setting.

**The list** (`tools/coop_talks.py <game files> --summary`, the same for the Xbox and GameCube
files; `--all` gives one row per text with the link that decides). "The guest sees it" names each
text that does something with the stage that moves its task on, or the first link that does
something; the rest stay the game's own that starts them.

| Level | Talk box (what starts it) | The guest sees it with the host | Stays the starter's own |
| --- | --- | --- | --- |
| AM01 | ENDING_TALKBOX_01: no starter in the data | - | its current text |
| AM01 | START_TALKBOX_01 (level start): task START_TASKBOX_01 (script WAVE1_START_SCRIPT_01) | challenge_start_text (description) | - |
| AM02 | ENDING_TALKBOX_01: no starter in the data | - | its current text |
| AM02 | START_TALKBOX_01 (level start): task START_TASKBOX_01 (script WAVE1_START_SCRIPT_01) | challenge_start_text (description) | - |
| AM03 | ENDING_TALKBOX_01: no starter in the data | - | its current text |
| AM03 | START_TALKBOX_01 (level start): task START_TASKBOX_01 (script WAVE1_START_SCRIPT_01) | challenge_start_text (description) | - |
| AM04 | ENDING_TALKBOX_01: no starter in the data | - | its current text |
| AM04 | START_TALKBOX_01 (level start): task START_TASKBOX_01 (script WAVE1_START_SCRIPT_01) | challenge_start_text (description) | - |
| B401 | HINT_TALKBOX: script BOSS_TAUNT_01_SCRIPT; script BOSS_NEP_TAUNT_03_SCRIPT; script BOSS_NEP_TAUNT_01_SCRIPT; script BOSS_HIT_03_SCRIPT; script PAT_HINT_02_SCRIPT; script SB_HIT_02_SCRIPT; script BOSS_HIT_01_SCRIPT; script BOSS_TAUNT_02_SCRIPT; script BOSS_NEP_TAUNT_04_SCRIPT; script BOSS_NEP_TAUNT_02_SCRIPT; script PAT_HINT_03_SCRIPT; script SB_HIT_03_SCRIPT; script BOSS_HIT_02_SCRIPT; script PAT_HINT_01_SCRIPT; script SB_HIT_01_SCRIPT; script BOSS_TAUNT_03_SCRIPT | - | boss_taunt_01_text; boss_nep_taunt_03_text; boss_nep_taunt_01_text; boss_hit_03_text; pat_hint_02_text; sb_hit_02_text; boss_hit_01_text; boss_taunt_02_text; boss_nep_taunt_04_text; boss_nep_taunt_02_text; pat_hint_03_text; sb_hit_03_text; boss_hit_02_text; pat_hint_01_text; sb_hit_01_text; boss_taunt_03_text |
| BB01 | FLYTHROUGH_TALKBOX_01: no starter in the data | - | its current text |
| BB01 | LAPCOUNTER_TALKBOX: no starter in the data | - | its current text |
| BB01 | MINDY_1_MAINCHAL_TALKBOX (level start): task MINDY_1_MAINCHAL_TASKBOX (CameraFly FLYTHROUGH_WIDGET, Dispatcher MINDY_CONVER_DISP, script RACE_1_END_SCRIPT, talking to MINDY_NPC, talking to PATRICK_NPC, talking to SPONGEBOB_NPC) | mainchallenge_description_text (description); mainchallenge_reminder_text (reminder): PattyWagonStartEngine to Player PLAYER_WIDGET; mainchallenge_success_text (success) | - |
| BB01 | MINDY_2_TIMERACE_TALKBOX: task MINDY_2_TIMERACE_TASKBOX (after task MINDY_1_MAINCHAL_TASKBOX, script RACE_2_END_SCRIPT) | time_description_text (description); time_reminder_text (reminder): RaceTimerReset to RaceTimer TIMERACE_TIMER; time_success_text (success) | - |
| BB01 | MINDY_3_RINGRACE_TALKBOX: task MINDY_3_RINGRACE_TASKBOX (after task MINDY_2_TIMERACE_TASKBOX, script MINDY_2_END_SCRIPT, script RACE_3_END_SCRIPT) | ring_description_text (description); ring_reminder_text (reminder): RingChallengeStart to RingControl RING_CONTROL; ring_success_text (success) | - |
| BB01 | MINDY_4_MANTIME_TALKBOX: task MINDY_4_MANTIME_TASKBOX (after task MINDY_3_RINGRACE_TASKBOX, script MINDY_3_END_SCRIPT, script RACE_4_END_SCRIPT) | manlytime_description_text (description); manlytime_reminder_text (reminder): RaceTimerReset to RaceTimer MANTIME_TIMER; manlytime_success_text (success) | - |
| BB01 | MINDY_5_BESTTIME_TALKBOX: task MINDY_5_BESTTIME_TASKBOX (after task MINDY_4_MANTIME_TASKBOX, script MINDY_4_END_SCRIPT, script MINDY_5_END_SCRIPT, script RACE_5_END_SCRIPT) | beattime_description_text (description); beattime_reminder_text (reminder): PattyWagonStartEngine to Player PLAYER_WIDGET; beattime_success_text (success) | - |
| BB02 | PLAT_CAM_TALKBOX_01: no starter in the data | - | its current text |
| BB02 | TUTORIAL_TALKBOX_LARGE: Timer TUTORIAL_WOODCRATES_TIMER_01 on Expired; Timer TUTORIAL_CHECKPOINT_TIMER_01 on Expired; Timer TUTORIAL_SBWALLJUMP_TIMER_01 on Expired; Timer TUTORIAL_EXTRAREWARD_TIMER_01 on Expired | - | tutorial_woodcrates_text; tutorial_checkpoint_text; tutorial_sbwalljump_text; tutorial_extrareward_text |
| BB02 | TUTORIAL_TALKBOX_SMALL: Timer TUTORIAL_JUMP_TIMER_01 on Expired; Timer TUTORIAL_GOO_TIMER_01 on Expired; Timer TUTORIAL_DESTRUCTIBLEWALL_TIMER on Expired; Timer TUTORIAL_TELEPORT_TIMER_01 on Expired; Timer TUTORIAL_KRABBYPATTY_TIMER_01 on Expired; Timer TUTORIAL_SPRINGBOARD_TIMER_01 on Expired; Timer TUTORIAL_TREASURECHEST_TIMER_01 on Expired; Timer TUTORIAL_DOUBLEJUMP_TIMER_01 on Expired; Timer TUTORIAL_KARATESPIN_TIMER_01 on Expired; Timer TUTORIAL_MANLINESSPOINTS_TIMER_ on Expired | - | tutorial_jump_text; tutorial_goo_text; tutorial_destructiblewall_text; tutorial_teleportbox_text; tutorial_krabbypatty_text; tutorial_springboard_text; tutorial_treasurechest_text; tutorial_doublejump_text; tutorial_karatespin_text; tutorial_manlinesspoints_text |
| BB03 | ABILITY_TALKBOX: task ABILITY_TASKBOX (script MINDY_FORCE_SCRIPT, talking to MINDY_NPC) | ability_description_text (description); ability_success_text (success) | ability_reminder_text (reminder); ability_end_text (end) |
| BB03 | AMBUSH_WARP_TALKBOX_01: Trigger AMBUSH_WARP_TRIG_01 on EnterPlayer | - | AmbushText |
| BB03 | MAINCHALLENGE_TALKBOX: no starter in the data | - | its current text |
| BB03 | RING_PROMPT_TALKBOX: RingControl RING_CONTROL_01 on RingChallengeFailed; RingControl RING_CONTROL_01 on RingChallengeSuccess; TalkBox RING_TALKBOX on TalkBox_OnStop; Cond RING_CHALLENGE_COND on True | - | its current text; ChallengePadText |
| BB03 | RING_TALKBOX: task RING_TASKBOX (TalkBox RING_PROMPT_TALKBOX) | RingDescriptionText (description); RingReminderText (reminder): RingChallengeStart to RingControl RING_CONTROL_01; RingSuccessText (success); RingFailureText (failure) | RingEndText (end) |
| BB03 | SECONDARY_TALKBOX: no starter in the data | - | its current text |
| BB03 | WRONGCHAR_TALKBOX: task WRONGCHAR_TASKBOX (talking to MINDY_NPC) | - | mindy_wrongchar_text (begin) |
| DE01 | ABILITY_TALKBOX (level start): task ABILITY_TASKBOX (script FLYTHROUGH_END_SCRIPT, talking to MINDY_NPC) | ability_description_text (description); ability_success_text (success) | ability_reminder_text (reminder) |
| DE01 | FLOATINGBLOCK_WARP_TALKBOX_01: Trigger WARP_FLOATINGBLOCK_TRIG_01 on EnterPlayer | - | FloatingBlockText |
| DE01 | FLYTHROUGH_TALKBOX_01: no starter in the data | - | its current text |
| DE01 | MAINTASK_TALKBOX: task MAINTASK_TASKBOX (after task ABILITY_TASKBOX, script MINDY_TRANSITION_SCRIPT) | mainchallenge_description_text (description); mainchallenge_success_text (success) | mainchallenge_reminder_text (reminder); mainchallenge_success_text (end) |
| DE01 | SECONDARY_TALKBOX: task SECONDARY_TASKBOX (no starter in the data) | secondary_description_text (description); secondary_success_text (success) | secondary_reminder_text (reminder); secondary_end_text (end) |
| DE01 | SPONGEBALL_WARP_TALKBOX_01: Trigger WARP_SPONGEBALL_TRIG_01 on EnterPlayer | - | SpongeBallText |
| DE01 | TUTORIAL_TALKBOX: Timer TUTORIAL_BASHBUTTON_TIMER_01 on Expired; Timer TUTORIAL_BASHMOVE_TIMER_01 on Expired; Timer TUTORIAL_DJUMP_TIMER_01 on Expired; Timer TUTORIAL_FLINGER_TIMER_01 on Expired; Timer TUTORIAL_BUNGEE_TIMER_01 on Expired; Timer TUTORIAL_BUNGEE_TIMER_02 on Expired; Timer TUTORIAL_HAZARD_TIMER_01 on Run; Timer TUTORIAL_BASHPLAT_TIMER_01 on Expired; Timer TUTORIAL_FLOATCRATE_TIMER_01 on Expired | - | bashbuttontutorial_description_; helmetbashtutorial_description_; doublejumptutorial_description_; hazardtutorial_description_text; bungeetutorial_description_text; bungeechallengetutorial_descrip; flipplatformtutorial_descriptio; hovercrate_description_text |
| DE01 | WRONGCHAR_TALKBOX: task WRONGCHAR_TASKBOX (talking to MINDY_NPC) | - | mindy_wrongchar_text (begin) |
| DE02 | FLYTHROUGH_TALKBOX_01: no starter in the data | - | its current text |
| DE02 | MINDY_1_MAINCHAL_TALKBOX: task MINDY_1_MAINCHAL_TASKBOX (Dispatcher MINDY_CONVER_DISP, ScreenFade FLYTHOUGH_SCREEN_FADE, script RACE_1_END_SCRIPT, talking to MINDY_NPC, talking to PATRICK_NPC, talking to SPONGEBOB_NPC) | mainchallenge_description_text (description); mainchallenge_reminder_text (reminder): UnfreezePlayer to Player PLAYER_WIDGET; mainchallenge_success_text (success); mainFailureText (failure) | - |
| DE02 | MINDY_2_TIMERACE_TALKBOX: task MINDY_2_TIMERACE_TASKBOX (after task MINDY_1_MAINCHAL_TASKBOX, script RACE_2_END_SCRIPT_L, script RACE_2_END_SCRIPT_W) | time_description_text (description); time_reminder_text (reminder): ForceSceneReset to Dispatcher DE02_DISP; time_success_text (success) | - |
| DE02 | MINDY_3_RINGRACE_TALKBOX: task MINDY_3_RINGRACE_TASKBOX (after task MINDY_2_TIMERACE_TASKBOX, script MINDY_2_END_SCRIPT, script RACE_3_END_SCRIPT) | ring_description_text (description); ring_reminder_text (reminder): UnfreezePlayer to Player PLAYER_WIDGET; ring_success_text (success) | - |
| DE02 | MINDY_4_MANTIME_TALKBOX: task MINDY_4_MANTIME_TASKBOX (after task MINDY_3_RINGRACE_TASKBOX, script MINDY_3_END_SCRIPT, script RACE_4_END_SCRIPT_L, script RACE_4_END_SCRIPT_W) | manlytime_description_text (description); manlytime_reminder_text (reminder): ForceSceneReset to Dispatcher DE02_DISP; manlytime_success_text (success) | - |
| DE02 | MINDY_5_BESTTIME_TALKBOX: task MINDY_5_BESTTIME_TASKBOX (after task MINDY_4_MANTIME_TASKBOX, script MINDY_4_END_SCRIPT, script MINDY_5_END_SCRIPT, script RACE_5_END_SCRIPT_L, script RACE_5_END_SCRIPT_W) | beattime_description_text (description); beattime_reminder_text (reminder): ForceSceneReset to Dispatcher DE02_DISP; beattime_success_text (success) | - |
| GG02 | FLYTHROUGH_TALKBOX_01: no starter in the data | - | its current text |
| GG02 | LAPCOUNTER_TALKBOX: no starter in the data | - | its current text |
| GG02 | MINDY_1_MAINCHAL_TALKBOX: task MINDY_1_MAINCHAL_TASKBOX (Dispatcher MINDY_CONVER_DISP, ScreenFade FLYTHOUGH_SCREEN_FADE, script RACE_1_END_SCRIPT, talking to MINDY_NPC, talking to PATRICK_NPC, talking to SPONGEBOB_NPC) | mainchallenge_description_text (description); mainchallenge_reminder_text (reminder): Collision_Visible_On to Platform GOOFY_PLAT_01; mainchallenge_success_text (success) | - |
| GG02 | MINDY_2_TIMERACE_TALKBOX: task MINDY_2_TIMERACE_TASKBOX (after task MINDY_1_MAINCHAL_TASKBOX, script RACE_2_END_SCRIPT_01) | time_description_text (description); time_reminder_text (reminder): PattyWagonStartEngine to Player PLAYER_WIDGET; time_success_text (success) | - |
| GG02 | MINDY_3_RINGRACE_TALKBOX: task MINDY_3_RINGRACE_TASKBOX (after task MINDY_2_TIMERACE_TASKBOX, script MINDY_2_END_SCRIPT, script RACE_3_END_SCRIPT) | ring_description_text (description); ring_reminder_text (reminder): RingChallengeStart to RingControl RING_CONTROL; ring_success_text (success) | - |
| GG02 | MINDY_4_MANTIME_TALKBOX: task MINDY_4_MANTIME_TASKBOX (after task MINDY_3_RINGRACE_TASKBOX, script MINDY_3_END_SCRIPT, script RACE_4_END_SCRIPT) | manlytime_description_text (description); manlytime_reminder_text (reminder): PattyWagonStartEngine to Player PLAYER_WIDGET; manlytime_success_text (success) | - |
| GG02 | MINDY_5_BESTTIME_TALKBOX: task MINDY_5_BESTTIME_TASKBOX (after task MINDY_4_MANTIME_TASKBOX, script MINDY_4_END_SCRIPT, script MINDY_5_END_SCRIPT, script RACE_5_END_SCRIPT) | beattime_description_text (description); beattime_reminder_text (reminder): PattyWagonStartEngine to Player PLAYER_WIDGET; beattime_success_text (success) | - |
| JK01 | ABILITY_TALKBOX (level start): task ABILITY_TASKBOX (script FLYTHROUGH_END_SCRIPT, talking to MINDY_NPC) | ability_description_text (description); ability_success_text (success) | ability_reminder_text (reminder) |
| JK01 | BL03_TALKBOX: Trigger BL03_SPONGEBALL_TRIG on EnterPlayer | - | SpongeBallChallengeText |
| JK01 | FB03_TALKBOX: no starter in the data | - | its current text |
| JK01 | FLYTHROUGH_TALKBOX_01: no starter in the data | - | its current text |
| JK01 | GATE_TALKBOX_01: Trigger GATE_TRIG_01 on EnterPlayer | - | GateText |
| JK01 | MAINTASK_TALKBOX: task MAINTASK_TASKBOX (after task ABILITY_TASKBOX, script ABILITY_END_SCRIPT, script MAINCHALLENGE_START_SCRIPT, script MINDY_TRANSITION_SCRIPT) | mainchallenge_description_text (description); mainchallenge_success_text (success) | mainchallenge_reminder_text (reminder) |
| JK01 | RING_PROMPT_TALKBOX: RingControl RING_CONTROL_01 on RingChallengeFailed; RingControl RING_CONTROL_01 on RingChallengeSuccess; TalkBox RING_TALKBOX on TalkBox_OnStop; Cond RING_CHALLENGE_COND on True | - | its current text; ChallengePadText |
| JK01 | RING_TALKBOX: task RING_TASKBOX (TalkBox RING_PROMPT_TALKBOX) | RingDescriptionText (description); RingDescriptionText (reminder): RingChallengeStart to RingControl RING_CONTROL_01; RingSuccessText (success); RingFailureText (failure) | - |
| JK01 | SECONDARY_TALKBOX: task SECONDARY_TASKBOX (after task MAINTASK_TASKBOX) | secondary_description_text (description); secondary_success_text (success) | secondary_reminder_text (reminder); secondary_end_text (end) |
| JK01 | TUTORIAL_TALKBOX: Timer TUTORIAL_STEELCRATE_TIMER on Expired; Timer TUTORIAL_THROWBUTTON_TIMER on Expired; Timer TUTORIAL_THROWFRUIT_TIMER on Expired; Timer TUTORIAL_MINIMERV_TIMER on Expired | - | TutorialMetalCrateText; TutorialThrowButtonText; TutorialThrowText; TutorialMiniMervText |
| JK01 | WRONGCHAR_TALKBOX: task WRONGCHAR_TASKBOX (talking to MINDY_NPC) | - | mindy_wrongchar_text (begin) |
| JK02 | BL03_TALKBOX: no starter in the data | - | its current text |
| JK02 | FB03_TALKBOX: Trigger FB03_FLOATINGBLOCK_TRIG on EnterPlayer | - | FloatingBlockChallengeText |
| JK02 | FLYTHROUGH_TALKBOX_01: no starter in the data | - | its current text |
| JK02 | GATE_TALKBOX_01: Trigger GATE_TRIG_01 on EnterPlayer | - | GateText |
| PT01 | ABILITY_TALKBOX (level start): task ABILITY_TASKBOX (script FLYTHROUGH_END_SCRIPT, talking to MINDY_NPC) | ability_description_text (description); ability_success_text (success) | ability_reminder_text (reminder) |
| PT01 | AMBUSH_WARP_TALKBOX_01: Trigger AMBUSH_WARP_TRIG_01 on EnterPlayer | - | AmbushText |
| PT01 | FLYTHROUGH_TALKBOX_01: no starter in the data | - | its current text |
| PT01 | GATE_TALKBOX_01: Trigger GATE_TRIG_01 on EnterPlayer | - | GateText |
| PT01 | MAINTASK_TALKBOX: task MAINTASK_TASKBOX (after task ABILITY_TASKBOX, script MAINCHALLENGE_START_SCRIPT, script MINDY_TRANSITION_SCRIPT) | mainchallenge_description_text (description); mainchallenge_success_text (success) | mainchallenge_reminder_text (reminder) |
| PT01 | MINDY_NPC_TALKBOX_01: no starter in the data | - | its current text |
| PT01 | SECONDARY_TALKBOX: task SECONDARY_TASKBOX (after task MAINTASK_TASKBOX) | secondary_description_text (description); secondary_success_text (success) | secondary_reminder_text (reminder); secondary_end_text (end) |
| PT01 | TUTORIAL_TALKBOX: Cond HIBEST_TEXT_COND_01 on True; Timer TUTORIAL_SONICWAVE_TIMER_01 on Expired; Timer TUTORIAL_SONICWAVEBUTTON_TIMER_ on Expired | - | pt01_hibesttimes_text; tutorial_sonicwave_text; tutorial_sonicwavebutton_text |
| PT02 | ABILITY_TALKBOX (level start): task ABILITY_TASKBOX (script ABILITY_FAIL_SCRIPT, script ABILITY_START_SCRIPT) | newability_description_text (description); newability_success_text (success) | newability_reminder_text (reminder) |
| PT02 | FLYTHROUGH_TALKBOX_01: no starter in the data | - | its current text |
| PT02 | LAPCOUNTER_TALKBOX: no starter in the data | - | its current text |
| PT02 | MINDY_1_MAINCHAL_TALKBOX: task MINDY_1_MAINCHAL_TASKBOX (Dispatcher MINDY_CONVER_DISP, after task ABILITY_TASKBOX, script MAINCHALLENGE_START_SCRIPT, talking to MINDY_NPC, talking to PATRICK_NPC, talking to SPONGEBOB_NPC, talking to SPONGEBOB_NPC0) | mainchallenge_description_text (description); mainchallenge_reminder_text (reminder): PattyWagonStartEngine to Player PLAYER_WIDGET | - |
| PT02 | MINDY_2_TIMERACE_TALKBOX: task MINDY_2_TIMERACE_TASKBOX (after task MINDY_1_MAINCHAL_TASKBOX, script MINDY_1_END_SCRIPT(NOT USED), script RACE_2_END_SCRIPT) | time_description_text (description); time_reminder_text (reminder): RaceTimerReset to RaceTimer TIMERACE_TIMER; time_success_text (success) | - |
| PT02 | MINDY_3_RINGRACE_TALKBOX: task MINDY_3_RINGRACE_TASKBOX (after task MINDY_2_TIMERACE_TASKBOX, script MINDY_2_END_SCRIPT, script RACE_3_END_SCRIPT) | ring_description_text (description); ring_reminder_text (reminder): RingChallengeStart to RingControl RING_CONTROL; ring_success_text (success) | - |
| PT02 | MINDY_4_MANTIME_TALKBOX: task MINDY_4_MANTIME_TASKBOX (after task MINDY_3_RINGRACE_TASKBOX, script MINDY_3_END_SCRIPT, script RACE_4_END_SCRIPT) | manlytime_description_text (description); manlytime_reminder_text (reminder): RaceTimerReset to RaceTimer MANTIME_TIMER; manlytime_success_text (success) | - |
| PT02 | MINDY_5_BESTTIME_TALKBOX: task MINDY_5_BESTTIME_TASKBOX (after task MINDY_4_MANTIME_TASKBOX, script MINDY_4_END_SCRIPT, script MINDY_5_END_SCRIPT, script RACE_5_END_SCRIPT) | beattime_description_text (description); beattime_reminder_text (reminder): RaceTimerReset to RaceTimer BESTTIME_TIMER; beattime_success_text (success) | - |
| PT03 | GATE_TALKBOX_01: Trigger GATE_TRIG_01 on EnterPlayer | - | GateText |
| PT03 | SPONGEBALL_WARP_TALKBOX_01: Trigger SPONGEBALL_WARP_TRIG_01 on EnterPlayer | - | SpongeBallText |
| SC02 | FLYTHROUGH_TALKBOX_01: no starter in the data | - | its current text |
| SC02 | MINDY_1_MAINCHAL_TALKBOX: task MINDY_1_MAINCHAL_TASKBOX (Dispatcher MINDY_CONVER_DISP, ScreenFade FLYTHOUGH_SCREEN_FADE, script RACE_1_END_SCRIPT, talking to MINDY_NPC, talking to PATRICK_NPC, talking to SPONGEBOB_NPC) | mainchallenge_description_text (description); mainchallenge_reminder_text (reminder): UnfreezePlayer to Player PLAYER_WIDGET; mainchallenge_success_text (success) | - |
| SC02 | MINDY_2_TIMERACE_TALKBOX: task MINDY_2_TIMERACE_TASKBOX (after task MINDY_1_MAINCHAL_TASKBOX, script RACE_2_END_SCRIPT_L, script RACE_2_END_SCRIPT_W) | time_description_text (description); time_reminder_text (reminder): ForceSceneReset to Dispatcher SC02_DISP; time_success_text (success) | - |
| SC02 | MINDY_3_RINGRACE_TALKBOX: task MINDY_3_RINGRACE_TASKBOX (after task MINDY_2_TIMERACE_TASKBOX, script MINDY_2_END_SCRIPT, script RACE_3_END_SCRIPT) | ring_description_text (description); ring_reminder_text (reminder): UnfreezePlayer to Player PLAYER_WIDGET; ring_success_text (success) | - |
| SC02 | MINDY_4_MANTIME_TALKBOX: task MINDY_4_MANTIME_TASKBOX (after task MINDY_3_RINGRACE_TASKBOX, script MINDY_3_END_SCRIPT, script RACE_4_END_SCRIPT_L, script RACE_4_END_SCRIPT_W) | manlytime_description_text (description); manlytime_reminder_text (reminder): ForceSceneReset to Dispatcher SC02_DISP; manlytime_success_text (success) | - |
| SC02 | MINDY_5_BESTTIME_TALKBOX: task MINDY_5_BESTTIME_TASKBOX (after task MINDY_4_MANTIME_TASKBOX, script MINDY_4_END_SCRIPT, script MINDY_5_END_SCRIPT, script RACE_5_END_SCRIPT_L, script RACE_5_END_SCRIPT_W) | beattime_description_text (description); beattime_reminder_text (reminder): ForceSceneReset to Dispatcher SC02_DISP; beattime_success_text (success) | - |
| TR01 | FLYTHROUGH_TALKBOX_01: no starter in the data | - | its current text |
| TR01 | MINDY_1_MAINCHAL_TALKBOX: task MINDY_1_MAINCHAL_TASKBOX (Dispatcher MINDY_CONVER_DISP, ScreenFade FLYTHOUGH_SCREEN_FADE, script RACE_1_END_SCRIPT, talking to MINDY_NPC, talking to PATRICK_NPC, talking to SPONGEBOB_NPC) | mainchallenge_description_text (description); mainchallenge_reminder_text (reminder): UnfreezePlayer to Player PLAYER_WIDGET; mainchallenge_success_text (success); mainFailureText (failure) | - |
| TR01 | MINDY_2_TIMERACE_TALKBOX: task MINDY_2_TIMERACE_TASKBOX (after task MINDY_1_MAINCHAL_TASKBOX, script RACE_2_END_SCRIPT_L, script RACE_2_END_SCRIPT_W) | time_description_text (description); time_reminder_text (reminder): ForceSceneReset to Dispatcher TR01_DISP; time_success_text (success) | - |
| TR01 | MINDY_3_RINGRACE_TALKBOX: task MINDY_3_RINGRACE_TASKBOX (after task MINDY_2_TIMERACE_TASKBOX, script MINDY_2_END_SCRIPT, script RACE_3_END_SCRIPT) | ring_description_text (description); ring_reminder_text (reminder): UnfreezePlayer to Player PLAYER_WIDGET; ring_success_text (success) | - |
| TR01 | MINDY_4_MANTIME_TALKBOX: task MINDY_4_MANTIME_TASKBOX (after task MINDY_3_RINGRACE_TASKBOX, script MINDY_3_END_SCRIPT, script RACE_4_END_SCRIPT_L, script RACE_4_END_SCRIPT_W) | manlytime_description_text (description); manlytime_reminder_text (reminder): ForceSceneReset to Dispatcher TR01_DISP; manlytime_success_text (success) | - |
| TR01 | MINDY_5_BESTTIME_TALKBOX: task MINDY_5_BESTTIME_TASKBOX (after task MINDY_4_MANTIME_TASKBOX, script MINDY_4_END_SCRIPT, script MINDY_5_END_SCRIPT, script RACE_5_END_SCRIPT_L, script RACE_5_END_SCRIPT_W) | beattime_description_text (description); beattime_reminder_text (reminder): ForceSceneReset to Dispatcher TR01_DISP; beattime_success_text (success) | - |
| TR02 | ABILITY_TALKBOX (level start): task ABILITY_TASKBOX (script ABILITY_START_SCRIPT, script FLYTHROUGH_END_SCRIPT, talking to MINDY_NPC, talking to PATRICK_NPC) | ability_description_text (description); ability_success_text (success) | ability_reminder_text (reminder) |
| TR02 | AM03_TALKBOX: Trigger AM03_COMBATARENA_TRIG on EnterPlayer | - | CombatArenaChallegeText |
| TR02 | FLYTHROUGH_TALKBOX_01: no starter in the data | - | its current text |
| TR02 | GATE_TALKBOX_01: Trigger GATE_TRIG_01 on EnterPlayer | - | GateText |
| TR02 | MAINCHALLENGE_TALKBOX: task MAINCHALLENGE_TASKBOX (after task ABILITY_TASKBOX, script MAINCHALLENGE_START_SCRIPT, script MINDY_TRANSITION_SCRIPT) | mainchallenge_description_text (description); mainchallenge_success_text (success) | mainchallenge_reminder_text (reminder) |
| TR02 | SECONDARY_TALKBOX: task SECONDARY_TASKBOX (after task MAINCHALLENGE_TASKBOX) | secondary_description_text (description); secondary_success_text (success) | secondary_reminder_text (reminder); secondary_success_text (end) |
| TR02 | TUTORIAL_TALKBOX: Timer TUTORIAL_SHRINKCRATE_TIMER on Expired; Timer TUTORIAL_POPPER_TIMER on Expired; Timer TUTORIAL_PADDLEWHEEL_TIMER on Expired; Timer TUTORIAL_VERTWALLJUMP_TIMER on Expired; Timer TUTORIAL_HORIZWALLJUMP_TIMER on Expired; Timer TUTORIAL_BOWL_TIMER on Expired; Timer TUTORIAL_MONSTER_BOWL_TIMER on Expired | - | TutorialShrinkCratesText; TutorialPopperText; TutorialPaddleText; TutorialVertWallJumpText; TutorialHorizWallJumpText; TutorialBowlText; GenericBowlText |
| TR02 | WRONGCHAR_TALKBOX: task WRONGCHAR_TASKBOX (talking to MINDY_NPC) | - | mindy_wrongchar_text (begin) |
| TR03 | FB02_TALKBOX: Trigger FB02_FLOATINGBLOCK_TRIG on EnterPlayer | - | FloatingBlockChallengeText |
| TR03 | GATE_TALKBOX_01: Trigger GATE_TRIG_01 on EnterPlayer | - | GateText |
| TR03 | TUTORIAL_TALKBOX: Timer TUTORIAL_FREEZYFRUIT_TIMER on Expired; Timer TUTORIAL_MONSTER_BOWL_TIMER on Expired | - | TutorialFreezeFruitText; GenericBowlText |
| TT01 | ABILITY_TALKBOX (level start): task ABILITY_TASKBOX (script FLYTHROUGH_END_SCRIPT, talking to MINDY_NPC) | ability_description_text (description); ability_success_text (success) | ability_reminder_text (reminder) |
| TT01 | AM02_TALKBOX: Trigger AM02_COMBATARENA_TRIG on EnterPlayer | - | CombatArenaChallegeText |
| TT01 | BL02_TALKBOX: Trigger BL02_SPONGEBALL_TRIG on EnterPlayer | - | SpongeBallChallengeText |
| TT01 | FLYTHROUGH_TALKBOX_01: no starter in the data | - | its current text |
| TT01 | MAINCHALLENGE_TALKBOX: task MAINCHALLENGE_TASKBOX (after task ABILITY_TASKBOX, script MINDY_TRANSITION_SCRIPT) | mainchallenge_description_text (description); mainchallenge_success_text (success) | mainchallenge_reminder_text (reminder) |
| TT01 | RING_PROMPT_TALKBOX: RingControl RING_CONTROL_01 on RingChallengeFailed; RingControl RING_CONTROL_01 on RingChallengeSuccess; TalkBox RING_TALKBOX on TalkBox_OnStop; Cond RING_CHALLENGE_COND on True | - | its current text; ChallengePadText |
| TT01 | RING_TALKBOX: task RING_TASKBOX (TalkBox RING_PROMPT_TALKBOX) | RingDescriptionText (description); RingDescriptionText (reminder): RingChallengeStart to RingControl RING_CONTROL_01; RingSuccessText (success); RingFailureText (failure) | - |
| TT01 | SECONDARY_TALKBOX: task SECONDARY_TASKBOX (after task MAINCHALLENGE_TASKBOX) | secondary_description_text (description); secondary_success_text (success) | secondary_reminder_text (reminder); secondary_success_text (end) |
| TT01 | TUTORIAL_TALKBOX: Timer TUTORIAL_BOOMCRATE_TIMER on Expired; Timer TUTORIAL_SPINNER_TIMER on Expired; Timer TUTORIAL_BELLYFLOP_TIMER on Expired; Timer TUTORIAL_DESTRUCTFLOOR_TIMER on Expired; Timer TUTORIAL_SWING_TIMER on Expired | - | TutorialExplodingCrateText; TutorialSpinnerText; TutorialBellyFlopText; TutorialDestructFloorText; TutorialSwingText |
| TT01 | WRONGCHAR_TALKBOX: task WRONGCHAR_TASKBOX (talking to MINDY_NPC) | - | mindy_wrongchar_text (begin) |
| TT02 | FLYTHROUGH_TALKBOX_01: no starter in the data | - | its current text |
| TT02 | LAPCOUNTER_TALKBOX: no starter in the data | - | its current text |
| TT02 | MINDY_1_MAINCHAL_TALKBOX (level start): task MINDY_1_MAINCHAL_TASKBOX (CameraFly FLYTHOUGH_WIDGET, Dispatcher MINDY_CONVER_DISP, script RACE_1_END_SCRIPT, talking to MINDY_NPC, talking to PATRICK_NPC, talking to SPONGEBOB_NPC) | mainchallenge_description_text (description); mainchallenge_reminder_text (reminder): PattyWagonStartEngine to Player PLAYER_WIDGET; mainchallenge_success_text (success) | - |
| TT02 | MINDY_2_TIMERACE_TALKBOX: task MINDY_2_TIMERACE_TASKBOX (after task MINDY_1_MAINCHAL_TASKBOX, script RACE_2_END_SCRIPT) | time_description_text (description); time_reminder_text (reminder): RaceTimerReset to RaceTimer TIMERACE_TIMER; time_success_text (success) | - |
| TT02 | MINDY_3_RINGRACE_TALKBOX: task MINDY_3_RINGRACE_TASKBOX (after task MINDY_2_TIMERACE_TASKBOX, script MINDY_2_END_SCRIPT, script RACE_3_END_SCRIPT) | ring_description_text (description); ring_reminder_text (reminder): RingChallengeStart to RingControl RING_CONTROL; ring_success_text (success) | - |
| TT02 | MINDY_4_MANTIME_TALKBOX: task MINDY_4_MANTIME_TASKBOX (after task MINDY_3_RINGRACE_TASKBOX, script MINDY_3_END_SCRIPT, script RACE_4_END_SCRIPT) | manlytime_description_text (description); manlytime_reminder_text (reminder): RaceTimerReset to RaceTimer MANTIME_TIMER; manlytime_success_text (success) | - |
| TT02 | MINDY_5_BESTTIME_TALKBOX: task MINDY_5_BESTTIME_TASKBOX (after task MINDY_4_MANTIME_TASKBOX, script MINDY_4_END_SCRIPT, script MINDY_5_END_SCRIPT, script RACE_5_END_SCRIPT) | beattime_description_text (description); beattime_reminder_text (reminder): RaceTimerReset to RaceTimer BESTTIME_TIMER; beattime_success_text (success) | - |

**Left as they are:**

- Task boxes stay each game's own (15.4's state table has none): after the host's Mindy
  description, the guest's own talk with Mindy still starts at the description, which does
  something, so it waits 1.5 s for the host's word and then runs at the guest's own pace with its
  own links (as any talk of the guest's own did before).
- A talk the guest's own game starts that does something runs its own links on the guest, as
  before 29 (a move it teaches is asked of the host, 13.3; a gate it opens stays open there
  until the host's state table changes it).
- A host's talk that starts while the guest is paused, in a cutscene or fly-through of its own, or
  still loading waits to be shown (or is told again when the guest comes into the level); one
  that ends meanwhile is never shown there.
- A host's text the guest's files lack (another region's or a mod's) is not shown.
- Found by `talk-depression`, not changed (the same on the build before 29): with the host 110
  units away by Mindy, the host's capture of BB03's six supply crates by the level's start
  (things 12 to 17) reads position 0, so its `world sent` log gives them at the origin while the
  guest draws them where they stand; the generic check "everything the guest drew is where the
  host had it" fails on them (19.96 units). The guest's picture looks right; whether the host's
  capture of a far crate should read its position is left for a co-op world job.

## 30. Review fixes for the talks the guest sees (2026-12-08)

Written as 21.7 on `v099-c3-talks` and numbered after 29 here.

A review of 29 found seven ways the host's talk shown on the guest could go wrong; each is fixed
in its own commit, and four new `coop_test.py` variants show the ones a test can stage (each fails
on the build before the fixes).

- **Co-op stopping during a shown talk.** `iCoopStop` drops co-op's running flag at once, and the
  next frame's reset ends the shown copy (`EndShown`, "co-op stopped"). Its stop fired OnStop, and
  OnYes or OnNo when a yes-or-no was open, but the filter (`iCoopTalkShownEvent`) had already
  stopped filtering once co-op was not running, so links 29 keeps on the host (a challenge's
  start, the next talk) ran in the guest's own game. The filter, the control hold and the teleport
  guard now go by the shown copy alone (`sShownTalk`, only ever set on a guest), `EndShown` clears
  it only after the copy's stop and `CloseOpened`, and `iCoopTalkHold` keeps the copy waiting while
  co-op is not running or not connected, until the reset ends it.
- **A stop that never reaches the guest.** Two new ways lost it on the host: another box's
  `start_talk` drops the synced talk without `stop()` (`activate`), and the host forgot it had told
  the guest whenever the guest's state was 3 s old. The host now keeps a mark that the start went
  out in this session (`sStartSent`): the steps and the stop then always go (the queue is
  reliable), only telling it again waits for the guest's presence, and a start that takes the
  synced talk's place sends its stop first ("another talk took its place"). PS_TALK follows the
  same mark. On the guest, once the host's fresh state in this level has said for 1.5 s that it
  runs no talk the guest sees, the host's talk counts as over here ("is over there"), also when no
  copy runs: before, it stayed open, so `iCoopFlowTalkBusy` held for up to 120 s (no plain play, no
  placing beside the host, the level's character switch late, in the middle of play), and a later
  talk of the guest's own on that box with that text was taken for the host's.
- **The guest's level reset during a shown talk.** `zSceneReset` drops the running talk past
  `stop()` (`ztalkbox::reset_all`). The copy is now shown again (the usual 0.5 s wait and plain
  play) while the host's talk still runs, and catches up to the host's steps. In connected, synced
  co-op the guest's own defeat does not reset its level (it comes back beside the host, 6.4), so
  this is its own ForceSceneReset or a lost chance with no host to come back beside.
- **A new host talk on the box the guest follows.** A `TALK_START` is taken as a re-tell only when
  the last one on that box did not stop and has the same text; else the copy here ends and the new
  talk starts as any start does. (A STOP and the next START on one box can come in one batch.)
- **What the shown copy opened.** `CloseOpened` now sends a JSP's increment with its param widget
  (without it `zEnvEventCB` changes nothing, so geometry the copy hid stayed hidden), and a close
  matches an Env's record by its widget. The records a copy leaves when it goes without its stop
  are closed before it is shown again (`StartShown`) or when a start of the guest's own ends it
  (`iCoopTalkStarting`), so a JSP's count is never left one too low.
- **The host's text.** The guest shows a host's talk only when its `TALK_START` text is one of its
  loaded TEXT assets (`IsTextAsset`); `xTextFindString` takes an asset of any type. The wire is
  unchanged (protocol 20).

**Tests** (`coop_test.py`, TT01's ring talk as `talk-far`, the host 120 units away):

- `--variant talk-leave`: the guest's Co-op tab Stop during the shown talk; its stop still holds
  back RING_TALKBOX's OnStop (RING_PROMPT_TALKBOX's start).
- `--variant talk-replace`: the host's combat arena pad prompt (chat) takes the ring talk's place;
  the host sends the stop, and the guest's copy ends with it (the same steps, within a second).
- `--variant talk-lost`: the host's stops are dropped (`TSSM_TEST_COOP_TALK_DROPSTOP=2`: the
  level's opening talk's and the ring talk's); the guest's copy ends without it (with the host's
  last step), the host's talk counts as over through its state, and the guest's own start of the
  same task's talk later is its own.
- `--variant talk-reset`: the guest's level reset (`TSSM_TEST_RESET`) during the shown talk; it is
  shown again and ends with the host's.

These run only their own rows (the session ends on purpose in `talk-leave`, the guest's level
resets in `talk-reset`); the shared world's rows are the other variants'. Not staged by a test: the
re-tell rule (no level restarts a synced talk on one box that fast, and the hooks cannot make it),
the widget and the leftover records (a shown talk whose JSP link is left for `CloseOpened`), and a
modified host's text.

## 31. The 0.9.9 release format: protocol version 20

Protocol 20 is the format 0.9.9 is released with. `v099-int` holds the seven co-op pieces of the
owner's test list: the SpongeBowl balls (22, with `v099-combo`'s 26), the host's second after a
guest's token (the end of 21.5), the leaning car (23), the slide through crates (24), the tower and
the opening talk (27), the on-screen keyboard (28) and the talks the guest sees (29, 30). The talks
were built from protocol 16 and called their format 17, which `v099-combo` (26) and then 19 (25)
already name; the number is how two games refuse a partner whose messages differ (4.4), so the
merged format takes the next free one. 27 and 28 changed nothing on the wire.

What 20 adds over 19, both from 29: `PLAYER_STATE`'s flags bit 6 is `PS_TALK`, the host's talk
that the guest sees runs (from the host only: the guest's encoder never writes it and the parser
refuses it from the guest; never with bit 5, the title); and `EV_TALK`'s `TALK_START` carries its
text's asset ID in `bits` (0: the box's own text; `level` still 0). No message or event was added
and no size changed: `PLAYER_STATE` stays 53 bytes and `EV_TALK` 17. `kSnapBodyMax` stays 1,084:
with the snapshot's 3-byte header, a `PLAYER_STATE` with its header (56), a `PING` and a `PONG`
(7 each), a `STALL` (5) and a `REL_ACK` (5) it is 1,167 bytes, `kMaxPayload` exactly
(1,200 - 17 - 16).

Messages (type, who sends it):

| Type | Message | From |
|---|---|---|
| 1 | `INPUT` | reserved: refused |
| 2 | `PLAYER_STATE` (53 bytes) | both (`PS_TALK` the host only) |
| 3 | `SNAPSHOT` | host |
| 4 | `EVENT` | both |
| 5 | `REL_ACK` | both |
| 6 | `SNAP_ACK` | guest |
| 7, 8 | `PING`, `PONG` | both |
| 9 | `DISCONNECT` | both |
| 10 | `STALL` | both |
| 11 | `PICKUPS` | host |
| 12 | `PROGRESS` | host |
| 13 | `COUNTERS` | host |
| 14 | `LEVEL_BLOCK` | host |
| 15 | `LEVEL_STATE` | host |
| 16 | `SAVE_PART` | host |
| 17 | `GHOST` | both |
| 18 | `BOWLS` | both |

Events (type, bytes with the type and scene, who sends it):

| Type | Event | Bytes | From |
|---|---|---|---|
| 1 | `EV_HIT` | 31 | guest |
| 2 | `EV_DAMAGE` | 22 | host |
| 3 | `EV_PICKUP` | 12 | guest |
| 4 | `EV_GRANT` | 12 | host |
| 5, 6, 7 | `EV_LEVEL`, `EV_READY`, `EV_GO` | 5 | host, guest, host |
| 8 | `EV_SHOW` | 13 | host |
| 9 | `EV_LOOK` | 8 | either |
| 10, 11 | `EV_UPGRADE`, `EV_UPGRADE_ACK` | 7, 8 | guest, host |
| 12, 13 | `EV_LEVEL_STATE_REQ`, `EV_LEVEL_STATE_ACK` | 7, 8 | guest |
| 14, 15 | `EV_PRESS`, `EV_PRESS_ACK` | 27, 12 | guest, host |
| 16, 17 | `EV_JOIN_REQ`, `EV_JOIN_ACK` | 7, 8 | guest |
| 18 | `EV_EXTRAS` | 11 and the cheats record | host |
| 19 | `EV_THING_HIT` | 25 | guest |
| 20 | `EV_TALK` | 17 (a start's `bits`: its text, protocol 20) | host (guest: only `TALK_ASK`, protocol 21: 35) |
| 21 | `EV_MOVIE` | 8 | host |
| 22 | `EV_HIT_ANSWER` | 12 | host |

`tssm_nettest` [2e]'s known answers are at protocol 20 (the ID of an unknown build
`a7b6130da4377aa88bfdde78eff6237e`, a fingerprint's version code `d69f9509`). A protocol 19 build
and this one refuse each other at the handshake, and the co-op version code is new, so the PC, the
phone and the Switch are built from this tree together.

## 32. The level's character switch counts play only (no wire change)

The review of 2026-12-08 (the combined tree's open items). A guest on auto takes the other
character than the host's at the start of each level (7.4); the switch waits for the host's
look from that level and for a talk (21.3), and was given up, with no log line, 30 s after the
level started. `v099-c3-talks` (29) let it be made in the 5 s after a talk, but only talk time was
kept: a fly-through or cutscene after the talk, a pause, the level holding the player's control or
a movie (`iCoopLookFrame` does not run while one plays) longer than those 5 s still lost it, and
the guest stayed the host's character for the whole level.

- **The 30 s count play only** (`iCoopLook.cpp`, `LevelHeld`). Each frame the switch's wait is
  held, not counted, while a talk runs here (the guest's own or the host's shown,
  `iCoopFlowTalkBusy`), a cutscene or fly-through runs here or (`PS_CUTSCENE`) on the host in this
  level, the game is paused or out of play, the level holds this player's control, or the frame
  took over 250 ms (a movie or a stall). The switch is made as before once none of them is on, so
  a switch never comes in the middle of play, and is always made after a talk, however long.
  4fdeb9db's 5 s (`kAfterTalk`) is gone.
- **Not in the frame after a stall.** In the first frame after the guest's game stopped for over
  3 s, the host's state is too old for `iCoopFlowTalkBusy` to count the host's talk, and the switch
  was made there, in the middle of the talk. The switch is now made only in a frame nothing holds.
- **Log lines.** "the level's character switch made N s into the level, after M s of play (last
  held by ...)" after the switch, and "was not made: no chance in its 30 s of play (why; N s in the
  level)" when it is given up.

Test: `coop_test.py --variant talk-switch` (DE01): the guest's game stops for 2 s
(`TSSM_TEST_STALL`, a hitch) just before the opening fly-through ends, so the host's talk with
Mindy is already running there when the guest could first switch (until then the host's
fly-through holds it); the host ends the talk late (its B at frame 2150, the talk past the old
30 s); then the guest pauses for 12 s. The guest must switch to Patrick once the pause ends, more
than 30 s into the level and within 30 s of play, and never give up. On the tree before this
change the guest never switched.

## 33. The guest's own level scripts no longer move the host's things (no wire change)

`coop_test.py --scene BB01 --variant follow` failed one row on every build since `v099-coop2`,
mostly with the same numbers: "thing 0 (014afea4) is 9.547 from where it was posed". Thing 0 is
BB01's `STATUE_01_MECH_01`, a mechanism platform. The level's opening `FLYTHOUGH_SCRIPT` runs it
at 5 s (it slides down 9.547) and sends it `Reset` at 15 s (back up, to its place in the level
file). Both games run the level's scripts (7.9), each on its own clock. The guest's statue is the
host's, posed from the host's snapshots, whose place is drawn about 100 ms late; the guest's own
`Reset` came in that gap, and `zPlatform_Reset` puts the platform back at its start at once: for
one frame the guest drew it 9.5 units up, then the host's place again, then the host's own reset.
The same happens at BB01's start with `WRECKINGBALL_SCRIPT_01`, which resets the wrecking ball's
collision platform (`WRECKINGBALL_PLAT_02C`) on every swing: those were the 7 to 14 lines per run
that the check left out in BB01 ("its scripted platforms, not counted"), and which BB01 follow
showed in some runs instead of the statue. A player could see it: a one-frame jump. The statue's
comes as the fly-through ends, about 600 units from the players, so hardly ever on screen; the
wrecking balls are at the level's start and swing all level, and for that frame their collision
was at the reset place too.

- **The host decides.** Every event the guest's game sends passes `iCoopGuestThingHit`
  (`zEntEvent`'s co-op hook, since protocol 15); it now also notes an event to a thing the host's
  game runs (`iCoopWorldGuestEventTo`). Before the frame is drawn, `KeepPoses` (`iCoopWorld.cpp`)
  puts each such thing that the event moved back at the place and turn the host's pose gave it
  (its model and frame matrices, then its collision and bound, as `Pose` does), and logs "pose
  kept: thing N (ID) was moved D by this game's own event E from SENDER". The guest's own copy
  still takes the event (its motion's state is reset as on the host); only its place is the
  host's. No decomp file changed.
- **What stays.** The guest's own player is updated after the level's scripts and before co-op's
  frame, so in that one frame it still meets the thing where the event put it (as before). Only a
  hook in `zEntEvent` right after the event could keep that too; the decomp file is left as it is.
- **The check means something in BB01 again.** `coop_test.py` no longer leaves BB01's pose-check
  lines out (the `levels` journey and the BB01 fights `drive`, `given`, `car-wreck`,
  `car-health`): any move of a posed thing that is not put back fails there as everywhere; the
  row's detail counts the moves put back.

Tests: `--scene BB01 --variant follow` on the tree before this change failed the row (thing 364,
the wrecking ball's collision, 0.051 from its pose, in one run; thing 364 and the statue's 9.547 in
another), and `--variant drive` now fails there too (thing 364, 7.737). With the change: BB01 follow
31 of 31 twice (29 moves put back in each, the statue's 9.547 among them; the wrecking balls' own
turns too, which the check, by place only, did not see), `drive` 29 of 29, `given` 26 of 26,
`car-wreck` 28 of 28, `car-health` 27 of 27 and `levels` 47 of 47.

## 34. Review fixes for the combined tree (2026-12-08, no wire change)

The review of the combined 0.9.9 tree (v099-int) found these in co-op; each has its test. No
message changed: protocol version 20 stood on its own (35, merged after it, makes it 21). The new `coop_test.py` variants are `talk-retell`,
`talk-host-stall`, `talk-defeat` and `movie-cut`; each failed on the tree before its fix.

- **A step jump of a whole ring of talk answers.** The guest keeps the host's answers to a talk's
  steps in a ring of 64 by step number (`iCoopTalkAnswers.h`). Steps the host folded into a later
  one (21.3, `PushTalk`) are cleared, but a jump of 64 or more left one slot, the old step's own,
  with its answer, which a later step then read. A jump that wide clears the whole ring now.
  Only possible with 65 or more waits in one talk while the queue to the guest is stuck; never
  seen in play. `tssm_nettest` [2h3b], 7 checks (3 failed with the old bound).
- **A re-told talk keeps the host's answers.** The host tells its talk again when the guest comes
  back into the level (after a stall of 3 s or more, a join or a reconnect: `HostTalkFrame`). The
  guest's `TALK_START` cleared the host's steps and answers before it saw that the talk was the
  one it already followed, so a yes that came just before the re-tell, not yet taken by the copy,
  was lost and the copy ran no. A re-tell of the followed talk now keeps them (only a new talk
  starts over). And the host keeps the steps of its talk that carried an answer and sends them
  with every telling (`TellSynced`), so a guest that starts its copy over (it joined, or came
  back) gets them too. Test: `coop_test.py --variant talk-retell` (TT01's ring talk; the host
  tells it again at once after its yes, `TSSM_TEST_COOP_TALK_RETELL`): on the tree before the
  fix 11 of 12, the guest's copy took no yes. With the host's half alone (the guest still
  starting over) 13 of 13: the answered step sent again gave the copy its yes; with both, 13 of 13.
- **A host's stall does not end the talk shown on the guest.** The guest ended the host's talk
  shown here ("the host is gone") once the host's state was 3 s old, also when the host's game
  had only stalled (a hitch: its I/O thread kept saying so); the host, still hearing the guest,
  never told the talk again, so the guest stood in plain play while `iCoopFlowTalkBusy` held its
  placement and character switch until the host's stop. The guest's talk frame now counts the
  host as present while it is stalled with its last state in this level (`PartnerPresent`:
  `iCoopPartnerStalled`, as the shared world does through stalls, 5.11); a host that is really
  gone still ends it. `PartnerHereNow` stays the test for the guest coming in. Test:
  `coop_test.py --variant talk-host-stall` (the host stops 4 s during its talk): on the tree
  before the fix 8 of 11, the copy ended as gone and was not shown again.
- **The guest's own movie ends for the host's at any point in it.** A movie of the guest's own
  ends when the host's talk that does something, or another movie of the host's, starts (29,
  `iCoopMovieCut`). But the host sends those only while it counts the guest as in the level
  (`HostTells`), and a guest playing a movie sends no state, only its stall reports: after 3 s the
  host sent nothing and the movie played to its end. `HostTells` now also counts a guest that is
  stalled with its last state in this level (`PartnerPresent`). Its "came in" when the movie ends
  still tells a talk again, which the re-tell fix above makes harmless. Test: `coop_test.py
  --variant movie-cut` (DE01: the guest's own movie 50, 25 s, sent by the test to the level's
  dispatcher as its scripts send it, `TSSM_TEST_EVENT`'s `movieN`; about 8 s into it, the
  host's movie 20): on the tree before the fix, the host never sent its movie and the guest's
  played on.
- **A guest's defeat does not cut into the host's talk shown on it.** While a talk holds the
  player's control the game takes no damage (`ControlOffTimer` stays at 1), so the defeat that
  matters comes a moment before the show: the host's talk was shown during the guest's defeat,
  and its respawn (`GuestRespawnNow`) then set `ControlOff` to 0, which dropped the talk box's
  hold, and reset the player and camera mid-talk; the guest walked free with the talk open. The
  host's talk now waits to be shown until the guest is back (health above 0, no respawn
  pending), and a respawn while a talk box is open keeps that box's hold
  (`CONTROL_OWNER_TALK_BOX`). The player's own reset stays: it ends the defeat's animation and
  state. Test: `coop_test.py --variant talk-defeat` (TT01's ring talk; the guest is defeated as
  the host's start of it arrives, `TSSM_TEST_COOP_DEFEAT_ON_TALK`): on the tree before the fix 10
  of 12, the talk was shown while the guest was down, and after its respawn it walked 25 units
  with the talk open.
- **No pose gap when both games come out of one movie.** Found by `movie-cut` once the host's
  movie reached the guest: the guest's own movie was cut 7.7 s in and the host's movie 20 then
  played on both, so the guest applied no snapshot for 10.7 s. The host's movie ended first; its
  first state cleared its stall report before its first snapshot reached the guest, whose last
  snapshot was then older than `kSyncStale` (3 s): the host's things went back to the guest's
  own AI for 3 frames ("posing the host's things off at frame 1288, on at 1291"). The same race
  waits at the end of any host's movie longer than 3 s that the host ends first. For 250 ms after
  this game's own stall (`iCoopWorldLocalStall`) the host's things now stay posed while the host
  is here (`hostHere`: a fresh state); a host that is gone still ends the sync. Test: `movie-cut`
  28 of 28 twice; `stall-guest` 30 of 30 and `movie` 30 of 30 with it.

## 35. Reminder talks are shared too (protocol version 21)

**The owner's two decisions (2026-12-08).** Claude asked two questions about the talks of 29.

- (a) Mindy's reminder talks were not shared: under 29's rule only a talk that does something
  goes to the other player, and her talk when she is spoken to again only repeats the task. The
  owner: "Share reminder talks." Now they are shared, whoever starts them: both players see the
  same boxes, text and voice lines in step, as with a shared task talk.
- (b) A race's reminder talk (Mindy's talk again before a race) starts the race again, so it
  already does something: it goes to the guest wherever the guest is and holds the guest in it.
  The owner: "Yes let it restart the race for both." The guest is still held in the host's talk
  wherever it is, as before. New: the race now starts again in both games. When the guest's game
  runs that race too (its copy of the race's task is at its reminder: it heard the race's opening
  talk itself), its game talks to Mindy itself, at the host's pace, so the talk's own links run
  there and its race starts again with the host's (below, "What (b) does").

**The rule** (`TalkSharing` in `iCoopFlow.cpp`; `tools/coop_talks.py` has a copy):

- A talk that does something (29's `TalkDoesSomething`) is shared, as before.
- New: a task's talk at its **reminder** or **end** stage is shared too. These are the talks you
  get when you speak to Mindy again (before and after her task is done), and the ring challenge's
  talk after the challenge is done. They only repeat the task.
- A task's **begin** stage is not shared. In the game's data it is only Mindy's line for the
  wrong character, which is about the player who walked up to her.
- One text can be two stages of one task: DE01's `mainchallenge_success_text` is its main task's
  success text and its end text, and TR02's and TT01's `secondary_success_text` likewise. The game
  that starts the talk knows its task's stage. The host, when it checks a guest's ask, takes the
  text if any of its stages is the reminder or the end. The guest, when it decides whether a talk
  of the host's only repeats (below), looks at its own copy of that task (both games share one
  progress): at the reminder or end, the talk only repeats; else it is taken as one that does
  something (29).
- Anything else only chats and stays the game's own, as before.

**Which talks are new** (the same for the Xbox and GameCube files, 25 texts in 7 levels; the
race and ring reminders were shared already, because they do something):

| Level | Talk box | Texts now shared |
| --- | --- | --- |
| BB03 | ABILITY_TALKBOX (Mindy) | ability_reminder_text, ability_end_text |
| BB03 | RING_TALKBOX (ring challenge pad) | RingEndText |
| DE01 | ABILITY_TALKBOX, MAINTASK_TALKBOX, SECONDARY_TALKBOX (Mindy) | ability_reminder_text; mainchallenge_reminder_text, mainchallenge_success_text (end); secondary_reminder_text, secondary_end_text |
| JK01 | ABILITY_TALKBOX, MAINTASK_TALKBOX, SECONDARY_TALKBOX | ability_reminder_text; mainchallenge_reminder_text; secondary_reminder_text, secondary_end_text |
| PT01 | ABILITY_TALKBOX, MAINTASK_TALKBOX, SECONDARY_TALKBOX | ability_reminder_text; mainchallenge_reminder_text; secondary_reminder_text, secondary_end_text |
| PT02 | ABILITY_TALKBOX | newability_reminder_text |
| TR02 | ABILITY_TALKBOX, MAINCHALLENGE_TALKBOX, SECONDARY_TALKBOX | ability_reminder_text; mainchallenge_reminder_text; secondary_reminder_text, secondary_success_text (end) |
| TT01 | ABILITY_TALKBOX, MAINCHALLENGE_TALKBOX, SECONDARY_TALKBOX | ability_reminder_text; mainchallenge_reminder_text; secondary_reminder_text, secondary_success_text (end) |

29's list (`coop_talks.py --summary`) now shows these in its "the guest sees it" column.

**The host's reminder talk** goes to the guest as a talk that does something (29): the guest
shows it with the host's text, held in place, and its copy ends with the host's. One thing is
different: it does not cut into what the guest is doing. While the guest is in a talk of its own
(a sign, another NPC, its own task talk), not on foot (the car, a slide, the ball, a bungee, a
cruise bubble, out of bounds), defeated, or something holds its control (a knock-back, a bowl, a
countdown, a script), the host's reminder waits; it is shown, in step with the host's pages so
far, as soon as the guest is free, and not at all if it ends first (logged on the guest: "only
repeats its task; it waits to be shown here"). A talk of the host's that does something still
wins over the guest's own talk, as in 29.

**A story movie of the guest's own** (the review of 2026-12-08, after the merge). 34 lets the
host's talk reach a guest that is in a movie of its own, and a talk of the host's ends that
movie (29, `iCoopMovieCut`). But a reminder must not cut into what the guest does, and before
this fix every host talk start counted: a host's reminder, started at any point in the guest's
movie, ended it and showed Mindy's reminder instead. Now the guest's game checks each host talk
start that comes during its movie as `GuestTalkEvent` would (`HostTalkOnlyRepeats`, with its own
copy of the task): one that only repeats a task is passed over (logged on the guest: "only
repeats its task: this player's own movie N plays on"), and the movie plays to its end; the talk
then waits as above, and is shown after the movie if the host still runs it. A host's talk that
does something, or another movie of the host's, still ends it. The I/O thread keeps the host's
16 newest talk starts for this (`iCoopHostTalkStart`); a start older than those counts as one
that does something. The guest also logs the end of a movie of its own ("this player's own movie
N is over"). Test: `coop_test.py --variant movie-reminder` (DE01, as `movie-cut`: the guest's
own movie 50 with its main task at the end; about 8 s into it the host's end talk with Mindy,
which the host pages after the movie): on the tree before the fix 25 of 29, the guest's movie
ended for the talk 7.4 s in ("the host's talk wins"); after it, all rows pass.

**The guest's reminder talk.** Before, a guest's own talk never reached the host. Now the guest's
game, when it starts a reminder talk of its own, sends the host a word (`TALK_ASK`, below) and
holds its talk for up to 1.5 s, as it already did for a talk that does something. If the host is
free, its game starts a copy of the same talk box with the guest's text and leads it: the host's
button presses page it, and its start, steps and stop go to the guest as for any talk of the
host's. The guest's own copy follows that pace (its own presses do nothing), so both show the
same boxes, text and voice in step. The host's copy is held like the guest's shown copy of 29:
it only sends the talk's look and sound (camera, sounds, Mindy's talk moves), takes the host's
control, does not move the host (`{teleport}` does nothing on it), and what it opened is closed
when it ends. The guest's own copy runs its own links in the guest's game, as before.

**What the earlier rule guarded against, and how it stays sound:**

- The other player frozen far away: this is what the owner chose. A talk that holds a player
  takes its control, and the game's own enemies stand back from a player whose control is off
  (`zNMECommon.cpp`'s `SomethingWonderfulUpdate`), as in single player.
- A talk started while the other is busy. The host's reminder waits on the guest during a
  pause, a cutscene, a fly-through or a level change (29, unchanged), and also while the guest is
  in a talk of its own, not on foot, defeated or held (above); it never closes the guest's own
  talk. The guest's ask is led only when the host is free: no talk of its own, in play, no
  cutscene or fly-through, not defeated, on foot (not in the car, on a slide, as the ball, in a
  bungee, a cruise bubble or out of bounds; the ball counts with the SpongeBall swap cheat on too)
  and nothing else holding its control. Else, within 0.5 s of the ask coming, the ask lapses
  (logged on the host) and the guest's talk is its own, as before.
- A lead that comes too late. The guest holds its own talk for 1.5 s from its start; the ask's
  way to the host, the host's 0.5 s and the start's way back fit in that on any usable
  connection. If the host's start still comes after the guest's copy went its own way, the guest
  neither follows it (its copy would be pages ahead of the host's) nor shows it again after its
  own copy ended (within 3 s); it logs "came ... after it was asked". The host then pages its copy
  alone, as a talk of its own.
- A guest's ask the host does not take: it is checked against the host's own level (the level,
  the talk table's hash, the talk box), the text must be one of the reminder or end texts of a
  task of that box (also when the same text is another stage too), and the talk must do nothing.
  At most 4 asks a second are read.
- A guest's own talk that does something (its first talk with Mindy, a race's reminder) is not
  asked: it stays the guest's own, as in 29. Only reminder talks are led by the host.
- Co-op stopping, the session going or a level change during the host's copy end it (its stop
  still sends only its look). A talk of the host's own that starts ends it too.

**On the wire (protocol 21).** `EV_TALK` gets a fourth kind, `TALK_ASK` (4), the only `EV_TALK`
the guest may send and one the host never sends: `id` the talk box's place in the talk table,
`table` its hash, `bits` the text's asset ID (never 0), `level` 0. No size changed (`EV_TALK` is
still 17 bytes). The parser and encoder refuse a `TALK_ASK` from the host and any other kind
from the guest; `tests/netfuzzcore.cpp`'s `validate_payload` checks the same, and its talk seed
has a guest's ask. `kProtoVersion` is 21; 20 was never released. 21 is the 0.9.9 release format
now (31's tables, with `EV_TALK` from the guest for `TALK_ASK`). `tssm_nettest` [2e]'s known
answers at 21: the ID of an unknown build `11783767905c58d0b8821de539e1cf86`, the test salt's
`bdf272a52c8565e30b3382b4b96cf754`, a fingerprint's version code `bdb71f1d`.

**After the merge into the combined tree (2026-12-08).** This section was 34 on its own branch; it
is 35 here, after the combined tree's own review fixes (34, which changed no message). The merged
tree is protocol 21. The known answers above were worked out again for it the same way as before,
SHA-256 of "tssm-coop build/2 <id> proto 21[ test-salt]" (the same sum gives 20's known answers of
31 back, which checks the method): they are the ones above, unchanged. `tools/coop_id.cmake` gives
the merged tree the co-op version code `4a1c73df` (protocol 21). A protocol 20 build (any earlier
0.9.9 test build) and this one refuse each other at the handshake, so every system is rebuilt
from this tree together.

No decomp file changed (only `iCoopFlow.cpp`, `iCoopPuppet.cpp`, `iCoopInternal.h`,
`iNetProto.*` and the tests), so the GameCube program is untouched.

**What (b) does (seen in `talk-race`).** In BB01 the host talks to Mindy again; her main
challenge's reminder runs a script that starts the Patty Wagon's engine (the race's start). On the
host the race starts again: its control is held for the countdown, about 4 s, then it drives.

On the guest, before the review fix, the talk was only shown: its race-start links (the two
scripts that start the race and a fade) were held back, and the guest's own race, which its game
had started with the level's opening talk (a countdown at frames 1020 to 1270 in one run on
dce3316f), was not started again. The guest drove on from where it was.

Now (`OwnTaskRestarts` and `StartShown` in `iCoopFlow.cpp`): when the host's talk is a task's
reminder that does something, and the guest's own copy of that task is at its reminder too (the
guest's game runs that race itself), the guest's game starts its own task talk, as if its player
had spoken to Mindy. The host's word makes it follow the host's pace ("started here too"), so both
show the same pages in step, and its own links run: the guest's
race starts again too, with its own countdown. The guest is held in the talk as before, wherever
it is, and its player is not moved by the talk unless the talk's own text moves it (BB01's does
not). A guest whose copy of the task is not at its reminder (its game showed the host's opening
instead of running its own, or it has not reached that race) still gets the shown copy, as in 29,
and drives on with the host's race. It applies only while the guest races (drives the Patty Wagon
or slides: `iCoopLocalRaces`). In the game's data that is Mindy's race reminders that do something
in BB01, GG02, PT02 and TT02 (the Patty Wagon: the engine's start, a race timer's reset, a ring
race's start, a platform shown) and in DE02, SC02 and TR01 (the slides: the player let go, or the
level reset, which is how those levels start a race again). Only BB01 is tested in the game
(`talk-race`); the others take the same path. The ring challenges on foot (BB03, JK01, TT01) keep
the shown copy of 29: the guest is not started on a ring course of its own. A guest's own race
reminder is still its own (29): it restarts the guest's race only.

**Tests** (2026-12-08, x64 Release, two copies on one PC; the first pass's logs in
`D:/TSSM/work/i3talks/runs2` and `runs3`, after the review fixes in `runs6`, `runs7`, `runs10b` and
`runs12`). "Before" is dce3316f, or for `talk-end` the branch with its test hook and without the
review fixes:

| Variant | What it shows | Before | After |
| --- | --- | --- | --- |
| `talk-reminder` (new) | BB03: Mindy's reminder talk started by the host, then by the guest: the same text on both, in step (the same 6 steps, within 40 ms), the other held in place, the box closed, control back and the follow camera alone on both, both walk after; the host leads the guest's within 25 ms of its ask | 7 of 23 (fails) | 23 of 23; also with a 32-bit guest (first pass) |
| `talk-end` (new, review) | DE01: the guest's end talk, whose text is also the task's success text, is led by the host (5 steps, together within 100 ms); then the host's end talk waits on the guest while a script holds its control and its own tutorial hint runs, closes nothing of the guest's, and is shown in step once the guest is free | 13 of 22 (fails: the ask refused, the guest's hint closed, the talk shown while its control was held) | 22 of 22; also with a 32-bit guest |
| `talk-race` (new; review: the owner's (b)) | BB01: the host's race reminder; the guest's game, whose race task is at its reminder, runs the talk as its own in the host's pace (no link held back), frozen in it, ended together; then the race counts down again on both (host 1460-1700, guest 1400-1650 in one run, as long as the first start's), control back and both drive | 10 of 17 (fails: the guest's race is not started again) | 17 of 17; also with a 32-bit guest |
| `talk`, `talk-far`, `talk-leave`, `talk-replace`, `talk-lost`, `talk-reset`, `talk-switch` | 29, 30, 32 | - | 31/31, 33/33, 9/9, 11/11, 11/11, 10/10, 28/28 |
| `talk-depression` | 29 | 29 of 30 (known) | 29 of 30: the same known row (BB03's crates read at 0,0,0 while the host is far, about 20 units) |
| DE01 `normal` | the shared world | - | 27 of 27 |

`tssm_nettest` 1486 of 1486 on x64 and x86 (1480 before: five checks for the ask, one that every
fuzz seed is encoded); ctest 32 of 32 on x64 and x86; the co-op-off x64 build compiles.

## 36. The enemy clouds setting (0.9.10, no wire change)

0.9.10 makes the cloud fix (`docs/PACING.md`, issue 2) a setting, **Enemy clouds** in Settings >
Display (`[gameplay] enemy_clouds`: `original`, `same_size`, `gamecube`). It changes only how each
game moves its own clouds and how often its own Foggers breathe. In co-op it is each game's own and
is not sent: the host's game runs the enemies, so the host's choice decides every hit, and a
guest's choice only shapes its harmless copy of the host's breath (`zNMEFogger_PcBreathShown`).
`original` is 0.9.9's own clouds. So 0.9.10 keeps protocol 21 and the published 0.9.9 co-op
version 3550c372: `tools/coop_id.cmake` takes this tree's fingerprint (a3b695d2 on Windows,
a7f98fdb on Android and the Switch, whose covered code is the same) as 0.9.9's.

**Tests** (2026-12-12, Windows x64 Release, two copies on one PC, BB02 `normal`, logs in
`D:/TSSM/work/v099hot/cloudsetting/logs`): this build as host with the published 0.9.9 as guest,
25 of 25; the published 0.9.9 as host with this build as guest, 25 of 25.
