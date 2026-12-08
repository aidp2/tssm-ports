#!/usr/bin/env python3
"""Scripted runs of the Enhancements tab's "Gameplay changes" (src/SB/Core/pc/iGameplay.h).

    python tools/gameplay_runs.py --exe build-pc/tssm.exe --assets DIR --out DIR [--runs LIST]

Each run boots tssm.exe straight into a level with a config.ini, save folder and log of its own
in --out, asks for changes at given frames (TSSM_TEST_CHEAT: points:<n> sets the Manliness Points
as a save's load does, give:<n> adds them as a pickup does, shiny:<n> is the GiveShinyObject
event, carhit is a hit on the Patty Wagon, hit:<n> a hit on the player, code:max_health the
game's own health cheat) and reads the game's state from the log (TSSM_TEST_CHEATLOG, every 10
frames: health, maximum health, the points, the HUD's number and the car's damage model).

  points_on    PT03, [gameplay] manliness_max = on: the points go past 99,999 to 4,294,967,295
               and stop there, a signed event takes them down and back, the HUD shows the exact
               number at once past 99,999 (also where an F32 cannot hold it) and counts below
               it, and the upgrade count stays at 14.
  points_off   the same requests with it off: every total stops at 99,999, as the original.
  points_switch  on, the points at the cap, then switched off: a pickup and the event bring them
               to 99,999 (no wrap past the counter's limit).
  sound_off, sound_max, sound_quiet, sound_max_quiet
               PT03 with each pair of manliness_max and manliness_quiet: points added, taken
               away, set past 99,999 and added to there, with every sound played logged
               (TSSM_SND). The counter's sounds (the groups the log names) play only with
               manliness_quiet off; with it on, every other play is the same as with it off;
               the points and the HUD's count are the same either way; the cap is the cap
               setting's alone.
  give_click   PT03 with the Points button cheat on: the Cheats tab's Give points clicked for real
               (TSSM_GUI_CLICK: its heading opened, the button, then Resume): 1,000 points, and the
               counter's sounds (TSSM_SND) as for any points: a start sound, then a tick at most every
               0.05 s while the HUD counts up (about 6 s for 1,000).
  give_pickup  the same 1,000 points given as a pickup gives them, then a purple shiny's 100: Give
               points plays as many of the counter's sounds as the pickup's 1,000 (within 5).
  drive_on     BB01, [gameplay] slide_drive_health = on: 3 hit points with no upgrades; the
               health cheat, then the car wrecked (3 hits): after the lost chance 6 hit points,
               six hits to wreck it, the damage model going 0 0 1 1 2 2 3.
  drive_off    the same with it off: 3 after the lost chance too, three hits to wreck it.
  slide_on     DE02 with it on: 3 at first, the health cheat, three hits lose a chance, then 6.
  slide_off    the same with it off: 3 after the lost chance.

The enemy options (src/SB/Core/pc/iEnemyTweaks.h) are read from TSSM_TEST_NMELOG instead. A
test keyboard (TSSM_TEST_KEYS) presses backspace (the game's B, "quit") until frame 1350, which
ends Mindy's start-of-level talk whenever it comes, then the player is put down and held.

  popper_on    PT01, [gameplay] popper_sneak = on: SpongeBob, sneaking (the walk: w with the
               walk key), held 12 units behind the Popper 24D4CEB9 from frame 1450: it is not
               noticed through frame 1640.
  popper_off   the same with it off: the Popper notices him within a second, as the original.
  popper_front on, held 12 units in front of it, sneaking: noticed within a second.
  spinner_on   TT01, [gameplay] spinner_dizzy = on: Patrick held flying (the fly cheat, started
               with z and c) just above the ground next to the Spinner A1462DBC: it spins at him
               without hitting him (a hit from further than 3.2 units is a break: it stops to
               laugh) and, 10 seconds after its wind-up starts, is stunned (dizzy); later it
               recovers.
  spinner_secs on with [gameplay] spinner_dizzy_seconds = 4.5: stunned 4.5 seconds after the
               wind-up starts.
  spinner_off  the same with it off: it is never stunned.

The bash's momentum (src/SB/Core/pc/iPlayerMoves.h) is read from TSSM_TEST_PLAYERLOG. In PT01
SpongeBob runs (w) from frame 1460, lets go of w and bashes (q): on the level's start platform,
about 8 units over the ground, at 1484 (on it) or 1524 (just off its edge).

  bash_ground_on   on the platform, [game] bash_momentum = on: the bash carries him on in the
                   direction he ran, more than 3 units before he lands, and rises 4 to 5 units
                   as with it off.
  bash_ground_off  the same with it off: he does not move sideways from the bash to the
                   landing, as the original.
  bash_ledge_on    a real ledge: from the level's start he runs off the platform's edge and
                   bashes in the half second before the fall takes over (jump state 1):
                   carried on the same way, rises 4 to 5 units.
  bash_ledge_off   the same with it off: no sideways move, as the original.

Patrick's smash cancel (src/SB/Core/pc/iPlayerMoves.h) is read from TSSM_TEST_PLAYERLOG too. In PT01
Patrick (the character switch) is put down 30 units over the start platform and falls, his double
jump unused; the attack (f) smashes; jump (space) comes mid-smash; w is held after it; more
jumps and attacks come before he lands; after the landing a jump and the attack. Every frame
number is a 60 fps one, scaled with the frame rate, so the 30 and 120 fps runs do the same in the
same time.

  smash_off_<fps>  the original smash (30, 60 and 120 frames a second): from the attack to the
                   landing every frame is a smash state, and it lands in its own StunLand.
  smash_on_<fps>   [game] patrick_smash_cancel = on: jump stops the smash on its frame (Fall01),
                   in the air, its fall speed carried on; the press is no jump (a plain fall,
                   never rising, up to the next press); the next jump is his double jump
                   (DJumpStart01, rising: unused before the smash); the attack then Star Spins
                   (Melee01); the attack during the spin and after it, and jump after it, do
                   nothing (one spin, no second smash, the double jump spent): a plain fall to
                   the landing; the stick moves him more than a unit, and he lands as from a
                   jump. After the landing a jump and the attack smash again.
  smashup_off_<fps>, smashup_on_<fps>  the upgraded smash (power-up level 2: StunJump02,
                   StunFall02, StunLand02): on, the cancel, then the attack Star Spins from the
                   fall (Melee02); the attack during the spin and after it does nothing; then as
                   smash_on.
  smashjump_off_<fps>, smashjump_on_<fps>  the smash after his double jump: after the placed fall
                   lands, a short jump, the double jump, the attack, jump to cancel, then jump
                   again before he lands. Off: smash states to StunLand. On: Fall01 one frame
                   after the press, then Fall01 to a plain landing (the double jump used before
                   the smash stays used, no second smash). Both: vel y never goes up before the
                   landing. Off against on: from the cancel vel y changes by the same each frame
                   (all but two frames: the game steps by the real frame time) and, where both
                   reach the cancel at the same height and speed, the same landing frame, give or
                   take one: the cancel changes the state, not the fall. On, after the landing a
                   jump and the attack smash again.

SpongeBob's bash in midair (src/SB/Core/pc/iPlayerMoves.h, zEntPlayer.cpp's PcAirBashCheck) is read
from TSSM_TEST_PLAYERLOG too, in PT01, with frame numbers as for the smash (60 fps ones, scaled):
q is the bash, space jump, w forward.

  airbash_on_<fps>   [game] spongebob_air_bash = on. SpongeBob is put down 30 units over the start
                     platform (1520) and falls: q in the fall (1560) bashes there (BbashStart01
                     from Fall01); q during the bash (1600) and, after his double jump (space at
                     1650, unused before), q again (1670) do nothing: one bash until he lands.
                     After the landing a jump (1780) and q (1788) bash in the air again, from the
                     jump, and q during it (1800) does nothing; after the next landing a jump, the
                     double jump and q (1920) bash from the double jump; on the ground q (2050)
                     is the ground bash. Each air bash rises as the ground bash does (within 0.1).
  airbash_off_<fps>  the same presses with it off: no bash from the air, as the original (with it
                     off the jump at 1650 comes after the landing, a hop from the ground, so the
                     press at 1670 may come in the hop or just after it; on the ground it bashes,
                     as the original).
  airfall_off_<fps>  off, the placed fall alone with q four times in it (1560 to 1620) and once
                     on the ground (1700): no bash in the air, the ground bash. With --base-exe (a
                     build without the setting) the same run of it too: the same states in the
                     same order, each change within a few frames (the game steps by the real
                     frame time, so two runs of one build differ as much), and the same place
                     wherever he stands.
  airledge_on_<fps>, airledge_off_<fps>  a real ledge: he runs (w) off the start platform's edge;
                     q (1551) comes after the fall has taken over (Fall01, jump state 2), where
                     the original bash no longer starts: on, it bashes; off, nothing.
  airmom_on_<fps>, airmom_off_<fps>  with it on, w held through the fall and q (1560): with
                     [game] bash_momentum = on the air bash carries him on (more than 0.5 units
                     while it rises); off he does not move sideways while it rises, as the
                     ground bash.
  airup_<fps>        the bash's upgrade bought (power-up level 2): the air bash is the upgraded
                     one (BbashStart02); q after the landing (1750) bashes on the ground.
  airupoff_<fps>     the same with [upgrades] bash_off = on: the plain one (BbashStart01).
  airnone_<fps>      no bash bought (power-up level 0): no bash, in the air or on the ground.
  airpat_on_<fps>, airpat_off_<fps>  Patrick (the character switch) with the airbash_on
                     presses: no bash, and the same states with it on and off (compared as the
                     off run with --base-exe).
  airsb_on_<fps>     springboards. SpongeBob is put down 3 units over PT01's straight-up
                     springboard 04302FE9 (a 24-unit bounce) with [game] springboard_boost = 50
                     too. q early in the bounce (1555) bashes from it (BounceStart01/Lift01);
                     jump held through the bash's climb and past it (1560 to 1585, where the
                     boost's 0.2 s window would still be open) is no late boost (the bash's
                     rise of 4 to 5 units, vel y never above the bash's own climb); q during
                     the bash (1600) does nothing; jump after it (1628) is his double jump
                     (DJumpStart01: the straight-up springboard gives it back as the bash slows
                     him); he lands on the springboard (the landing and its bounce can share
                     a frame: jump state 0 or vel y turning from falling to the bounce's), it
                     bounces him again and q (1700) bashes again.
  airsbplain_on_<fps>  the same without springboard_boost.
  airsb_off_<fps>    the airsb_on presses with the air bash off: no bash from the bounce.
  airsbaim_off_<fps> JK01 (a Patrick level: the character switch gives SpongeBob), 3 units over
                     the aimed springboard 44A799DA (springflags 0: control stays on). q early
                     in its throw (1556) bashes; with bash_momentum off he does not move
                     sideways from the bash's start to its end, as any bash stops him.
  airsbaim_mom_<fps> the same with [game] bash_momentum = on: he keeps the throw, more than 3
                     units sideways while the bash rises, the way it threw him.
  airsbctl_<fps>     PT01's aimed springboard D1C680B9, springflags 0x4: it holds his controls
                     for its bounce, so q in it (1556, 1580, 1610) does nothing even with the air
                     bash on; after the landing q (1680) bashes on the ground.

The SpongeBowl's options (src/SB/Core/pc/iPlayerMoves.h; zEntPlayer.cpp's PcInstantBowlCheck and
PcBowlHandOff) are read from TSSM_TEST_BOWLLOG (the balls rolling, the older balls not over yet,
the bowls released, the things the balls hit and the farthest ball from him, every frame) and
TSSM_TEST_PLAYERLOG. In PT01 SpongeBob stands where the level starts him, facing the way it does
(the balls roll some 10 to 17 units and strike things), the SpongeBowl bought (TSSM_TEST_POWERUP), and
backspace (B: the SpongeBowl under the Xbox layout) is pressed for 3 frames every 12, as fast as
the game takes bowls, for 20 s at 60 fps and 8 s at 30 and 120 (60 fps frame numbers, scaled).
Nothing looks for how many balls the game can hold.

  bowl_<variant>_<fps>     the plain SpongeBowl; <variant> is off, instant ([game]
                           spongebowl_instant = on), multi (spongebowl_multiple = on) or both.
                           Every run: bowls released all along (at least one each 2 s), the
                           balls roll off (more than 5 units) and hit things (at least one hit
                           for every two balls), 4 s after the last press no ball is rolling
                           and no older ball is still playing out, he is out of the bowl's
                           states, and none of them lasted over 3 s. off and instant: never more
                           than one ball rolling, as the original; multi and both: two or more
                           at once. instant and both: no toss (BbowlToss01 never plays) and each
                           ball leaves within two frames of the button's release; off and multi:
                           each from the end of the toss, as the original. Against the same fps's
                           off run, instant releases more bowls in the same time.
  bowlup_<variant>_<fps>   the same with the upgraded SpongeBowl (power-up level 2): off,
                           instant, multi and both. The button follows his upgrade: a press while
                           the upgraded ball rolls sets it off, as the original, with multi too
                           (iPlayerMoves.h, kMultiBowlUpgradedPressThrows), so one ball at a time
                           and some set off (TSSM_TEST_BOWLLOG's setoff); the plain bowl's runs
                           never set one off.
  bowlnocopy_60            both, with TSSM_TEST_BOWL_NOCOPY: no copy of a ball can be made (as
                           with no memory left), so no bowl starts while a ball is rolling; one
                           ball at a time, and nothing stuck.
  bowlhold_<variant>_<fps> off or instant: a press every 3 s, held 3, 18, 30 and 60 frames, twice:
                           one bowl a press; a longer press gives more power (TSSM_TEST_BOWLLOG's
                           power at each release) and one held past the wind-up (0.75 s) the
                           most, 1.85; instant: each ball leaves within two frames of the release
                           (held past the wind-up, when it is full); off: at the end of the toss.
                           Against the same fps's off run, instant gives each press the same
                           power, give or take a frame of the wind-up (each hold's least: the
                           wind-up adds up measured frame times, so a slow frame adds to it).
  bowlaim_<variant>_60     the same with the bowl-aim cheat, held 90 and 150 frames (a press every
                           5 s): the most power; off: the wind-up lasts while the button is held
                           (each ball leaves after the release); instant: within two frames of it.
  bowlscene_60             both, the spam, and 3 s in, once two balls are out
                           (TSSM_TEST_BOWL_GATE), the level is left for itself (TSSM_TEST_SCENE
                           PT01): no crash, every ball over after, and in the level loaded again
                           he bowls (several out at once, and they hit things); 4 s after the
                           last press every ball is over.
  bowldefeat_60            the same with SpongeBob defeated then (TSSM_TEST_HEALTH 0; no
                           no_damage cheat): every ball ends with him, and after his reset he
                           bowls as before.
  bowlmerv_<variant>_60    off or both: PT01's Mervyn 47C9E046 (the flying robot that pushes the
                           ball away) told to pop out (TSSM_TEST_EVENT scare, as its trigger
                           does) with SpongeBob put down by it, then SpongeBob put facing it
                           every 2 s and bowling as fast as he can for 20 s: with both, several
                           balls out and Mervyn pushes the older ones too (the log's deflects);
                           off, one ball at a time and none older.
  bowlspin_<variant>_60    the same at TT01's Spinner from 13 units (SpongeBob through the
                           character switch), which smacks the ball aside in its battle.
  With --base-exe, bowl_off and bowlup_off are run with that build too. bowl_off is compared as
  airfall_off is: the same states in the same order, within a few frames, in the same places.
  bowlup_off by its bowls: a press on the frame the upgraded ball ends sets it off or bowls, so
  runs of the unmodified build differ from each other by a press, and each such press moves every
  later bowl; as many bowls give or take one, the first within a press of the other's, each later
  one as long after the one before, within a press, the bowl's states in the same order.

Run it under the GPU lock when other jobs use the GPU. Exits 0 when every row passed. Only the
Python standard library is used.
"""

