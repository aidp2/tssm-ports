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
               number (also where an F32 cannot hold it), and the upgrade count stays at 14.
  points_off   the same requests with it off: every total stops at 99,999, as the original.
  points_switch  on, the points at the cap, then switched off: a pickup and the event bring them
               to 99,999 (no wrap past the counter's limit).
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
                    r"hud '([^']*)' car (-?\d+)")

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
            "car": int(g[5])})
    return out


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
        # At once: 10 frames after each request the HUD has the exact total.
        for frame, total in want:
            hud = s[frame]["hud"]
            rows.add("frame %d: the HUD shows %d" % (frame, total), hud == str(total),
                     "HUD '%s'" % hud)
    else:
        # Counting, as the original: the last total is reached by the end.
        last = max(s)
        rows.add("the HUD's count ends at the total", s[last]["hud"] == "7",
                 "frame %d HUD '%s'" % (last, s[last]["hud"]))
    top = s[370]
    rows.add("at the cap: 14 upgrade ranges, no more", top["range"] == 14,
             "range %d skill %d" % (top["range"], top["skill"]))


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
    "bash_ground_on": ("PT01", "bash_momentum = on\n" + BASH_CHEATS, [], 1700, "1545",
                       BASH_GROUND),
    "bash_ground_off": ("PT01", BASH_CHEATS, [], 1700, "1545", BASH_GROUND),
    "bash_ledge_on": ("PT01", "bash_momentum = on\n" + BASH_CHEATS, [], 1700, "1540",
                      BASH_LEDGE),
    "bash_ledge_off": ("PT01", BASH_CHEATS, [], 1700, "1540", BASH_LEDGE),
}


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--exe", required=True)
    ap.add_argument("--assets", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--runs", default=",".join(RUNS))
    ap.add_argument("--timeout", type=int, default=150)
    args = ap.parse_args()

    all_rows = []
    for name in args.runs.split(","):
        scene, config, events, exit_after, capture = RUNS[name][:5]
        extra = RUNS[name][5] if len(RUNS[name]) > 5 else None
        folder = os.path.join(args.out, name)
        code, text, secs = run_game(os.path.abspath(args.exe), args.assets, folder, scene, config,
                                    events, exit_after, capture, args.timeout, extra)
        s = states(text)
        rows = Rows(name)
        if name == "points_switch":
            rows.add("exited by itself", code == 0, "exit %s" % code)
            got = [s.get(f, {}).get("points") for f in (310, 370, 400, 430)]
            rows.add("cap, then off: a pickup and the event give 99,999",
                     got == [CAP, 99999, 99999, 99999], "points %s" % got)
            rows.add("the HUD shows 99999 at the end", s.get(470, {}).get("hud") == "99999",
                     "HUD '%s'" % s.get(470, {}).get("hud"))
        elif name.startswith("popper"):
            check_popper(text, rows, name != "popper_on", code)
        elif name.startswith("bash"):
            check_bash(text, rows, name.endswith("_on"), code, "_ledge" in name)
        elif name.startswith("spinner"):
            seconds = {"spinner_on": 10.0, "spinner_secs": 4.5}.get(name)
            check_spinner(text, rows, seconds, code)
        elif name.startswith("points"):
            rows.add("exited by itself", code == 0, "exit %s" % code)
            check_points(s, rows, name.endswith("_on"))
        else:
            check_vehicle(s, rows, name.endswith("_on"), name.startswith("drive"), code)
        print("%s: %.0f s" % (name, secs))
        for run, what, ok, detail in rows.rows:
            print("  %s  %s%s" % ("PASS" if ok else "FAIL", what, " (%s)" % detail if detail else ""))
        all_rows += rows.rows
    failed = [r for r in all_rows if not r[2]]
    print("%d rows, %d failed" % (len(all_rows), len(failed)))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