import argparse
import os
import re
import subprocess
import sys
import time

LOG_EVERY = 10

CHEATS = re.compile(
    r"tssm: test: frame (\d+): cheats word 0x[0-9A-F]+ multiplier (\d+) health (\d+)/(\d+) "
    r"max sb (\d+) pat (\d+) ")
POINTS = re.compile(r"tssm: test: frame (\d+): points (\d+) range (\d+) skill (-?\d+) "
                    r"hud '([^']*)' car (-?\d+)(?: sounds (\d+))?")
# The Manliness Points counter's four sound groups and the sounds in each.
COUNTER = re.compile(r"tssm: test: points counter sounds:(.*)")
# A sound played (iSnd.cpp, TSSM_SND), and the frame lines it falls between.
PLAY = re.compile(r"iSnd: play ([0-9a-f]{8}) ")
FRAME = re.compile(r"tssm: test: frame (\d+): points ")

CAP = 4294967295

# The points runs: (frame, request). The checks name the frames 10 after each.
POINTS_EVENTS = [
    (300, "points:4294967000"),
    (330, "give:100"),
    (360, "give:500"),
    (390, "shiny:-1000"),
    (420, "shiny:2000"),
    (450, "points:123456789"),
    (480, "give:5"),
    (510, "shiny:-2000000000"),
    (540, "shiny:-2000000000"),
    (570, "give:7"),
]
POINTS_EXIT = 640

# On, then switched off with the points at the cap: the next sums come back to 99,999 rather
# than wrapping past 4,294,967,295.
SWITCH_EVENTS = [(300, "points:4294967295"), (330, "gameplay:manliness_max:off"),
                 (360, "give:5"), (390, "points:4294967295"), (420, "shiny:5")]
SWITCH_EXIT = 480

# The driving and sliding runs.
DRIVE_EVENTS = [(300, "code:max_health")] + \
    [(400 + 90 * i, "carhit") for i in range(3)] + \
    [(800 + 90 * i, "carhit") for i in range(6)]
DRIVE_EXIT = 1400
# hit:666 is the game's own hit that a talk box or the level's start does not hold off while
# more than 1 health is left (zEntPlayer_Damage); losechance is the lost chance an empty health
# meter gives.
SLIDE_EVENTS = [(300, "code:max_health"), (400, "hit:666"), (500, "losechance"),
                (800, "hit:666"), (900, "hit:666")]
SLIDE_EXIT = 1000

# The sound runs: points added (a count up), taken away (a count down), set past 99,999 (as a
# save's load: no count) and added to there (with the cap raised: at once, one start sound).
# The HUD counts in game time and the events come at set frames, so the rows that time the count
# (still counting at frame 530, the count's sounds in their windows, the same count each frame
# with the sound on and muted) need the game at about 60 frames a second; well below that (a
# slow virtual machine) the count ends early and those rows fail. The mute rows do not depend on it.
SOUND_EVENTS = [(300, "give:20"), (420, "give:300"), (540, "shiny:-100"),
                (660, "points:150000"), (690, "give:5")]
SOUND_EXIT = 760
SOUND_ENV = {"TSSM_SND": "100000"}


def run_game(exe, assets, folder, scene, config, events, exit_after, capture, timeout,
             extra_env=None):
    """One process of our own build with everything it writes in `folder`."""
    for sub in ("save", "mods-none", "frames"):
        os.makedirs(os.path.join(folder, sub), exist_ok=True)
    with open(os.path.join(folder, "config.ini"), "w", newline="\r\n") as f:
        f.write("[video]\naspect = 4:3\nwidth = 640\nheight = 480\nbackend = d3d9\n"
                "mode = windowed\n[game]\nintro_movies = off\nboot = %s\n" % scene + config)
    env = dict(os.environ)
    for k in [k for k in env if k.upper().startswith("TSSM_")]:
        del env[k]
    env.update({
        "TSSM_ASSETS": assets,
        "TSSM_CONFIG": os.path.join(folder, "config.ini"),
        "TSSM_SAVE_DIR": os.path.join(folder, "save"),
        "TSSM_MODS_DIR": os.path.join(folder, "mods-none"),
        "TSSM_LOG": os.path.join(folder, "tssm.log"),
        "TSSM_CAPTURE_DIR": os.path.join(folder, "frames"),
        "TSSM_TEST_CHEATLOG": str(LOG_EVERY),
        "TSSM_TEST_CHEAT": ",".join("%d:%s" % e for e in events),
        "TSSM_EXIT_AFTER": str(exit_after),
        "TSSM_INPUT": os.environ.get("GP_INPUT", "99999:start"),
        "SDL_AUDIO_DRIVER": "dummy",
    })
    if capture:
        env["TSSM_CAPTURE_FRAMES"] = capture
    if extra_env:
        env.update(extra_env)
        if "TSSM_TEST_KEYS" in extra_env:
            # A scripted controller would shut the test keyboard out.
            del env["TSSM_INPUT"]
    t0 = time.time()
    with open(os.path.join(folder, "stdout.txt"), "wb") as out:
        p = subprocess.Popen([exe], cwd=folder, env=env, stdout=out, stderr=subprocess.STDOUT)
        try:
            code = p.wait(timeout=timeout)
        except subprocess.TimeoutExpired:
            p.kill()
            p.wait()
            code = "timeout"
    text = ""
    log = os.path.join(folder, "tssm.log")
    if os.path.exists(log):
        with open(log, encoding="latin-1") as f:
            text = f.read()
    return code, text, time.time() - t0


def states(text):
    out = {}
    for m in CHEATS.finditer(text):
        g = m.groups()
        out.setdefault(int(g[0]), {}).update({
            "multiplier": int(g[1]), "health": int(g[2]), "max": int(g[3]),
            "sbmax": int(g[4]), "patmax": int(g[5])})
    for m in POINTS.finditer(text):
        g = m.groups()
        out.setdefault(int(g[0]), {}).update({
            "points": int(g[1]), "range": int(g[2]), "skill": int(g[3]), "hud": g[4],
            "car": int(g[5]), "sounds": int(g[6]) if g[6] is not None else None})
    return out


def plays(text):
    """Every sound played, as (the frame logged next, sound), and the counter's sounds."""
    out, counter, pending = [], set(), []
    for line in text.splitlines():
        m = COUNTER.search(line)
        if m:
            # "group (sound sound) group (sound) ...": the sounds are the ones in brackets.
            counter = set(x for grp in re.findall(r"\(([^)]*)\)", m.group(1)) for x in grp.split())
            continue
        m = PLAY.search(line)
        if m:
            pending.append(m.group(1))
            continue
        m = FRAME.search(line)
        if m:
            out += [(int(m.group(1)), p) for p in pending]
            pending = []
    return out, counter


class Rows:
    def __init__(self, run):
        self.run = run
        self.rows = []

    def add(self, what, ok, detail=""):
        self.rows.append((self.run, what, bool(ok), detail))


def check_points(s, rows, on):
    cap = CAP if on else 99999
    # Each request's total, as the game should have it 10 frames later.
    want = [
        (310, min(4294967000, cap)),
        (340, min(4294967000, cap) + 100 if on else 99999),
        (370, cap),
        (400, cap - 1000),
        (430, cap),
        (460, 123456789 if on else 99999),
        (490, 123456794 if on else 99999),
        (520, 0),
        (550, 0),
        (580, 7),
    ]
    missing = [f for f, _ in want if f not in s or "points" not in s[f]]
    rows.add("state logged at every frame checked", not missing, "missing %s" % missing)
    if missing:
        return
    for frame, total in want:
        got = s[frame]["points"]
        rows.add("frame %d: %d points" % (frame, total), got == total, "got %d" % got)
    if on:
        # At once past 99,999 (the total or the one before it): 10 frames after each such
        # request the HUD has the exact total. Below it, it counts as the original.
        before = 0
        for frame, total in want:
            if total > 99999 or before > 99999:
                hud = s[frame]["hud"]
                rows.add("frame %d: the HUD shows %d" % (frame, total), hud == str(total),
                         "HUD '%s'" % hud)
            before = total
        last = max(s)
        rows.add("the HUD's count ends at the total", s[last]["hud"] == "7",
                 "frame %d HUD '%s'" % (last, s[last]["hud"]))
    else:
        # Counting, as the original: the last total is reached by the end.
        last = max(s)
        rows.add("the HUD's count ends at the total", s[last]["hud"] == "7",
                 "frame %d HUD '%s'" % (last, s[last]["hud"]))
    top = s[370]
    rows.add("at the cap: 14 upgrade ranges, no more", top["range"] == 14,
             "range %d skill %d" % (top["range"], top["skill"]))


def check_sound(s, played, counter, rows, cap_on, quiet, code):
    rows.add("exited by itself", code == 0, "exit %s" % code)
    need = [290, 310, 410, 430, 530, 550, 650, 670, 680, 700, 750]
    missing = [f for f in need if f not in s or s[f].get("sounds") is None]
    rows.add("state logged at every frame checked", not missing, "missing %s" % missing)
    if missing:
        return
    rows.add("the counter's sound groups are named", bool(counter), "sounds %s" % sorted(counter))
    big = 150000 if cap_on else 99999
    want = [(310, 20), (430, 320), (550, 220), (670, big), (700, big + 5 if cap_on else 99999)]
    got = [(f, s[f]["points"]) for f, _ in want]
    rows.add("points %s" % "/".join(str(t) for _, t in want), got == want, "got %s" % got)
    # The count itself goes on, sound or not: the HUD reaches 20, is counting toward 320 when
    # the 100 are taken away (the count to 320 takes longer than those 120 frames), reaches 220.
    huds = [s[f]["hud"] for f in (410, 530, 650, 750)]
    end = str(big + 5) if cap_on else "99999"
    counting = huds[1].isdigit() and 20 < int(huds[1]) < 320
    rows.add("the HUD counts to 20, toward 320, to 220, then shows %s" % end,
             huds[0] == "20" and counting and huds[2:] == ["220", end], "HUD %s" % huds)
    ours = [(f, p) for f, p in played if p in counter]
    asked = s[750]["sounds"] - s[290]["sounds"]
    if quiet:
        rows.add("muted: the counter asks for no sound", asked == 0, "%d asked" % asked)
        rows.add("muted: none of the counter's sounds plays", not ours, "%s" % ours[:8])
    else:
        rows.add("the count up, the count down and the counter's pings sound",
                 any(300 < f <= 420 for f, _ in ours) and any(540 < f <= 660 for f, _ in ours),
                 "%d plays of the counter's sounds" % len(ours))
        # Past 99,999 the number goes there at once with the one start sound (cap raised).
        late = s[700]["sounds"] - s[680]["sounds"]
        rows.add("past 99,999: %s" % ("one start sound" if cap_on else "no change, no sound"),
                 late == (1 if cap_on else 0), "%d asked" % late)


def compare_sound(loud, quiet, counter, rows):
    """The same cap with the sound on and muted: every play but the counter's is the same."""
    a = sorted(p for f, p in loud[1] if 290 < f <= 750 and p not in counter)
    b = sorted(p for f, p in quiet[1] if 290 < f <= 750 and p not in counter)
    rows.add("muted: every other sound plays as with the sound on", a == b,
             "%d against %d plays; only in one: %s" %
             (len(a), len(b), sorted(set(a) ^ set(b))[:8]))
    removed = len([1 for f, p in loud[1] if 290 < f <= 750 and p in counter])
    rows.add("muted: only the counter's sounds are gone (%d plays)" % removed,
             removed > 0 and len(quiet[1]) <= len(loud[1]), "")
    same = [f for f in sorted(loud[0]) if 290 <= f <= 750 and f in quiet[0] and
            (loud[0][f]["points"], loud[0][f]["hud"]) != (quiet[0][f]["points"],
                                                          quiet[0][f]["hud"])]
    rows.add("muted: the points and the HUD's count are the same every frame", not same,
             "differ at %s" % same[:8])


def check_vehicle(s, rows, on, drive, code):
    rows.add("exited by itself", code == 0, "exit %s" % code)
    need = [290, 310] + ([400, 410, 490, 500, 580, 590, 790] +
                         [800 + 90 * i + d for i in range(6) for d in (0, 10)] if drive else
                         [390, 410, 790, 810, 910])
    missing = [f for f in need if f not in s or "health" not in s[f]]
    rows.add("state logged at every frame checked", not missing, "missing %s" % missing)
    if missing:
        return
    a = s[290]
    rows.add("level start: 3 health (no upgrades)", a["health"] == 3 and a["max"] == 3,
             "%d/%d, sb %d pat %d" % (a["health"], a["max"], a["sbmax"], a["patmax"]))
    a = s[310]
    rows.add("health cheat: SpongeBob and Patrick 6, this level still 3 until it restarts",
             a["sbmax"] == 6 and a["patmax"] == 6 and a["max"] == 3,
             "%d/%d, sb %d pat %d" % (a["health"], a["max"], a["sbmax"], a["patmax"]))
    after = 6 if on else 3
    if drive:
        # A hit is logged in its own frame (after it: the damage model) and 10 frames later (the
        # health). The wrecking hit loses a chance, and 10 frames later the car is still wrecked
        # (0) or already whole again: "lost" stands for either.
        def seen(model, health, full):
            return (model, "lost" if model == 3 and health in (0, full) else health)
        first = [seen(s[f]["car"], s[f + 10]["health"], after) for f in (400, 490, 580)]
        rows.add("level start: 3 hits wreck the car, a model per hit",
                 first == [(1, 2), (2, 1), (3, "lost")], "(model, health) %s" % first)
        b = s[790]
        rows.add("after the lost chance: %d hit points" % after,
                 b["health"] == after and b["max"] == after and b["car"] == 0,
                 "%d/%d damage model %d" % (b["health"], b["max"], b["car"]))
        n = after
        got = [seen(s[800 + 90 * i]["car"], s[810 + 90 * i]["health"], n) for i in range(n)]
        want = [((n - h) * 3 // n, h) for h in range(n - 1, 0, -1)] + [(3, "lost")]
        rows.add("%d hits wreck it: damage model and health after each" % n, got == want,
                 "got %s, want %s" % (got, want))
    else:
        a = s[410]
        rows.add("a hit: 2 of 3 health", a["health"] == 2 and a["max"] == 3,
                 "%d/%d" % (a["health"], a["max"]))
        b = s[790]
        rows.add("after a lost chance: %d health" % after,
                 b["health"] == after and b["max"] == after, "%d/%d" % (b["health"], b["max"]))
        got = [s[f]["health"] for f in (810, 910)]
        rows.add("two hits: one less each", got == [after - 1, after - 2], "health %s" % got)

# The enemy options: TSSM_TEST_NMELOG lines.
NME = re.compile(r"tssm: test: frame (\d+): t ([\d.]+) (popper|spinner) ([0-9A-F]{8}) "
                 r"(\S+)( \(new\))?")
QUIT_KEYS = ",".join("%d:backspace/3" % f for f in range(650, 1360, 25))
POPPER = "24D4CEB9"
SPINNER = "A1462DBC"
MERVYN = "47c9e046"
MERVYN_DIST = 8.0
MERVYN_PLACE = "1450:46.35:12.0:1.55:180"


def nme_env(place, hold, keys):
    return {"TSSM_TEST_NMELOG": "10", "TSSM_TEST_PLACE": place, "TSSM_TEST_HOLD": hold,
            "TSSM_TEST_KEYS": QUIT_KEYS + ("," + keys if keys else "")}


POPPER_BEHIND = nme_env("1450:-3.67:8.16:-75.41:21", "1450-1650", "1410:w+lctrl/240")
POPPER_FRONT = nme_env("1450:5.02:7.41:-52.99:-159", "1450-1650", "1410:w+lctrl/240")
SPINNER_HOLD = nme_env("1450:13.7:12.6:47:180", "1450-4400", "1440:z/40,1460:c/4")
SPINNER_CHEATS = "[cheats]\nno_damage = on\nfly = on\n"

# The bash runs: the player log, every move's power-up on (the bash), keys as above.
# Both on the level's start platform, away from the Popper (which hits him on the flat ground
# by it, now and then before the bash).
BASH_GROUND = {"TSSM_TEST_PLAYERLOG": "1450-1700", "TSSM_TEST_POWERUP": "1440:1",
               "TSSM_TEST_PLACE": "1450:35.60:10.00:51.00:180",
               "TSSM_TEST_KEYS": QUIT_KEYS + ",1460:w/24,1484:q/4"}
BASH_LEDGE = {"TSSM_TEST_PLAYERLOG": "1450-1700", "TSSM_TEST_POWERUP": "1440:1",
              "TSSM_TEST_PLACE": "1450:35.61:9.80:45.88:180",
              "TSSM_TEST_KEYS": QUIT_KEYS + ",1460:w/64,1524:q/4"}
BASH_CHEATS = "[cheats]\nno_damage = on\n"
PLAYER = re.compile(r"tssm: test: frame (\d+): player at \((-?[\d.]+), (-?[\d.]+), (-?[\d.]+)\) "
                    r"vel y (-?[\d.]+) jump (\d+) anim (\S+)")


def nme_goals(text, who):
    """(frame, seconds, goal) of every line about that enemy."""
    return [(int(m.group(1)), float(m.group(2)), m.group(5)) for m in NME.finditer(text)
            if m.group(4) == who]


def check_popper(text, rows, noticed, code):
    rows.add("exited by itself", code == 0, "exit %s" % code)
    g = [x for x in nme_goals(text, POPPER) if x[0] >= 1450]
    rows.add("the Popper logged after the player is put down", bool(g))
    if not g:
        return
    first = next((f for f, _, goal in g if not goal.startswith("normal")), None)
    if noticed:
        rows.add("noticed within a second", first is not None and first <= 1510,
                 "first change at frame %s" % first)
    else:
        rows.add("not noticed through frame 1640", first is None or first > 1640,
                 "first change at frame %s" % first)


def check_spinner(text, rows, seconds, code):
    rows.add("exited by itself", code == 0, "exit %s" % code)
    # Each change of goal: (frame, seconds, goal).
    changes = [(int(m.group(1)), float(m.group(2)), m.group(5)) for m in NME.finditer(text)
               if m.group(4) == SPINNER and m.group(6)]
    stunned = [(f, t) for f, t, goal in changes if goal.startswith("stunned")]
    battles = [(f, t) for f, t, goal in changes if goal == "battle"]
    rows.add("it spun at the player", bool(battles), "%d spins started" % len(battles))
    if seconds is None:
        rows.add("never dizzy", not stunned, "stunned at %s" % (stunned[:1],))
        return
    rows.add("dizzy (stunned) at least once", bool(stunned))
    if not stunned:
        return
    # From the spin's last start (its wind-up) before the stun; a frame or two either way.
    f0, t0 = stunned[0]
    start = [t for f, t in battles if f < f0]
    spun = t0 - start[-1] if start else -1.0
    rows.add("dizzy %g s after the spin started" % seconds,
             seconds - 0.1 <= spun <= seconds + 0.1, "%.3f s" % spun)
    after = [goal for f, _, goal in changes if f > f0]
    rows.add("recovers and spins again", "battle" in after, "then: %s" % " ".join(after[:4]))


def check_bash(text, rows, on, code, midair):
    rows.add("exited by itself", code == 0, "exit %s" % code)
    log = [(int(m.group(1)), float(m.group(2)), float(m.group(3)), float(m.group(4)),
            int(m.group(6)), m.group(7)) for m in PLAYER.finditer(text)]
    log = [r for r in log if r[0] > 1470]
    bash = next((i for i, r in enumerate(log) if r[5].startswith("BbashStart")), None)
    want = 1 if midair else 0
    rows.add("the bash started %s" % ("off the ledge" if midair else "on the ground"),
             bash is not None and bash > 0 and log[bash - 1][4] == want,
             "jump state before it %s" % (log[bash - 1][4] if bash else None))
    if not bash:
        return
    land = next((i for i in range(bash, len(log)) if log[i][4] == 0), None)
    rows.add("he lands", land is not None)
    if land is None:
        return
    b, l, pre = log[bash], log[land], log[bash - 1]
    dist = ((l[1] - b[1]) ** 2 + (l[3] - b[3]) ** 2) ** 0.5
    rise = max(r[2] for r in log[bash:land + 1]) - b[2]
    rows.add("rises 4 to 5 units, as the original", 4.0 <= rise <= 5.0, "%.3f" % rise)
    if on:
        # The direction he ran in: the step into the bash.
        rx, rz = b[1] - pre[1], b[3] - pre[3]
        along = ((l[1] - b[1]) * rx + (l[3] - b[3]) * rz) / max(1e-6, (rx * rx + rz * rz) ** 0.5)
        rows.add("carried on more than 3 units, the way he ran", dist > 3.0 and along > 0.99 * dist,
                 "%.3f units, %.3f along" % (dist, along))
    else:
        rows.add("no sideways move from the bash to the landing", dist < 0.001, "%.4f units" % dist)


# Patrick's smash cancel (iPlayerMoves.h, zEntPlayer.cpp's PatrickSmashCancelCheck). Frame
# numbers are 60 fps ones, scaled with the frame rate, so every rate does the same in the same
# time: Patrick (the character switch, z) is put down 30 units over PT01's start platform at
# 1520 and falls (his double jump unused); f (the attack, under the Xbox layout) smashes at
# 1560; jump (space) at 1575.
SMASH_PLACE = (35.60, 40.00, 51.00, 180)


def scaled(f, fps):
    return int(round(f * fps / 60.0))


def smash_keys(presses, fps):
    presses = [(650 + 25 * i, "backspace", 3) for i in range(29)] + [(1450, "z", 10)] + presses
    return ",".join("%d:%s/%d" % (scaled(f, fps), key, max(2, scaled(n, fps)))
                    for f, key, n in presses)


def smash_env(fps, level, presses, log_to):
    return {"TSSM_TEST_PLAYERLOG": "%d-%d" % (scaled(1500, fps), scaled(log_to, fps)),
            "TSSM_TEST_POWERUP": "%d:%d" % (scaled(1440, fps), level),
            "TSSM_TEST_PLACE": "%d:%.2f:%.2f:%.2f:%d" % ((scaled(1520, fps),) + SMASH_PLACE),
            "TSSM_TEST_KEYS": smash_keys(presses, fps)}


def smash_config(fps, on):
    return (("patrick_smash_cancel = on\n" if on else "") +
            "[cheats]\nno_damage = on\ncharacter_switch = on\n"
            "[video]\nframerate = %d\nvsync = off\n" % fps)


# smash: w held from 1580 for 40 frames; jump at 1590 (the double jump, his: unused before the
# smash), f at 1600 (the Star Spin, about 38 frames), f at 1615 during the spin (no smash from
# it), f at 1650 and jump at 1655 after it (no second spin, no smash, the double jump spent),
# all before he lands (about 1696); after the landing a full jump (space held at 1720) and f at
# 1735 smash again.
SMASH_PRESSES = [(1560, "f", 4), (1575, "space", 4), (1580, "w", 40), (1590, "space", 4),
                 (1600, "f", 4), (1615, "f", 4), (1650, "f", 4), (1655, "space", 4),
                 (1720, "space", 20), (1735, "f", 4)]
# smashup, the upgraded smash: w held from 1580; f at 1590 (the spin, Melee02, from the fall),
# f at 1610 during it and at 1640 after it, before he lands (about 1676); then as above.
SMASHUP_PRESSES = [(1560, "f", 4), (1575, "space", 4), (1580, "w", 40), (1590, "f", 4),
                   (1610, "f", 4), (1640, "f", 4), (1720, "space", 20), (1735, "f", 4)]
# smashjump: the placed fall lands (about 1632) with no attack; jump (space) at 1650, a short
# press, the double jump at 1660, f at 1668 smashes from it; jump at 1675 cancels; jump at 1685
# finds the double jump spent; he lands (about 1697) as the smash would have; after the landing
# a jump at 1760 and f at 1775 smash again.
SMASHJUMP_PRESSES = [(1650, "space", 6), (1660, "space", 4), (1668, "f", 4), (1675, "space", 4),
                     (1685, "space", 4), (1760, "space", 20), (1775, "f", 4)]


def smash_run(fps, on, level=1):
    presses = SMASH_PRESSES if level == 1 else SMASHUP_PRESSES
    return ("PT01", smash_config(fps, on), [], scaled(1800, fps), "",
            smash_env(fps, level, presses, 1790))


def smash_jump_run(fps, on):
    return ("PT01", smash_config(fps, on), [], scaled(1840, fps), "",
            smash_env(fps, 1, SMASHJUMP_PRESSES, 1830))


# SpongeBob's bash in midair: the presses (60 fps frames, scaled), each run's keys after the quit
# presses (and z, the character switch, for Patrick).
AIRBASH_PLACE = SMASH_PLACE
AIRBASH_PRESSES = [(1560, "q", 4), (1600, "q", 4), (1650, "space", 4), (1670, "q", 4),
                   (1780, "space", 20), (1788, "q", 4), (1800, "q", 4),
                   (1900, "space", 6), (1910, "space", 4), (1920, "q", 4), (2050, "q", 4)]
AIRLEDGE_PRESSES = [(1460, "w", 100), (1551, "q", 4)]
AIRMOM_PRESSES = [(1530, "w", 70), (1560, "q", 4)]
AIRONE_PRESSES = [(1560, "q", 4), (1750, "q", 4)]
AIRFALL_PRESSES = [(1560, "q", 4), (1580, "q", 4), (1600, "q", 4), (1620, "q", 4), (1700, "q", 4)]
# The states a jump, a double jump, a fall and a bounce pass through: the air bash's sources.
AIR_STATES = ("JumpStart01", "JumpLift01", "JumpApex01", "BounceStart01", "BounceLift01",
              "BounceApex01", "DJumpStart01", "DJumpLift01", "Fall01")


def airbash_keys(presses, fps, patrick=False):
    presses = ([(650 + 25 * i, "backspace", 3) for i in range(29)] +
               ([(1450, "z", 10)] if patrick else []) + presses)
    return ",".join("%d:%s/%d" % (scaled(f, fps), key, max(2, scaled(n, fps)))
                    for f, key, n in presses)


def airbash_run(fps, config, presses, level=1, place=AIRBASH_PLACE, at=1520, patrick=False,
                last=2150, scene="PT01"):
    env = {"TSSM_TEST_PLAYERLOG": "%d-%d" % (scaled(1500 if at > 1450 else 1450, fps),
                                             scaled(last - 10, fps)),
           "TSSM_TEST_POWERUP": "%d:%d" % (scaled(1440, fps), level),
           "TSSM_TEST_PLACE": "%d:%.2f:%.2f:%.2f:%d" % ((scaled(at, fps),) + place),
           "TSSM_TEST_KEYS": airbash_keys(presses, fps, patrick)}
    return (scene, config + "[cheats]\nno_damage = on\n" +
            ("character_switch = on\n" if patrick else "") +
            "[video]\nframerate = %d\nvsync = off\n" % fps, [], scaled(last, fps), "", env)


AIRBASH_ON = "spongebob_air_bash = on\n"


def player_log(text):
    return [(int(m.group(1)), float(m.group(2)), float(m.group(3)), float(m.group(4)),
             float(m.group(5)), int(m.group(6)), m.group(7)) for m in PLAYER.finditer(text)]


def at_press(log, start, end, state, press):
    """The first row from start to end in state, if it comes on the press's frame or the next."""
    i = next((i for i in range(start, end) if log[i][6] == state), None)
    return i, i is not None and press <= log[i][0] <= press + 1


def check_smash(text, rows, on, fps, code, level=1):
    """smash_run: the smash from a fall, his double jump unused."""
    # The upgraded smash (level 2) is StunJump02/StunFall02/StunLand02, its spin Melee02.
    sfx = "02" if level > 1 else ""
    spin = "Melee02" if level > 1 else "Melee01"
    rows.add("exited by itself", code == 0, "exit %s" % code)
    rows.add("switched to Patrick", "tssm: cheats: switched to Patrick" in text)
    log = [r for r in player_log(text) if r[0] >= scaled(1555, fps)]
    smash = next((i for i, r in enumerate(log) if r[6] == "StunJump" + sfx), None)
    rows.add("the attack in the air starts the smash (StunJump%s)" % sfx,
             smash is not None and log[smash][0] <= scaled(1560, fps) + 2,
             "at frame %s" % (log[smash][0] if smash is not None else None))
    if smash is None:
        return
    land = next((i for i in range(smash, len(log)) if log[i][5] == 0), None)
    rows.add("he lands", land is not None)
    if land is None:
        return
    # Off, the smash lands (about 1633) before the later presses: the cancel's and the next come
    # during it. On, every press but the jump and attack after the landing comes in the air.
    last = scaled(1590 if not on else 1655 if level == 1 else 1640, fps)
    rows.add("the presses %s come before the landing (frame %d)" %
             ("during the smash" if not on else "in the air", log[land][0]),
             last + 2 < log[land][0])
    landing = [r[6] for r in log[land:land + max(3, scaled(6, fps))]]
    if not on:
        rows.add("the smash runs to its landing: jump and the attack change nothing",
                 all(r[6].startswith("Stun") for r in log[smash:land + 1]),
                 "states %s" % sorted(set(r[6] for r in log[smash:land + 1])))
        rows.add("the smash's own landing (StunLand%s)" % sfx, "StunLand" + sfx in landing,
                 " ".join(landing))
        return
    cancel, ok = at_press(log, smash, land, "Fall01", scaled(1575, fps))
    rows.add("jump stops the smash at once, in the air (Fall01)", ok,
             "Fall01 at %s, landing at %d" % (log[cancel][0] if cancel is not None else None,
                                              log[land][0]))
    if cancel is None:
        return
    # vel y through the cancel: the frame before it and the cancel's own differ by one frame's
    # gravity (30 units a second, at most 1.5 at 20 frames a second), not by a jump or a stop.
    before, at = log[cancel - 1][4], log[cancel][4]
    rows.add("the fall speed carries on through the cancel (vel y)",
             -1.5 <= at - before <= 0.0, "%.3f, then %.3f" % (before, at))
    after = log[cancel:land + 1]
    rows.add("no second smash before the landing (the attack during and after the spin)",
             not any(r[6].startswith("Stun") for r in after[:-1]),
             "states %s" % sorted(set(r[6] for r in after)))
    nxt = scaled(1590, fps)
    quiet = [r for r in after if r[0] < nxt]
    rises = [(a[0], b[2] - a[2]) for a, b in zip(quiet, quiet[1:]) if b[2] > a[2] + 1e-4]
    rows.add("the cancel's press is no jump: a plain fall, never rising, up to the next press",
             all(r[6] == "Fall01" for r in quiet) and not rises and
             all(r[4] <= 0.0 for r in quiet), "rises %s" % rises[:3])
    if level == 1:
        dj, ok = at_press(log, cancel, land, "DJumpStart01", nxt)
        rows.add("his double jump, unused before the smash, on the way down (DJumpStart01)",
                 ok and log[dj][4] > 0.0,
                 "at %s, vel y %s" % ((log[dj][0], log[dj][4]) if dj is not None else (None, None)))
        if dj is None:
            return
        spun, ok = at_press(log, dj, land, spin, scaled(1600, fps))
    else:
        spun, ok = at_press(log, cancel, land, spin, nxt)
    rows.add("Star Spin on the way down (%s)" % spin, ok,
             "at %s" % (log[spun][0] if spun is not None else None))
    if spun is None:
        return
    end = next((i for i in range(spun, land) if log[i][6] != spin), land)
    rest = log[end:land + 1]
    rises = [(a[0], b[2] - a[2]) for a, b in zip(rest, rest[1:]) if b[2] > a[2] + 1e-4]
    rows.add("after the spin a plain fall to the landing: one spin, no smash" +
             (", the double jump spent" if level == 1 else ""),
             end < land and all(r[6] == "Fall01" for r in rest[:-1]) and not rises,
             "spin ends at %d; states %s; rises %s" %
             (log[end][0], sorted(set(r[6] for r in rest)), rises[:3]))
    moved = ((after[-1][1] - after[0][1]) ** 2 + (after[-1][3] - after[0][3]) ** 2) ** 0.5
    rows.add("air control: the stick moves him while he falls (w held: more than 1 unit)",
             moved > 1.0 and after[-1][3] < after[0][3], "%.3f units" % moved)
    rows.add("a plain landing, not the smash's", "StunLand" + sfx not in landing and
             any(s in landing for s in ("Land01", "Run01", "Idle01", spin)), " ".join(landing))
    again = [r for r in log[land:] if r[6] == "StunJump" + sfx]
    rows.add("after the landing a jump and the attack smash again",
             bool(again) and again[0][0] >= scaled(1735, fps),
             "StunJump at %s" % (again[0][0] if again else None))


def bash_starts(log, start=0, end=None):
    """Indices of the rows where a bash starts (BbashStart01/02 after another state)."""
    end = len(log) if end is None else end
    return [i for i in range(max(1, start), end)
            if log[i][6].startswith("BbashStart") and not log[i - 1][6].startswith("BbashStart")]


def landing(log, i):
    """The first row from i on with jump state 0."""
    return next((j for j in range(i, len(log)) if log[j][5] == 0), None)


def bash_rise(log, i):
    """How far a bash starting at row i rises above where it starts, up to its end, and whether
    a long frame came in its steady climb (a step more than twice the usual one): the climb
    ends on the first frame past its time, so a long frame there overshoots, in any bash."""
    j = next((k for k in range(i, len(log)) if not log[k][6].startswith("BbashStart")), len(log))
    steps = sorted(b[2] - a[2] for a, b in zip(log[i:j], log[i + 1:j]) if b[2] - a[2] > 1e-4)
    usual = steps[len(steps) // 2] if steps else 0.0
    long_frame = any(st > 2.0 * usual for st in steps) if usual > 0.0 else False
    return max(r[2] for r in log[i:j]) - log[i][2], long_frame


def check_airbash(text, rows, on, fps, code):
    """airbash_run with AIRBASH_PRESSES. Returns the log for the comparison with --base-exe."""
    rows.add("exited by itself", code == 0, "exit %s" % code)
    log = [r for r in player_log(text) if r[0] >= scaled(1540, fps)]
    rows.add("logged", len(log) > 10)
    if len(log) <= 10:
        return log
    starts = bash_starts(log)
    ground_press = scaled(2050, fps)
    air = [i for i in starts if log[i][0] < ground_press]
    ground = [i for i in starts if log[i][0] >= ground_press]
    rows.add("the ground bash at the last press, from the ground (jump state 0 before it)",
             len(ground) == 1 and log[ground[0] - 1][5] == 0 and
             log[ground[0]][0] <= ground_press + 2,
             "bashes at %s" % [log[i][0] for i in ground])
    if not on:
        fromair = [i for i in starts if log[i - 1][6] in AIR_STATES]
        rows.add("off: no bash from the air, as the original",
                 not fromair, "bashes at %s" % [(log[i][0], log[i - 1][6]) for i in starts])
        inair = [f for f, key, _ in AIRBASH_PRESSES if key == "q" and
                 any(r[0] == scaled(f, fps) and r[6] in AIR_STATES and r[5] == 2 for r in log)]
        rows.add("off: at least four of the presses came in the air", len(inair) >= 4,
                 "in the air at %s" % inair)
        return log
    want = [(1560, ("Fall01",)), (1788, ("JumpStart01", "JumpApex01")),
            (1920, ("DJumpStart01", "DJumpLift01"))]
    got = [(log[i][0], log[i - 1][6], log[i - 1][5]) for i in air]
    rows.add("three air bashes: from the fall, a jump and a double jump, on their presses",
             len(air) == 3 and all(scaled(f, fps) <= log[i][0] <= scaled(f, fps) + 2 and
                                   log[i - 1][6] in before and log[i - 1][5] == 2
                                   for (f, before), i in zip(want, air)),
             "(frame, state before, jump state) %s" % got)
    if len(air) != 3 or len(ground) != 1:
        return log
    # Between each air bash and the next landing: no second bash (the presses during and after
    # it, and after the double jump, come before the landing).
    lands = [landing(log, i) for i in air]
    rows.add("each air bash then lands before the next one",
             all(l is not None for l in lands) and lands[0] < air[1] and lands[1] < air[2] and
             lands[2] < ground[0], "landings at %s" % [log[l][0] if l else None for l in lands])
    if any(l is None for l in lands):
        return log
    late = [(scaled(1670, fps), lands[0]), (scaled(1800, fps), lands[1])]
    rows.add("the presses after an air bash come before its landing (no second bash from them)",
             all(f + 2 < log[l][0] for f, l in late), "presses %s, landings %s" %
             ([f for f, _ in late], [log[l][0] for _, l in late]))
    dj = next((i for i in range(air[0], lands[0]) if log[i][6] == "DJumpStart01"), None)
    rows.add("his double jump, unused before the air bash, after it (DJumpStart01)",
             dj is not None and scaled(1650, fps) <= log[dj][0] <= scaled(1650, fps) + 2,
             "at %s" % (log[dj][0] if dj is not None else None))
    rises = [bash_rise(log, i) for i in air + ground]
    steady = [r for r, hitch in rises if not hitch]
    rows.add("each air bash rises as the ground bash (within 0.1 units; a bash with a long frame "
             "in its climb left out, at least two compared)",
             len(steady) >= 2 and max(steady) - min(steady) <= 0.1,
             "rises %s" % ["%.3f%s" % (r, " (long frame)" if h else "") for r, h in rises])
    return log


def compare_base(mine, base, rows, fps):
    """airfall_off against the same run of a build without the setting (airpat_on against
    airpat_off the same way).

    The game steps by the real frame time, which differs a little from run to run (two runs of
    one build too), so a fall reaches a frame a little sooner or later: the same states in the
    same order, each change within ten frames (60 fps ones: a long frame early in a jump
    changes its height, and two runs of one build differ so too), and the same place wherever both
    stand on the ground. Standing, the game picks Idle01, Inactive01 or Inactive02 at random:
    all three are Idle01 here.
    """
    if not mine or not base:
        rows.add("both runs logged", False)
        return

    def idle(anim):
        return "Idle01" if anim in ("Inactive01", "Inactive02") else anim

    def changes(log):
        out = []
        for r in log:
            if not out or (r[5], idle(r[6])) != out[-1][1]:
                out.append((r[0], (r[5], idle(r[6]))))
        return out

    last = min(mine[-1][0], base[-1][0])
    mine = [r for r in mine if r[0] <= last]
    base = [r for r in base if r[0] <= last]
    a, b = changes(mine), changes(base)
    rows.add("the same states and jump states in the same order (%d changes)" % len(a),
             [x[1] for x in a] == [x[1] for x in b],
             "first difference at %s" % (next(((x, y) for x, y in zip(a, b) if x[1] != y[1]),
                                              (len(a), len(b))),))
    if [x[1] for x in a] != [x[1] for x in b]:
        return
    slack = max(2, scaled(10, fps))
    off = max(abs(x[0] - y[0]) for x, y in zip(a, b))
    rows.add("each change within %d frames of the other build's" % slack, off <= slack,
             "at most %d frames apart" % off)
    pa = dict((r[0], r) for r in mine)
    pb = dict((r[0], r) for r in base)
    still = [f for f in sorted(set(pa) & set(pb)) if pa[f][5] == 0 and pb[f][5] == 0 and
             idle(pa[f][6]) == idle(pb[f][6]) == "Idle01"]
    far = [(f, round(max(abs(pa[f][k] - pb[f][k]) for k in (1, 2, 3)), 3)) for f in still
           if max(abs(pa[f][k] - pb[f][k]) for k in (1, 2, 3)) > 0.01]
    rows.add("the same place wherever both stand (Idle01, %d frames; within 0.01 units)" %
             len(still), len(still) > 10 and not far, "differ at %s" % far[:5])


def check_air_fall(text, rows, fps, code):
    """airfall_off: no bash from the four presses in the fall, the ground bash after it."""
    rows.add("exited by itself", code == 0, "exit %s" % code)
    log = [r for r in player_log(text) if r[0] >= scaled(1540, fps)]
    starts = bash_starts(log)
    inair = [f for f, _, _ in AIRFALL_PRESSES[:4] if
             any(r[0] == scaled(f, fps) and r[6] == "Fall01" and r[5] == 2 for r in log)]
    rows.add("the four presses in the fall came in it (Fall01)", len(inair) == 4,
             "in the fall at %s" % inair)
    p = scaled(1700, fps)
    rows.add("off: no bash in the fall, then the ground bash on the ground's press",
             len(starts) == 1 and p <= log[starts[0]][0] <= p + 2 and
             log[starts[0] - 1][5] == 0,
             "bashes %s" % [(log[i][0], log[i - 1][6]) for i in starts])
    return log


def check_air_one(text, rows, fps, code, press, before, anim, none=False):
    """One run with one or more presses: the bash at `press`, from a state in `before`."""
    rows.add("exited by itself", code == 0, "exit %s" % code)
    log = [r for r in player_log(text) if r[0] >= scaled(1455, fps)]
    starts = bash_starts(log)
    if none:
        rows.add("no bash, in the air or on the ground", not starts,
                 "bashes at %s" % [(log[i][0], log[i][6]) for i in starts])
        return
    p = scaled(press, fps)
    hit = [i for i in starts if p <= log[i][0] <= p + 2]
    if anim is None:
        rows.add("off: no bash from the press in the air, as the original",
                 not hit and not [i for i in starts if log[i][0] >= p],
                 "bashes at %s" % [(log[i][0], log[i - 1][6]) for i in starts])
        st = next((r for r in log if r[0] == p), None)
        rows.add("the press came in the air (%s)" % "/".join(before),
                 st is not None and st[6] in before and st[5] == 2,
                 "%s" % ((st[6], st[5]) if st else None,))
        return
    rows.add("the press bashes in the air (%s from %s)" % (anim, "/".join(before)),
             len(hit) == 1 and log[hit[0]][6] == anim and log[hit[0] - 1][6] in before and
             log[hit[0] - 1][5] == 2,
             "bashes %s" % [(log[i][0], log[i][6], log[i - 1][6], log[i - 1][5]) for i in starts])
    early = [i for i in starts if log[i][0] < scaled(1700, fps)]
    rows.add("one bash in the air only", len(early) == 1, "%d" % len(early))


def check_air_momentum(text, rows, fps, code, mom):
    rows.add("exited by itself", code == 0, "exit %s" % code)
    log = [r for r in player_log(text) if r[0] >= scaled(1500, fps)]
    starts = bash_starts(log)
    rows.add("the air bash at the press, from the fall",
             len(starts) == 1 and log[starts[0] - 1][6] == "Fall01" and
             scaled(1560, fps) <= log[starts[0]][0] <= scaled(1560, fps) + 2,
             "bashes %s" % [(log[i][0], log[i - 1][6]) for i in starts])
    if len(starts) != 1:
        return
    i = starts[0]
    # The bash's hover and rise: its rows until vel y first goes below 0.
    j = next((k for k in range(i, len(log)) if log[k][4] < 0.0 or
              not log[k][6].startswith("BbashStart")), len(log))
    b, e = log[i - 1], log[j - 1]
    dist = ((e[1] - b[1]) ** 2 + (e[3] - b[3]) ** 2) ** 0.5
    pre = log[i - 2]
    rx, rz = b[1] - pre[1], b[3] - pre[3]
    along = ((e[1] - b[1]) * rx + (e[3] - b[3]) * rz) / max(1e-6, (rx * rx + rz * rz) ** 0.5)
    if mom:
        rows.add("bash_momentum on: carried on more than 0.5 units the way he moved while the "
                 "air bash rises", dist > 0.5 and along > 0.99 * dist,
                 "%.3f units, %.3f along, %d rows" % (dist, along, j - i))
    else:
        rows.add("bash_momentum off: no sideways move while the air bash rises, as the original",
                 dist < 0.001, "%.4f units, %d rows" % (dist, j - i))


# Springboards (the airsb runs): 3 units over PT01's straight-up springboard 04302FE9 (its
# jump height 24, springflags 1), over JK01's aimed 44A799DA (jmpdir -0.573 0.802 -0.172,
# springflags 0) and over PT01's aimed D1C680B9 (springflags 4: control off for the bounce).
AIRSB_PLACE = (7.57, -13.75, -172.91, 180)
AIRSB_PRESSES = [(1555, "q", 4), (1560, "space", 25), (1600, "q", 4), (1628, "space", 4),
                 (1700, "q", 4)]
AIRSBAIM_PLACE = (57.36, 9.00, -23.97, 180)
AIRSBAIM_PRESSES = [(1556, "q", 4)]
AIRSBCTL_PLACE = (31.90, 6.08, 55.50, 180)
AIRSBCTL_PRESSES = [(1556, "q", 4), (1580, "q", 4), (1610, "q", 4), (1680, "q", 4)]
BOUNCE_STATES = ("BounceStart01", "BounceLift01", "BounceApex01")


def bash_end(log, i):
    """The first row after the bash starting at row i that is not a bash state."""
    return next((k for k in range(i, len(log)) if not log[k][6].startswith("BbashStart")),
                len(log))


def check_air_springboard(text, rows, on, fps, code):
    """airsb_on, airsbplain_on, airsb_off: PT01's straight-up springboard."""
    rows.add("exited by itself", code == 0, "exit %s" % code)
    log = [r for r in player_log(text) if r[0] >= scaled(1540, fps)]
    bounce = next((i for i, r in enumerate(log) if r[6] == "BounceStart01"), None)
    rows.add("the springboard bounces him (BounceStart01)", bounce is not None)
    if bounce is None:
        return
    starts = bash_starts(log)
    first = scaled(1555, fps)
    st = next((r for r in log if r[0] == first), None)
    rows.add("the first q comes in the bounce (%s, jump state 2)" % "/".join(BOUNCE_STATES),
             st is not None and st[6] in BOUNCE_STATES + ("BbashStart01",) and st[5] == 2,
             "%s" % ((st[6], st[5]) if st else None,))
    if not on:
        fromair = [i for i in starts if log[i - 1][6] in AIR_STATES]
        rows.add("off: no bash from the bounce or the air, as the original", not fromair,
                 "bashes at %s" % [(log[i][0], log[i - 1][6]) for i in starts])
        return
    b = next((i for i in starts if first <= log[i][0] <= first + 2), None)
    rows.add("q in the bounce bashes there (BbashStart01 from %s)" % "/".join(BOUNCE_STATES),
             b is not None and log[b - 1][6] in BOUNCE_STATES and log[b - 1][5] == 2,
             "bashes %s" % [(log[i][0], log[i - 1][6], log[i - 1][5]) for i in starts])
    if b is None:
        return
    e = bash_end(log, b)
    rise, long_frame = bash_rise(log, b)
    top = max(r[4] for r in log[b:e])
    rows.add("jump during the bash is no late boost: the bash's own rise (4 to 5 units) and "
             "climb (vel y below 12)", (4.0 <= rise <= 5.0 or long_frame) and top < 12.0,
             "rise %.3f%s, vel y up to %.2f" % (rise, " (long frame)" if long_frame else "",
                                                top))
    # On a springboard the landing (jump state 0) and its bounce can come in one frame: then
    # vel y turns from falling to the bounce's (more than 20 up).
    land = next((k for k in range(b + 1, len(log)) if log[k][5] == 0 or
                 (log[k - 1][4] < 0.0 and log[k][4] > 20.0)), None)
    rows.add("he lands after the bash", land is not None)
    if land is None:
        return
    rows.add("q during the bash does nothing: one bash until he lands",
             len([i for i in starts if b <= i < land]) == 1 and
             scaled(1600, fps) + 2 < log[land][0],
             "bashes before the landing at %s; landing at %d" %
             ([log[i][0] for i in starts if b <= i < land], log[land][0]))
    dj = next((i for i in range(e, land) if log[i][6] == "DJumpStart01"), None)
    rows.add("jump after the bash is his double jump (DJumpStart01), given back by the "
             "straight-up springboard",
             dj is not None and log[dj - 1][6] in ("Fall01",) + BOUNCE_STATES and
             scaled(1628, fps) <= log[dj][0] <= scaled(1628, fps) + 2,
             "at %s" % ((log[dj][0], log[dj - 1][6]) if dj is not None else None,))
    again = next((i for i in starts if i > land), None)
    rows.add("he lands on the springboard, it bounces him again and q bashes again",
             again is not None and log[again - 1][6] in BOUNCE_STATES and
             scaled(1700, fps) <= log[again][0] <= scaled(1700, fps) + 2 and
             any(r[6] == "BounceStart01" for r in log[land:again]),
             "%s" % ((log[again][0], log[again - 1][6]) if again is not None else None,))


def check_air_aimed(text, rows, mom, fps, code):
    """airsbaim_off, airsbaim_mom: JK01's aimed springboard, control on."""
    rows.add("exited by itself", code == 0, "exit %s" % code)
    rows.add("switched to SpongeBob", "tssm: cheats: switched to SpongeBob" in text)
    log = [r for r in player_log(text) if r[0] >= scaled(1540, fps)]
    starts = bash_starts(log)
    p = scaled(1556, fps)
    b = next((i for i in starts if p <= log[i][0] <= p + 2), None)
    rows.add("q in the aimed bounce bashes there (from %s)" % "/".join(BOUNCE_STATES),
             b is not None and b >= 2 and log[b - 1][6] in BOUNCE_STATES and log[b - 1][5] == 2,
             "bashes %s" % [(log[i][0], log[i - 1][6], log[i - 1][5]) for i in starts])
    if b is None or b < 2:
        return
    pre, before = log[b - 2], log[b - 1]
    tx, tz = before[1] - pre[1], before[3] - pre[3]
    rows.add("the springboard threw him sideways before the bash",
             (tx * tx + tz * tz) ** 0.5 > 0.01, "%.3f units in the last frame" %
             ((tx * tx + tz * tz) ** 0.5))
    if mom:
        j = next((k for k in range(b, len(log)) if log[k][4] < 0.0 or
                  not log[k][6].startswith("BbashStart")), len(log))
        e = log[j - 1]
    else:
        e = log[bash_end(log, b) - 1]
    dist = ((e[1] - before[1]) ** 2 + (e[3] - before[3]) ** 2) ** 0.5
    along = ((e[1] - before[1]) * tx + (e[3] - before[3]) * tz) / max(1e-6, (tx * tx + tz * tz)
                                                                       ** 0.5)
    if mom:
        rows.add("bash_momentum on: he keeps the throw, more than 3 units the way it threw him "
                 "while the bash rises", dist > 3.0 and along > 0.99 * dist,
                 "%.3f units, %.3f along" % (dist, along))
    else:
        rows.add("bash_momentum off: the bash stops the throw, no sideways move from its start "
                 "to its end", dist < 0.01, "%.4f units" % dist)


def check_air_control_off(text, rows, fps, code):
    """airsbctl: a springboard that holds his controls for its bounce."""
    rows.add("exited by itself", code == 0, "exit %s" % code)
    log = [r for r in player_log(text) if r[0] >= scaled(1540, fps)]
    starts = bash_starts(log)
    inair = [f for f, _, _ in AIRSBCTL_PRESSES[:3] if
             any(r[0] == scaled(f, fps) and r[6] in AIR_STATES and r[5] == 2 for r in log)]
    rows.add("the three presses came in the bounce", len(inair) == 3, "in it at %s" % inair)
    g = scaled(1680, fps)
    rows.add("no bash in the bounce (control off), then the ground bash after the landing",
             len(starts) == 1 and g <= log[starts[0]][0] <= g + 2 and
             log[starts[0] - 1][5] == 0,
             "bashes %s" % [(log[i][0], log[i - 1][6]) for i in starts])


def compare_smash(off, on, rows):
    """The cancel changes the state, not the fall: the same fall, the same landing.

    The smash falls by the jump's gravity and steers as a fall does, so from the cancel on vel y
    changes by the same each frame in both runs, and the cancelled fall lands when the smash
    would have. The game's step is the real frame time, which differs a little from run to run
    (most at 120 fps): a long frame changes vel y by more in that frame only, so up to two
    frames may differ, and the landings are held to one frame, not to the same place each
    frame. A long frame before the cancel (in the jump's hold, which a longer step shortens)
    can bring the runs to it at a different height or speed: the landing frames then follow
    that, not the cancel, and only the fall is compared.
    """
    if off is None or on is None:
        rows.add("both runs logged the smash", False)
        return
    cancel = next((i for i, r in enumerate(on) if r[3] == "Fall01"), None)
    offs = dict((r[0], r) for r in off)
    if cancel is None or on[cancel][0] not in offs:
        rows.add("both runs logged the frame of the cancel", False)
        return
    c, o = on[cancel], offs[on[cancel][0]]
    last = min(off[-1][0], on[-1][0]) - 1
    vel_on = dict((r[0], r[2]) for r in on[cancel:])
    frames = [f for f in range(c[0] + 1, last + 1) if f in vel_on and f - 1 in vel_on and
              f in offs and f - 1 in offs]
    differ = [f for f in frames if abs((vel_on[f] - vel_on[f - 1]) -
                                        (offs[f][2] - offs[f - 1][2])) > 0.02]
    rows.add("the cancelled fall speeds up as the smash's: vel y changes by the same each frame "
             "from the cancel to the landing (all but two frames, within 0.02)",
             len(frames) > 3 and len(differ) <= 2,
             "%d frames, differing at %s" % (len(frames), differ[:5]))
    dy, dv = o[1][1] - c[1][1], o[2] - c[2]
    same = abs(dy) <= 0.02 and abs(dv) <= 0.05
    rows.add("the cancelled fall lands when the smash would have (within a frame), where both "
             "runs reach the cancel at the same height and speed",
             not same or abs(off[-1][0] - on[-1][0]) <= 1,
             "landings at %d and %d; at the cancel %.3f and %.3f apart" %
             (off[-1][0], on[-1][0], dy, dv) +
             ("" if same else ": a long frame before it; the fall alone is compared"))


def check_smash_jump(text, rows, on, fps, code):
    """smash_jump_run: the smash after his double jump. Returns the path for compare_smash."""
    rows.add("exited by itself", code == 0, "exit %s" % code)
    rows.add("switched to Patrick", "tssm: cheats: switched to Patrick" in text)
    log = [r for r in player_log(text) if r[0] >= scaled(1645, fps)]
    dj = next((i for i, r in enumerate(log) if r[6] == "DJumpStart01"), None)
    smash = next((i for i, r in enumerate(log) if r[6] == "StunJump"), None)
    rows.add("the double jump, then the attack smashes from it (StunJump)",
             dj is not None and smash is not None and dj < smash and
             log[smash][0] <= scaled(1668, fps) + 2,
             "DJumpStart01 at %s, StunJump at %s" % (log[dj][0] if dj is not None else None,
                                                    log[smash][0] if smash is not None else None))
    if smash is None:
        return None
    land = next((i for i in range(smash, len(log)) if log[i][5] == 0), None)
    rows.add("he lands", land is not None)
    if land is None:
        return None
    rows.add("the jump after the cancel comes before the landing (frame %d)" % log[land][0],
             scaled(1685, fps) + 2 < log[land][0])
    landing = [r[6] for r in log[land:land + max(3, scaled(6, fps))]]
    path = [(r[0], (r[1], r[2], r[3]), r[4], r[6]) for r in log[smash:land + 1]]
    # No press before the landing adds speed: vel y only falls, by gravity, frame to frame.
    ups = [(b[0], round(b[4] - a[4], 3)) for a, b in zip(log[smash:land], log[smash + 1:land])
           if b[4] > a[4] + 1e-3]
    rows.add("no jump gained from any press before the landing: vel y never goes up",
             not ups, "ups %s" % ups[:3])
    if not on:
        rows.add("the smash runs to its landing: jump changes nothing",
                 all(r[6].startswith("Stun") for r in log[smash:land + 1]),
                 "states %s" % sorted(set(r[6] for r in log[smash:land + 1])))
        rows.add("the smash's own landing (StunLand)", "StunLand" in landing, " ".join(landing))
        return path
    cancel, ok = at_press(log, smash, land, "Fall01", scaled(1675, fps))
    rows.add("jump stops the smash at once, in the air (Fall01)", ok,
             "Fall01 at %s, landing at %d" % (log[cancel][0] if cancel is not None else None,
                                              log[land][0]))
    if cancel is None:
        return path
    after = log[cancel:land + 1]
    rows.add("then a plain fall to the landing: the double jump used before the smash stays "
             "used, no second smash", all(r[6] == "Fall01" for r in after[:-1]),
             "states %s" % sorted(set(r[6] for r in after)))
    rows.add("a plain landing, not the smash's", "StunLand" not in landing and
             ("Land01" in landing or "Run01" in landing or "Idle01" in landing), " ".join(landing))
    again = [r for r in log[land:] if r[6] == "StunJump"]
    rows.add("after the landing a jump and the attack smash again",
             bool(again) and again[0][0] >= scaled(1775, fps),
             "StunJump at %s" % (again[0][0] if again else None))
    return path


# The SpongeBowl's options: see the docstring. Frame numbers are 60 fps ones, scaled.
BOWL_START = 1480
BOWL_EVERY = 12
BOWL_HOLD = 3
# After the last press: every ball over by then.
BOWL_AFTER = 240
BOWL_CONFIG = {"off": "", "instant": "spongebowl_instant = on\n",
               "multi": "spongebowl_multiple = on\n",
               "both": "spongebowl_instant = on\nspongebowl_multiple = on\n"}
BOWLLOG = re.compile(r"tssm: test: frame (\d+): bowl rolling (\d+) older (\d+) released (\d+) "
                     r"hits (\d+) farthest ([\d.]+)(?: power ([\d.]+) deflects (\d+) any (\d+))?"
                     r"(?: setoff (\d+))?")
BOWL_STATES = ("Bbowl01", "BbowlStart01", "BbowlWindup01", "BbowlToss01", "BbowlRecover01")


def bowl_seconds(fps):
    return 20 if fps == 60 else 8


def bowl_end(fps):
    return BOWL_START + 60 * bowl_seconds(fps)


def bowl_presses(fps):
    return [(f, "backspace", BOWL_HOLD) for f in range(BOWL_START, bowl_end(fps), BOWL_EVERY)]


def bowl_run(fps, variant, level=1, nocopy=False, presses=None, last=None, more_env=None,
             config="", scene="PT01", damage=False, patrick=False):
    """presses: (60 fps frame, key, frames held); the spam by default. more_env's frames are the
    run's own (scaled already)."""
    if last is None:
        last = bowl_end(fps) + BOWL_AFTER + 20
    logs = "%d-%d" % (scaled(1470, fps), scaled(last - 10, fps))
    env = {"TSSM_TEST_PLAYERLOG": logs, "TSSM_TEST_BOWLLOG": logs,
           "TSSM_TEST_POWERUP": "%d:%d" % (scaled(1440, fps), level),
           "TSSM_TEST_KEYS": airbash_keys(bowl_presses(fps) if presses is None else presses, fps,
                                          patrick)}
    if nocopy:
        env["TSSM_TEST_BOWL_NOCOPY"] = "1"
    env.update(more_env or {})
    return (scene, BOWL_CONFIG[variant] + "[cheats]\n" + ("" if damage else "no_damage = on\n") +
            ("character_switch = on\n" if patrick else "") + config +
            "[video]\nframerate = %d\nvsync = off\n" % fps, [], scaled(last, fps), "", env)


def compare_bowl_starts(mine, base, rows, fps):
    """bowlup_off against the build without the settings. With the upgraded ball, a press while
    it rolls sets it off and the next bowls, so a press that lands on the frame the ball ends
    either sets it off or bowls: runs of the unmodified build differ from each other by a press
    (12 frames at 60 fps; measured, three runs of it). A press that falls the other way moves every
    later bowl by it, so two of them in one run add up: the unmodified build against itself on the
    GameCube files at 120 fps started its bowls at 2961, 3129, 3321, 3513, 3681 in one run and
    2961, 3153, 3345, 3537, 3729 in another (48 frames apart at the fifth, each wait 0 or 24 frames,
    one press, apart). So: as many bowls, give or take one, the first within a press of the other
    build's, each later one as long after the one before as in the other build, within a press, and
    the same states between them."""
    def starts(log):
        return [b[0] for a, b in zip(log, log[1:]) if b[6] == "BbowlStart01" and
                a[6] != "BbowlStart01"]
    a, b = starts(mine), starts(base)
    rows.add("the same bowls as the build without the settings, give or take one",
             bool(a) and abs(len(a) - len(b)) <= 1, "%d against %d" % (len(a), len(b)))
    slack = scaled(BOWL_EVERY, fps) + max(2, scaled(2, fps))
    waits = lambda s: [y - x for x, y in zip(s, s[1:])]
    first = [(x, y) for x, y in zip(a[:1], b[:1]) if abs(x - y) > slack]
    off = [(i + 2, x, y) for i, (x, y) in enumerate(zip(waits(a), waits(b))) if abs(x - y) > slack]
    rows.add("the first bowl within a press (%d frames) of the other build's, each later one as "
             "long after the one before, within a press" % slack, bool(a) and not first and not off,
             "first %s; waits apart (bowl, frames, other build's frames): %s" % (
                 (a[:1], b[:1]), off[:4]))
    seq = lambda log: [s for s in (r[6] for r in log) if s.startswith("Bbowl")]
    def runs(log):
        out = []
        for s in seq(log):
            if not out or out[-1] != s:
                out.append(s)
        return out
    ra, rb = runs(mine), runs(base)
    n = min(len(ra), len(rb))
    rows.add("the bowl's states in the same order (start, wind-up, toss, follow-through)",
             ra[:n] == rb[:n], "%s against %s" % (ra[:8], rb[:8]))


def bowl_log(text):
    return [(int(m.group(1)), int(m.group(2)), int(m.group(3)), int(m.group(4)), int(m.group(5)),
             float(m.group(6)), float(m.group(7) or 0), int(m.group(8) or 0),
             int(m.group(9) or 0), int(m.group(10) or 0))
            for m in BOWLLOG.finditer(text)]


def check_bowl(text, rows, fps, variant, code, nocopy=False, upgraded=False):
    """bowl_run: the spam's balls; returns (bowls released, the player log) for the comparisons."""
    rows.add("exited by itself", code == 0, "exit %s" % code)
    log = bowl_log(text)
    plog = [r for r in player_log(text) if r[0] >= scaled(1470, fps)]
    rows.add("the balls and the player logged", bool(log) and bool(plog),
             "%d and %d rows" % (len(log), len(plog)))
    if not log or not plog:
        return 0, plog
    instant = variant in ("instant", "both")
    multi = variant in ("multi", "both") and not nocopy
    secs = bowl_seconds(fps)
    released, hits = log[-1][3], log[-1][4]
    rows.add("bowls released all along: at least one each 2 s (%d in %d s)" % (released, secs),
             released >= secs // 2)
    most = max(r[1] for r in log)
    setoff = log[-1][9]
    if multi and upgraded:
        # The button follows his upgrade (iPlayerMoves.h, kMultiBowlUpgradedPressThrows): with the
        # upgraded SpongeBowl a press while his ball rolls sets it off, as in the original, so
        # "Multiple bowling balls" throws no second one while one rolls.
        rows.add("upgraded: one ball at a time, the press sets it off as the original",
                 most <= 1 and setoff >= 1, "at most %d; %d set off" % (most, setoff))
    elif multi:
        rows.add("several balls rolling at once", most >= 2, "at most %d" % most)
    else:
        rows.add("one ball at a time, as the original", most <= 1, "at most %d" % most)
    if upgraded:
        rows.add("the upgraded ball set off with the button, as the original", setoff >= 1,
                 "%d set off" % setoff)
    else:
        rows.add("the plain ball is never set off with the button, as the original", setoff == 0,
                 "%d set off" % setoff)
    rows.add("the balls hit things (at least one for every two balls)",
             hits >= max(1, released // 2), "%d hits from %d balls" % (hits, released))
    far = max(r[5] for r in log)
    rows.add("the balls roll off (more than 5 units)", far > 5.0, "farthest %.1f" % far)
    end = scaled(bowl_end(fps) + BOWL_AFTER - 20, fps)
    tail = [r for r in log if r[0] >= end]
    rows.add("4 s after the last press every ball is over, the older ones' ends too",
             bool(tail) and all(r[1] == 0 and r[2] == 0 for r in tail),
             "last row %s" % (log[-1],))
    rows.add("he is out of the bowl's states at the end", plog[-1][6] not in BOWL_STATES,
             "%s at %d" % (plog[-1][6], plog[-1][0]))
    longest, run = 0, 0
    for r in plog:
        run = run + 1 if r[6] in BOWL_STATES else 0
        longest = max(longest, run)
    rows.add("no bowl's states lasted over 3 s", longest <= scaled(180, fps),
             "longest %d frames" % longest)
    anims = dict((r[0], r[6]) for r in plog)
    rel = [log[i][0] for i in range(1, len(log)) if log[i][3] > log[i - 1][3]]
    if instant:
        rows.add("no toss: BbowlToss01 never plays", not any(r[6] == "BbowlToss01" for r in plog))
        hold = max(2, scaled(BOWL_HOLD, fps))
        ups = [scaled(f, fps) + hold for f, _, _ in bowl_presses(fps)]
        late = [f for f in rel if not any(0 <= f - u <= 2 for u in ups)]
        rows.add("each ball leaves within two frames of the button's release", not late,
                 "%d of %d late: %s" % (len(late), len(rel), late[:5]))
    else:
        tossed = [f for f in rel if any(anims.get(f - k) == "BbowlToss01" for k in (0, 1, 2))]
        rows.add("each ball leaves at the end of the toss, as the original",
                 len(tossed) == len(rel), "%d of %d" % (len(tossed), len(rel)))
    if nocopy:
        starts = [r[0] for a, r in zip(plog, plog[1:]) if r[6] == "BbowlStart01" and
                  a[6] != "BbowlStart01"]
        # The log's row is taken after the frame's updates: a ball over on the frame a bowl starts
        # (its end and the bowl's start in the same frame) is not one rolling then.
        rolling = dict((r[0], r[1]) for r in log)
        busy = [f for f in starts if rolling.get(f, 0) > 0]
        rows.add("no copy to be had: no bowl starts while a ball rolls", not busy,
                 "%d of %d bowls started with one rolling: %s" % (len(busy), len(starts), busy[:5]))
    return released, plog


# Held presses: one every 2 s, held 3, 18, 30 and 60 frames (0.05 to 1 s; the wind-up is full at
# the game's BubbleBowlTimeDelay, 0.75 s, the most power, 1.85), twice. With the bowl-aim cheat,
# held 90 and 150 frames (the wind-up lasts while the button is held).
BOWL_HOLDS = [3, 18, 30, 60] * 2
BOWL_AIM_HOLDS = [90, 150] * 2
BOWL_FULL = 1.85


def bowl_hold_every(holds):
    """Frames between presses: room for the longest hold, the toss and the follow-through."""
    return 180 if max(holds) <= 60 else 300


def bowl_hold_presses(holds):
    return [(BOWL_START + bowl_hold_every(holds) * i, "backspace", h) for i, h in enumerate(holds)]


def bowl_hold_last(holds):
    return BOWL_START + bowl_hold_every(holds) * len(holds) + 120


def bowl_releases(log):
    """(frame, power) of each bowl released."""
    return [(log[i][0], log[i][6]) for i in range(1, len(log)) if log[i][3] > log[i - 1][3]]


def press_ups(presses, fps):
    """The frame each press's button is let go (airbash_keys' timing)."""
    return [scaled(f, fps) + max(2, scaled(n, fps)) for f, _, n in presses]


def check_bowl_hold(text, rows, fps, instant, code, holds, aim):
    """bowlhold_* and bowlaim_*: one bowl a press, its power from the time held; returns the
    powers, for the comparison of instant with off."""
    rows.add("exited by itself", code == 0, "exit %s" % code)
    log = bowl_log(text)
    rows.add("the balls logged", bool(log), "%d rows" % len(log))
    if not log:
        return []
    presses = bowl_hold_presses(holds)
    rel = bowl_releases(log)
    rows.add("one bowl for each press", len(rel) == len(presses),
             "%d bowls for %d presses" % (len(rel), len(presses)))
    ups = press_ups(presses, fps)
    if instant:
        # Held past the wind-up (without the bowl-aim cheat) it is full first: the ball leaves
        # then, at the most power, as the original's wind-up ends there.
        late = [f for (f, p), u, (at, _, _) in zip(rel, ups, presses)
                if not (0 <= f - u <= 2 or
                        (not aim and scaled(at, fps) < f < u and abs(p - BOWL_FULL) < 1e-3))]
        rows.add("each ball leaves within two frames of the button's release (or, held past "
                 "the wind-up, when it is full)", not late,
                 "%d of %d late: %s" % (len(late), len(rel), late[:5]))
    else:
        anims = dict((r[0], r[6]) for r in player_log(text))
        tossed = [f for f, _ in rel if any(anims.get(f - k) == "BbowlToss01" for k in (0, 1, 2))]
        rows.add("each ball leaves at the end of the toss, as the original",
                 bool(rel) and len(tossed) == len(rel), "%d of %d" % (len(tossed), len(rel)))
        if aim:
            early = [(f, u) for (f, _), u in zip(rel, ups) if f < u]
            rows.add("with the bowl-aim cheat the wind-up lasts while the button is held: each "
                     "ball leaves after it is let go", not early, "before: %s" % early[:4])
    powers = [p for _, p in rel]
    if aim:
        rows.add("held past the wind-up with the bowl-aim cheat: the most power (%.2f)" % BOWL_FULL,
                 bool(powers) and all(abs(p - BOWL_FULL) < 1e-3 for p in powers),
                 "powers %s" % ["%.3f" % p for p in powers])
    else:
        rounds = [powers[i:i + 4] for i in range(0, len(powers), 4)]
        rows.add("a longer press, more power; held past the wind-up, the most (%.2f)" % BOWL_FULL,
                 bool(rounds) and all(len(r) == 4 and r[0] < r[1] < r[2] < r[3] and
                                      abs(r[3] - BOWL_FULL) < 1e-3 for r in rounds),
                 "powers %s" % ["%.3f" % p for p in powers])
    return powers


def compare_bowl_powers(off, on, rows, fps, holds):
    """Instant bowling's power against the original's for the same presses: the same, give or take
    a frame of the wind-up's timer each way (0.85 / 0.75 of a frame's time). The timer adds up the
    frames' measured times, so a slow frame during a press (another program busy) adds to it: at
    120 fps two presses held as long in one run measured 1.425 and 1.484. A slow frame only ever
    adds, so for each hold the least power of each run's presses is compared."""
    slack = 2 * 0.85 / 0.75 / fps + 1e-3
    apart = []
    for h in sorted(set(holds)):
        a = [p for p, x in zip(off, holds) if x == h]
        b = [p for p, x in zip(on, holds) if x == h]
        if not a or not b or abs(min(a) - min(b)) > slack:
            apart.append((h, a, b))
    rows.add("instant bowling gives each press the original's power (each hold's least within "
             "%.3f)" % slack, bool(off) and len(off) == len(on) and not apart,
             "%d and %d bowls; apart: %s" % (len(off), len(on), [
                 "held %d: %s against %s" % (h, ["%.3f" % x for x in b], ["%.3f" % x for x in a])
                 for h, a, b in apart[:4]]))


# Every ball ended where the game ends the scene's (finding the kill and free paths with balls
# out): both options on, the spam from BOWL_START, and from BOWL_CUT (3 s in) once two balls are
# out (TSSM_TEST_BOWL_GATE) the
# level is left for itself again (TSSM_TEST_SCENE, PT01: the copies are freed at its exit) or
# SpongeBob is defeated (TSSM_TEST_HEALTH 0: the game's own kill; every ball ends, then his
# reset). The spam goes on after, for the next level's bowls.
BOWL_CUT = BOWL_START + 180
BOWL_CUT_LAST = BOWL_START + 60 * 14


GATE = re.compile(r"tssm: test: frame (\d+): (\d+) SpongeBowl balls rolling \(TSSM_TEST_BOWL_GATE\)")


def check_bowl_cut(text, rows, fps, code, what):
    rows.add("exited by itself", code == 0, "exit %s" % code)
    log = bowl_log(text)
    rows.add("the balls logged", bool(log), "%d rows" % len(log))
    if not log:
        return
    gate = GATE.search(text)
    rows.add("two or more balls out when the %s comes" % what,
             gate is not None and int(gate.group(2)) >= 2,
             "%s balls at frame %s" % (gate.group(2), gate.group(1)) if gate else "no gate line")
    cut = int(gate.group(1)) if gate else scaled(BOWL_CUT, fps)
    marker = {"level change": "going to another level (TSSM_TEST_SCENE)",
              "defeat": "TSSM_TEST_HEALTH"}[what]
    at = next((i for i, l in enumerate(text.splitlines()) if marker in l), None)
    rows.add("the %s came" % what, at is not None)
    after = [r for r in log if r[0] >= cut]
    # The first frame back in play with nothing of the old balls left.
    clear = next((r for r in after if r[1] == 0 and r[2] == 0), None)
    rows.add("then every ball over (none rolling, no older one left)", clear is not None,
             "first rows after: %s" % (after[:2],))
    if clear is None:
        return
    rel_cut = clear[3]
    later = [r for r in after if r[0] > clear[0]]
    rows.add("then he bowls again: balls released, several out at once, and they hit things",
             bool(later) and later[-1][3] >= rel_cut + 3 and max(r[1] for r in later) >= 2 and
             later[-1][4] > clear[4],
             "released %d after, at most %d out, hits %d after" % (
                 later[-1][3] - rel_cut if later else 0, max([r[1] for r in later] or [0]),
                 later[-1][4] - clear[4] if later else 0))
    tail = [r for r in log if r[0] >= scaled(BOWL_CUT_LAST + BOWL_AFTER - 20, fps)]
    rows.add("4 s after the last press every ball is over", bool(tail) and
             all(r[1] == 0 and r[2] == 0 for r in tail), "last row %s" % (log[-1],))


def check_bowl_deflect(text, rows, code, on, who):
    """bowlmerv_* and bowlspin_*: older balls come at an enemy that deflects the ball; with the
    option on it deflects them too (TSSM_TEST_BOWLLOG's deflects), with it off there are none."""
    rows.add("exited by itself", code == 0, "exit %s" % code)
    log = bowl_log(text)
    rows.add("the balls logged", bool(log), "%d rows" % len(log))
    if not log:
        return
    most = max(r[1] for r in log)
    deflects = log[-1][7]
    if on:
        rows.add("several balls out at once", most >= 2, "at most %d" % most)
        rows.add("%s deflected older balls too, as the newest" % who, deflects > 0,
                 "%d frames of it" % deflects)
    else:
        rows.add("one ball at a time and no older ball to deflect", most <= 1 and deflects == 0,
                 "at most %d, deflects %d" % (most, deflects))


RUNS = {
    "points_on": ("PT03", "[gameplay]\nmanliness_max = on\n", POINTS_EVENTS, POINTS_EXIT,
                  "310,370,460,490"),
    "points_off": ("PT03", "", POINTS_EVENTS, POINTS_EXIT, "370"),
    "points_switch": ("PT03", "[gameplay]\nmanliness_max = on\n", SWITCH_EVENTS, SWITCH_EXIT,
                      ""),
    "drive_on": ("BB01", "[gameplay]\nslide_drive_health = on\n[extras]\nframe_lock = xbox\n",
                 DRIVE_EVENTS, DRIVE_EXIT, "1090,1200,1380,1700"),
    "drive_off": ("BB01", "[extras]\nframe_lock = xbox\n", DRIVE_EVENTS, DRIVE_EXIT, "1090"),
    "slide_on": ("DE02", "[gameplay]\nslide_drive_health = on\n", SLIDE_EVENTS, SLIDE_EXIT,
                 "1090"),
    "slide_off": ("DE02", "", SLIDE_EVENTS, SLIDE_EXIT, "1090"),
    "popper_on": ("PT01", "[gameplay]\npopper_sneak = on\n", [], 1650, "1600", POPPER_BEHIND),
    "popper_off": ("PT01", "", [], 1650, "1600", POPPER_BEHIND),
    "popper_front": ("PT01", "[gameplay]\npopper_sneak = on\n", [], 1650, "", POPPER_FRONT),
    "spinner_on": ("TT01", "[gameplay]\nspinner_dizzy = on\n" + SPINNER_CHEATS, [], 4400, "",
                   SPINNER_HOLD),
    "spinner_secs": ("TT01", "[gameplay]\nspinner_dizzy = on\nspinner_dizzy_seconds = 4.5\n" +
                     SPINNER_CHEATS, [], 4400, "", SPINNER_HOLD),
    "spinner_off": ("TT01", SPINNER_CHEATS, [], 4400, "", SPINNER_HOLD),
    "sound_off": ("PT03", "", SOUND_EVENTS, SOUND_EXIT, "", SOUND_ENV),
    "sound_max": ("PT03", "[gameplay]\nmanliness_max = on\n", SOUND_EVENTS, SOUND_EXIT, "",
                  SOUND_ENV),
    "sound_quiet": ("PT03", "[gameplay]\nmanliness_quiet = on\n", SOUND_EVENTS, SOUND_EXIT, "",
                    SOUND_ENV),
    "sound_max_quiet": ("PT03", "[gameplay]\nmanliness_max = on\nmanliness_quiet = on\n",
                        SOUND_EVENTS, SOUND_EXIT, "", SOUND_ENV),
    "bash_ground_on": ("PT01", "bash_momentum = on\n" + BASH_CHEATS, [], 1700, "1545",
                       BASH_GROUND),
    "bash_ground_off": ("PT01", BASH_CHEATS, [], 1700, "1545", BASH_GROUND),
    "bash_ledge_on": ("PT01", "bash_momentum = on\n" + BASH_CHEATS, [], 1700, "1540",
                      BASH_LEDGE),
    "bash_ledge_off": ("PT01", BASH_CHEATS, [], 1700, "1540", BASH_LEDGE),
    # The Cheats tab's Give points, clicked for real (TSSM_GUI_CLICK: its heading opened, the button,
    # then Resume), against the same 1,000 points and a purple shiny's 100 given as a pickup gives them.
    "give_click": ("PT03", "[cheats]\npoints_button = on\n", [], 1100, "",
                   dict(SOUND_ENV, TSSM_GUI_OPEN_AT="400", TSSM_GUI_TAB="cheats",
                        TSSM_GUI_CLICK="410:Upgrades and points,430:Give points,445:Resume")),
    "give_pickup": ("PT03", "", [(430, "give:1000"), (900, "give:100")], 1100, "", SOUND_ENV),
}
for _fps in (30, 60, 120):
    RUNS["airbash_on_%d" % _fps] = airbash_run(_fps, AIRBASH_ON, AIRBASH_PRESSES)
    RUNS["airbash_off_%d" % _fps] = airbash_run(_fps, "", AIRBASH_PRESSES)
    RUNS["airfall_off_%d" % _fps] = airbash_run(_fps, "", AIRFALL_PRESSES, last=1800)
    RUNS["airledge_on_%d" % _fps] = airbash_run(_fps, AIRBASH_ON, AIRLEDGE_PRESSES,
                                                place=(35.61, 9.80, 45.88, 180), at=1450,
                                                last=1700)
    RUNS["airledge_off_%d" % _fps] = airbash_run(_fps, "", AIRLEDGE_PRESSES,
                                                 place=(35.61, 9.80, 45.88, 180), at=1450,
                                                 last=1700)
    RUNS["airmom_on_%d" % _fps] = airbash_run(_fps, AIRBASH_ON + "bash_momentum = on\n",
                                              AIRMOM_PRESSES, last=1750)
    RUNS["airmom_off_%d" % _fps] = airbash_run(_fps, AIRBASH_ON, AIRMOM_PRESSES, last=1750)
    RUNS["airup_%d" % _fps] = airbash_run(_fps, AIRBASH_ON, AIRONE_PRESSES, level=2, last=1850)
    RUNS["airupoff_%d" % _fps] = airbash_run(_fps, AIRBASH_ON + "[upgrades]\nbash_off = on\n[game]\n",
                                             AIRONE_PRESSES, level=2, last=1850)
    RUNS["airnone_%d" % _fps] = airbash_run(_fps, AIRBASH_ON, AIRONE_PRESSES, level=0, last=1850)
    RUNS["airpat_on_%d" % _fps] = airbash_run(_fps, AIRBASH_ON, AIRBASH_PRESSES, patrick=True)
    RUNS["airpat_off_%d" % _fps] = airbash_run(_fps, "", AIRBASH_PRESSES, patrick=True)
    RUNS["airsb_on_%d" % _fps] = airbash_run(_fps, AIRBASH_ON + "springboard_boost = 50\n",
                                             AIRSB_PRESSES, place=AIRSB_PLACE, last=1800)
    RUNS["airsbplain_on_%d" % _fps] = airbash_run(_fps, AIRBASH_ON, AIRSB_PRESSES,
                                                  place=AIRSB_PLACE, last=1800)
    RUNS["airsb_off_%d" % _fps] = airbash_run(_fps, "springboard_boost = 50\n", AIRSB_PRESSES,
                                              place=AIRSB_PLACE, last=1800)
    RUNS["airsbaim_off_%d" % _fps] = airbash_run(_fps, AIRBASH_ON, AIRSBAIM_PRESSES,
                                                 place=AIRSBAIM_PLACE, patrick=True, last=1700,
                                                 scene="JK01")
    RUNS["airsbaim_mom_%d" % _fps] = airbash_run(_fps, AIRBASH_ON + "bash_momentum = on\n",
                                                 AIRSBAIM_PRESSES, place=AIRSBAIM_PLACE,
                                                 patrick=True, last=1700, scene="JK01")
    RUNS["airsbctl_%d" % _fps] = airbash_run(_fps, AIRBASH_ON, AIRSBCTL_PRESSES,
                                             place=AIRSBCTL_PLACE, last=1750)
for _fps in (30, 60, 120):
    for _variant in ("off", "instant", "multi", "both"):
        RUNS["bowl_%s_%d" % (_variant, _fps)] = bowl_run(_fps, _variant)
    for _variant in ("off", "instant", "multi", "both"):
        RUNS["bowlup_%s_%d" % (_variant, _fps)] = bowl_run(_fps, _variant, level=2)
    for _variant in ("off", "instant"):
        RUNS["bowlhold_%s_%d" % (_variant, _fps)] = bowl_run(
            _fps, _variant, presses=bowl_hold_presses(BOWL_HOLDS), last=bowl_hold_last(BOWL_HOLDS))
RUNS["bowlnocopy_60"] = bowl_run(60, "both", nocopy=True)
for _variant in ("off", "instant"):
    RUNS["bowlaim_%s_60" % _variant] = bowl_run(
        60, _variant, presses=bowl_hold_presses(BOWL_AIM_HOLDS),
        last=bowl_hold_last(BOWL_AIM_HOLDS), config="bowl_aim = on\n")
BOWL_CUT_PRESSES = [(f, "backspace", BOWL_HOLD) for f in range(BOWL_START, BOWL_CUT_LAST, BOWL_EVERY)]
RUNS["bowlscene_60"] = bowl_run(60, "both", presses=BOWL_CUT_PRESSES,
                                last=BOWL_CUT_LAST + BOWL_AFTER + 20,
                                more_env={"TSSM_TEST_SCENE": "%d:PT01" % BOWL_CUT,
                                          "TSSM_TEST_BOWL_GATE": "2"})
RUNS["bowldefeat_60"] = bowl_run(60, "both", presses=BOWL_CUT_PRESSES,
                                 last=BOWL_CUT_LAST + BOWL_AFTER + 20, damage=True,
                                 more_env={"TSSM_TEST_HEALTH": "%d:0" % BOWL_CUT,
                                           "TSSM_TEST_BOWL_GATE": "2"})
# The deflecting enemies: SpongeBob put facing it every 2 s (TSSM_TEST_FACE), the spam meanwhile.
# PT01's Mervyn 47C9E046 waits hidden for its trigger: told to pop out (TSSM_TEST_EVENT scare)
# with SpongeBob put down by it; the bowling starts 2 s later, when it hovers. The Spinner from 13
# units (the balls roll longer, so more are out when one reaches it).
BOWL_FACE_FIRST = 1600
BOWL_FACE_LAST = BOWL_FACE_FIRST + 60 * 20
BOWL_FACE_PRESSES = [(f, "backspace", BOWL_HOLD) for f in range(BOWL_FACE_FIRST, BOWL_FACE_LAST,
                                                                 BOWL_EVERY)]
for _variant in ("off", "both"):
    RUNS["bowlmerv_%s_60" % _variant] = bowl_run(
        60, _variant, presses=BOWL_FACE_PRESSES, last=BOWL_FACE_LAST + 60,
        more_env={"TSSM_TEST_PLACE": MERVYN_PLACE, "TSSM_TEST_EVENT": "1455:%s:scare" % MERVYN,
                  "TSSM_TEST_FACE": "%d-%d/120:%s:%.1f" % (BOWL_FACE_FIRST, BOWL_FACE_LAST,
                                                          MERVYN, MERVYN_DIST)})
    RUNS["bowlspin_%s_60" % _variant] = bowl_run(
        60, _variant, presses=BOWL_FACE_PRESSES, last=BOWL_FACE_LAST + 60, scene="TT01",
        patrick=True,
        more_env={"TSSM_TEST_FACE": "%d-%d/120:%s:13.0" % (BOWL_FACE_FIRST - 10, BOWL_FACE_LAST,
                                                          SPINNER.lower())})
for _fps in (30, 60, 120):
    RUNS["smash_off_%d" % _fps] = smash_run(_fps, False)
    RUNS["smash_on_%d" % _fps] = smash_run(_fps, True)
    RUNS["smashup_off_%d" % _fps] = smash_run(_fps, False, 2)
    RUNS["smashup_on_%d" % _fps] = smash_run(_fps, True, 2)
    RUNS["smashjump_off_%d" % _fps] = smash_jump_run(_fps, False)
    RUNS["smashjump_on_%d" % _fps] = smash_jump_run(_fps, True)
# Each muted run and the run with the same cap and the sound on.
SOUND_PAIRS = [("sound_off", "sound_quiet"), ("sound_max", "sound_max_quiet")]


def counter_plays(played, counter, first, last):
    """How many of the counter's sounds played in the frame lines after first, up to last."""
    return len([1 for f, p in played if p in counter and first < f <= last])


def check_give(name, s, played, counter, text, rows, code):
    rows.add("exited by itself", code == 0, "exit %s" % code)
    if not all(f in s for f in (420, 890, 1090)):
        rows.add("state logged", False)
        return
    rows.add("the counter's sound groups are named", bool(counter), "sounds %s" % sorted(counter))
    if name == "give_click":
        rows.add("the heading and the button clicked for real, the points given from the tab",
                 "'Give points' drawn" in text and "(enabled)" in text and
                 "1000 Manliness Points given from the tab" in text)
    got = (s[420]["points"], s[890]["points"], s[1090]["points"])
    want = (0, 1000, 1000 if name == "give_click" else 1100)
    rows.add("points %s" % "/".join(str(w) for w in want), got == want, "got %s" % (got,))
    rows.add("the HUD counted up to 1000 by frame 890", s[890]["hud"] == "1000", "HUD '%s'" % s[890]["hud"])
    rows.add("the counter's sounds played for the 1,000 (a start sound, then a tick at most every 0.05 s)",
             counter_plays(played, counter, 420, 890) > 1,
             "%d plays, %d asked" % (counter_plays(played, counter, 420, 890), s[890]["sounds"] - s[420]["sounds"]))


def compare_give(click, pickup, counter, rows):
    """Give points sounds as the same 1,000 points from a pickup do; a purple shiny's 100 for scale."""
    a = counter_plays(click[1], counter, 420, 890)
    b = counter_plays(pickup[1], counter, 420, 890)
    c = counter_plays(pickup[1], counter, 890, 1090)
    rows.add("Give points: as many of the counter's sounds as 1,000 points from a pickup (within 5)",
             abs(a - b) <= 5, "%d against %d; a purple shiny's 100: %d" % (a, b, c))


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--exe", required=True)
    ap.add_argument("--assets", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--runs", default=",".join(RUNS))
    ap.add_argument("--timeout", type=int, default=150)
    ap.add_argument("--base-exe", help="a build without the air bash (or the SpongeBowl's options): "
                    "each airfall_off, bowl_off and bowlup_off run is "
                    "run with it too and compared frame by frame")
    args = ap.parse_args()

    all_rows = []
    sound = {}
    smash = {}
    air = {}
    bowl = {}
    counter = set()
    for name in args.runs.split(","):
        scene, config, events, exit_after, capture = RUNS[name][:5]
        extra = RUNS[name][5] if len(RUNS[name]) > 5 else None
        folder = os.path.join(args.out, name)
        code, text, secs = run_game(os.path.abspath(args.exe), args.assets, folder, scene, config,
                                    events, exit_after, capture, args.timeout, extra)
        s = states(text)
        rows = Rows(name)
        if name.startswith("sound"):
            played, named = plays(text)
            counter |= named
            sound[name] = (s, played)
            check_sound(s, played, named, rows, "_max" in name, name.endswith("quiet"), code)
        elif name == "points_switch":
            rows.add("exited by itself", code == 0, "exit %s" % code)
            got = [s.get(f, {}).get("points") for f in (310, 370, 400, 430)]
            rows.add("cap, then off: a pickup and the event give 99,999",
                     got == [CAP, 99999, 99999, 99999], "points %s" % got)
            rows.add("the HUD shows 99999 at the end", s.get(470, {}).get("hud") == "99999",
                     "HUD '%s'" % s.get(470, {}).get("hud"))
        elif name.startswith("popper"):
            check_popper(text, rows, name != "popper_on", code)
        elif name.startswith("airbash"):
            fps = int(name.rsplit("_", 1)[1])
            air[name] = check_airbash(text, rows, "_on_" in name, fps, code)
        elif name.startswith("bowlhold") or name.startswith("bowlaim"):
            fps = int(name.rsplit("_", 1)[1])
            aim = name.startswith("bowlaim")
            bowl[name] = (check_bowl_hold(text, rows, fps, "_instant_" in name, code,
                                          BOWL_AIM_HOLDS if aim else BOWL_HOLDS, aim), None)
        elif name in ("bowlscene_60", "bowldefeat_60"):
            check_bowl_cut(text, rows, 60, code,
                           "level change" if name == "bowlscene_60" else "defeat")
        elif name.startswith("bowlmerv") or name.startswith("bowlspin"):
            check_bowl_deflect(text, rows, code, "_both_" in name,
                               "Mervyn" if name.startswith("bowlmerv") else "the Spinner")
        elif name.startswith("bowl"):
            fps = int(name.rsplit("_", 1)[1])
            variant = "both" if name.startswith("bowlnocopy") else name.split("_")[1]
            bowl[name] = check_bowl(text, rows, fps, variant, code,
                                    nocopy=name.startswith("bowlnocopy"),
                                    upgraded=name.startswith("bowlup"))
            if args.base_exe and variant == "off":
                bcode, btext, _ = run_game(os.path.abspath(args.base_exe), args.assets,
                                           folder + "-base", scene, config, events, exit_after,
                                           capture, args.timeout, extra)
                rows.add("the build without the settings exited by itself", bcode == 0,
                         "exit %s" % bcode)
                base = [r for r in player_log(btext) if r[0] >= scaled(1470, fps)]
                if name.startswith("bowlup"):
                    compare_bowl_starts(bowl[name][1], base, rows, fps)
                else:
                    compare_base(bowl[name][1], base, rows, fps)
        elif name.startswith("airfall"):
            fps = int(name.rsplit("_", 1)[1])
            mine = check_air_fall(text, rows, fps, code)
            if args.base_exe:
                bcode, btext, _ = run_game(os.path.abspath(args.base_exe), args.assets,
                                           folder + "-base", scene, config, events, exit_after,
                                           capture, args.timeout, extra)
                rows.add("the build without the setting exited by itself", bcode == 0,
                         "exit %s" % bcode)
                base = [r for r in player_log(btext) if r[0] >= scaled(1540, fps)]
                compare_base(mine, base, rows, fps)
        elif name.startswith("airledge"):
            fps = int(name.rsplit("_", 1)[1])
            check_air_one(text, rows, fps, code, 1551, ("Fall01",),
                          "BbashStart01" if "_on_" in name else None)
        elif name.startswith("airmom"):
            fps = int(name.rsplit("_", 1)[1])
            check_air_momentum(text, rows, fps, code, "_on_" in name)
        elif name.startswith("airup") or name.startswith("airnone"):
            fps = int(name.rsplit("_", 1)[1])
            check_air_one(text, rows, fps, code, 1560, ("Fall01",),
                          "BbashStart02" if name.startswith("airup_") else "BbashStart01",
                          none=name.startswith("airnone"))
        elif name.startswith("airsbaim"):
            fps = int(name.rsplit("_", 1)[1])
            check_air_aimed(text, rows, "_mom_" in name, fps, code)
        elif name.startswith("airsbctl"):
            fps = int(name.rsplit("_", 1)[1])
            check_air_control_off(text, rows, fps, code)
        elif name.startswith("airsb"):
            fps = int(name.rsplit("_", 1)[1])
            check_air_springboard(text, rows, "_on_" in name, fps, code)
        elif name.startswith("airpat"):
            fps = int(name.rsplit("_", 1)[1])
            rows.add("exited by itself", code == 0, "exit %s" % code)
            rows.add("switched to Patrick", "tssm: cheats: switched to Patrick" in text)
            log = [r for r in player_log(text) if r[0] >= scaled(1540, fps)]
            rows.add("Patrick: no bash state", log and not any("Bbash" in r[6] for r in log),
                     "%d rows" % len(log))
            air[name] = log
        elif name.startswith("smashjump"):
            fps = int(name.rsplit("_", 1)[1])
            smash[name] = check_smash_jump(text, rows, "_on_" in name, fps, code)
        elif name.startswith("smash"):
            fps = int(name.rsplit("_", 1)[1])
            check_smash(text, rows, "_on_" in name, fps, code,
                        2 if name.startswith("smashup") else 1)
        elif name.startswith("bash"):
            check_bash(text, rows, name.endswith("_on"), code, "_ledge" in name)
        elif name.startswith("spinner"):
            seconds = {"spinner_on": 10.0, "spinner_secs": 4.5}.get(name)
            check_spinner(text, rows, seconds, code)
        elif name.startswith("points"):
            rows.add("exited by itself", code == 0, "exit %s" % code)
            check_points(s, rows, name.endswith("_on"))
        elif name.startswith("give"):
            played, named = plays(text)
            counter |= named
            sound[name] = (s, played)
            check_give(name, s, played, named, text, rows, code)
        else:
            check_vehicle(s, rows, name.endswith("_on"), name.startswith("drive"), code)
        print("%s: %.0f s" % (name, secs))
        for run, what, ok, detail in rows.rows:
            print("  %s  %s%s" % ("PASS" if ok else "FAIL", what, " (%s)" % detail if detail else ""))
        all_rows += rows.rows
    for loud, quiet in SOUND_PAIRS:
        if loud in sound and quiet in sound:
            rows = Rows("%s/%s" % (loud, quiet))
            compare_sound(sound[loud], sound[quiet], counter, rows)
            print("%s/%s:" % (loud, quiet))
            for run, what, ok, detail in rows.rows:
                print("  %s  %s%s" % ("PASS" if ok else "FAIL", what,
                                      " (%s)" % detail if detail else ""))
            all_rows += rows.rows
    for fps in (30, 60, 120):
        off, on = "smashjump_off_%d" % fps, "smashjump_on_%d" % fps
        if off in smash and on in smash:
            rows = Rows("%s/%s" % (off, on))
            compare_smash(smash[off], smash[on], rows)
            print("%s/%s:" % (off, on))
            for run, what, ok, detail in rows.rows:
                print("  %s  %s%s" % ("PASS" if ok else "FAIL", what,
                                      " (%s)" % detail if detail else ""))
            all_rows += rows.rows
    for fps in (30, 60, 120):
        off, on = "airpat_off_%d" % fps, "airpat_on_%d" % fps
        if off in air and on in air:
            rows = Rows("%s/%s" % (off, on))
            compare_base(air[on], air[off], rows, fps)
            print("%s/%s:" % (off, on))
            for run, what, ok, detail in rows.rows:
                print("  %s  %s%s" % ("PASS" if ok else "FAIL", what,
                                      " (%s)" % detail if detail else ""))
            all_rows += rows.rows
    for fps in (30, 60, 120):
        for up in ("", "up"):
            off, on = "bowl%s_off_%d" % (up, fps), "bowl%s_instant_%d" % (up, fps)
            if off in bowl and on in bowl:
                rows = Rows("%s/%s" % (off, on))
                rows.add("instant bowling releases more bowls in the same time",
                         bowl[on][0] > bowl[off][0], "%d against %d" % (bowl[on][0], bowl[off][0]))
                print("%s/%s:" % (off, on))
                for run, what, ok, detail in rows.rows:
                    print("  %s  %s%s" % ("PASS" if ok else "FAIL", what,
                                          " (%s)" % detail if detail else ""))
                all_rows += rows.rows
    for off, on in [("bowlhold_off_%d" % f, "bowlhold_instant_%d" % f) for f in (30, 60, 120)] + \
            [("bowlaim_off_60", "bowlaim_instant_60")]:
        if off in bowl and on in bowl:
            fps = int(off.rsplit("_", 1)[1])
            rows = Rows("%s/%s" % (off, on))
            compare_bowl_powers(bowl[off][0], bowl[on][0], rows, fps,
                                BOWL_AIM_HOLDS if off.startswith("bowlaim") else BOWL_HOLDS)
            print("%s/%s:" % (off, on))
            for run, what, ok, detail in rows.rows:
                print("  %s  %s%s" % ("PASS" if ok else "FAIL", what,
                                      " (%s)" % detail if detail else ""))
            all_rows += rows.rows
    if "give_click" in sound and "give_pickup" in sound:
        rows = Rows("give_click/give_pickup")
        compare_give(sound["give_click"], sound["give_pickup"], counter, rows)
        print("give_click/give_pickup:")
        for run, what, ok, detail in rows.rows:
            print("  %s  %s%s" % ("PASS" if ok else "FAIL", what, " (%s)" % detail if detail else ""))
        all_rows += rows.rows
    failed = [r for r in all_rows if not r[2]]
    print("%d rows, %d failed" % (len(all_rows), len(failed)))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
