#!/usr/bin/env python3
"""Scripted runs of Enhancements > Challenges (src/SB/Core/pc/iChallenges.h).

    python tools/challenge_runs.py --exe build-pc/tssm.exe --assets DIR --out DIR [--runs LIST]
        [--lock DIR] [--rescore] [--fixture-save FILE]

Each run boots tssm.exe straight into a level with a config.ini, save folder and log of its own
in --out. TSSM_TEST_CHALLENGE drives it: task:<n> finishes Mindy's tasks before n and starts her
talk for task n, ring puts the player through the ring to pass, goto:<name> puts the player at a
scene object (a lap trigger, a checkpoint, a finish line), after:<name> makes the ring right after
a scene object the one to pass, fail fails the running ring challenge as a ring running out does,
spongebob makes the player SpongeBob. A presses go through Mindy's talk.
TSSM_TEST_CHALLENGELOG logs every 10 frames (5 in the rs_* runs): the ring control's state, the
ring to pass, how many show, the clock, the checkpoint, the lap triggers and counter, Mindy's five
tasks, the two race timers, the level's records, the token count, the player's speed along the
ground and the ring's time. The rows below are checked from that log. --rescore checks the logs
already in --out again without running the game.

  off          BB01's ring challenge with every option off: one ring shows, it turns red and runs
               out, and nothing of the options is logged.
  next5        rings.next_rings = 5, the most: five rings show; fifteen rings passed. Frame 985
               is taken by Seashell Park, past ring 15, where the course bends: ring 16 bright,
               the ones after it darker (with the setting at 1 only ring 16 shows there).
  nolimit      rings.no_time_limit: the first ring waits 12 s without turning red, the clock runs,
               then all 68 rings are passed: the finish and a best time. Frames 1500 and 1960.
  cp_bb01      rings.checkpoints: seven rings, then the first lap trigger; the next ring runs out
               and the challenge restarts there with ring 8, the next lap trigger on and the lap
               counter at 5.
  cp_clock     checkpoints and no time limit: the same checkpoint, then the Patty Wagon wrecked;
               the clock is not put back at the restart (the time before the wreck counts).
  cp_de02      DE02, sliding, checkpoints: three rings, then CHECKPOINT_TRIG_00; the next ring runs
               out and the slide restarts at its flag with ring 4.
  both         time.show_both: BB01's Time Challenge; frame 1000 shows Macho Time's time below the
               two timer boxes.
  tokens       time.both_tokens: BB01's Time Challenge won in a few seconds (the lap triggers, then
               the finish), Macho Time marked won; then Mindy's Macho Time talk gives its token.
               The mark stays until a level starts with Macho Time done.
  tokens_de02  the same in DE02 (sliding): the finish line's own script (RACE_2_END_SCRIPT_W,
               which its trigger runs) a few seconds into the Time Challenge, then Macho Time's
               token.
  rs_bb01, rs_tt02, rs_de02, rs_sc02, rs_tr01
               rings.checkpoints' restart in each level type: the ring after the level's first
               checkpoint becomes the one to pass, the player goes through the checkpoint, the
               ring fails; the restart is at that ring, which gets its extra time on top of its
               own, and the time lost getting going after the restart (measure()) is within it.
  sonic        rings.no_time_limit in BB03's Sonic Wave ring challenge (SpongeBob, the guitar
               given, the challenge's start script run): while the wave flies its own time (6 s)
               stays full, the clock runs and no ring turns red. Unsteered, the wave hits the
               scenery after a few seconds, which still ends it.
  leave_bb01, leave_de02
               rings.checkpoints, a checkpoint taken, then Mindy's Time Challenge talk while the
               rings run (as a replay of another challenge would start it): the ring challenge
               ends, the level's checkpoint is put back, and in DE02 the checkpoint triggers are
               switched off again.
  slot_win, slot_token
               the records file beside a real save slot (--fixture-save is copied into slot A1;
               slot:0:0 puts it in use as the load screen does): slot_win wins the Time Challenge
               under Macho Time's time, which writes SpongeBobMovie01.challenges; slot_token
               starts the game again with that save folder, reads the mark back from the file and
               gets the token from Mindy; then tssm --delete-save A1 removes the file with the
               save. Run them in that order.

--gc-assets runs next5, cp_bb01, rs_de02, both and tokens again with the GameCube files (suffix _gc).
Run it under the GPU lock when other jobs use the GPU (--lock: a folder made while a run holds
it). Exits 0 when every row passed. Only the Python standard library is used.
"""

import argparse
import json
import os
import re
import subprocess
import sys
import time

LOG = re.compile(
    r"tssm: test: frame (\d+): rings (-?\d+) active (-?\d+) of (\d+) shown (\d+) ring (\S+) "
    r"clock ([\d.]+)( running)? cp (\d+)/([\d.]+) player \(([-\d.]+), ([-\d.]+), ([-\d.]+)\) "
    r"checkpoint \(([-\d.]+), ([-\d.]+), ([-\d.]+)\) laps ([0-9A-F]+) counter (-?\d+) "
    r"tasks (\S+) timers ([-\d.]+)/(-?\d+) ([-\d.]+)/(-?\d+) best ([\d.]+) held (\d) "
    r"tokens (\d+) cruise (\d) char (\d+)(?: speed ([\d.]+) ringtime ([\d.]+)/([\d.]+))?(?: wave ([\d.]+))?(?: cptrigs (-?\d+))?")

A_TALK = ",".join("%d:a/4" % f for f in range(400, 760, 40))


def presses(first, last, step=40):
    return ",".join("%d:a/4" % f for f in range(first, last, step))


def rings(first, count, step=3):
    return ["%d:ring" % (first + step * i) for i in range(count)]


RUNS = {
    "off": dict(scene="BB01", config="", events=["200:task:3"], input=A_TALK, exit=1500,
                capture="1000"),
    "next5": dict(scene="BB01", config="[rings]\nnext_rings = 5\n",
                  events=["200:task:3"] + rings(900, 15), input=A_TALK, exit=1000,
                  capture="985",
                  env={"TSSM_TEST_PLACE": "955:-195:16:150:-95", "TSSM_TEST_HOLD": "955-995"}),
    "nolimit": dict(scene="BB01", config="[rings]\nno_time_limit = on\n",
                    events=["200:task:3"] + rings(1600, 80, 4), input=A_TALK, exit=2000,
                    capture="1500,1960"),
    "cp_bb01": dict(scene="BB01", config="[rings]\ncheckpoints = on\n",
                    events=["200:task:3"] + rings(880, 7) + ["905:goto:LAPCOUNTER_TRIG_01"],
                    input=A_TALK, exit=2400, capture="1300,2200"),
    "cp_clock": dict(scene="BB01", config="[rings]\ncheckpoints = on\nno_time_limit = on\n",
                     events=["200:task:3"] + rings(880, 7) + ["905:goto:LAPCOUNTER_TRIG_01"],
                     input=A_TALK, exit=1900, capture="1700",
                     env={"TSSM_TEST_CHEAT": "1000:carhit,1090:carhit,1180:carhit"}),
    "cp_de02": dict(scene="DE02", config="[rings]\ncheckpoints = on\n",
                    events=["200:task:3"] + rings(880, 3) + ["892:goto:CHECKPOINT_TRIG_00"],
                    input=A_TALK, exit=2000, capture="1900"),
    "both": dict(scene="BB01", config="[time]\nshow_both = on\n", events=["200:task:2"],
                 input=A_TALK, exit=1010, capture="1000"),
    "tokens": dict(scene="BB01", config="[time]\nboth_tokens = on\n",
                   events=["200:task:2"] +
                   ["%d:goto:LAPCOUNTER_TRIG_%02d" % (900 + 20 * i, i + 1) for i in range(6)] +
                   ["1030:goto:RACE_2_WIN_TRIG", "2000:task:4"],
                   input=A_TALK + "," + presses(1100, 1500) + "," + presses(2100, 2500),
                   exit=2900, capture="1040,2150"),
    "tokens_de02": dict(scene="DE02", config="[time]\nboth_tokens = on\n",
                        events=["200:task:2", "2000:task:4"],
                        input=A_TALK + "," + presses(1100, 1500) + "," + presses(2100, 2500),
                        exit=2900, capture="1010",
                        env={"TSSM_TEST_SEND": "1000:RACE_2_END_SCRIPT_W"}),
    "sonic": dict(scene="BB03", config="[rings]\nno_time_limit = on\n",
                  events=["600:spongebob"], input=presses(200, 600, 60), exit=1900,
                  capture="1000,1500",
                  env={"TSSM_TEST_POWERUP": "650:1", "TSSM_TEST_SEND": "700:CHALLENGE_START_SCRIPT"}),
    # A ring challenge left for another of Mindy's challenges (her Time Challenge talk
    # while the rings run, as a replay from the menu would start it): the session ends,
    # the level's checkpoint is put back and, sliding, the checkpoint triggers are off.
    "leave_bb01": dict(scene="BB01", config="[rings]\ncheckpoints = on\n",
                       events=["200:task:3"] + rings(880, 7) +
                       ["905:goto:LAPCOUNTER_TRIG_01", "1000:task:2"],
                       input=A_TALK + "," + presses(1100, 1400), exit=1500, capture="1450"),
    "leave_de02": dict(scene="DE02", config="[rings]\ncheckpoints = on\n",
                       events=["200:task:3"] + rings(880, 3) +
                       ["892:goto:CHECKPOINT_TRIG_00", "1000:task:2"],
                       input=A_TALK + "," + presses(1100, 1400), exit=1500, capture="1450"),
    # The records file beside a real slot (--fixture-save, copied into slot A1): slot_win
    # wins the Time Challenge under Macho Time's time with slot A1 in use, which writes
    # SpongeBobMovie01.challenges; slot_token, a new start of the game and the level with
    # the same save folder, reads the mark back and Mindy gives Macho Time's token; then
    # the slot is deleted with the game's own --delete-save, which removes the file.
    "slot_win": dict(scene="BB01", config="[time]\nboth_tokens = on\n", fixture=True,
                     events=["150:slot:0:0", "200:task:2"] +
                     ["%d:goto:LAPCOUNTER_TRIG_%02d" % (900 + 20 * i, i + 1) for i in range(6)] +
                     ["1030:goto:RACE_2_WIN_TRIG"],
                     input=A_TALK, exit=1200, capture="1040"),
    "slot_token": dict(scene="BB01", config="[time]\nboth_tokens = on\n", save_of="slot_win",
                       events=["150:slot:0:0", "200:task:4"], input=A_TALK, exit=1300,
                       capture="900", delete="A1"),
}

# The slot runs' save file and the records file beside it (slot A1, TSSM_SAVE_DIR's
# own folder).
SLOT_SAVE = "SpongeBobMovie01"
SLOT_RECORDS = SLOT_SAVE + ".challenges"

# rings.checkpoints' restart measurement and check, one per level: the ring after the
# level's first checkpoint (a lap trigger, a sliding flag) to pass, the player put through
# the checkpoint, then the ring fails. After the restart the Patty Wagon is driven with A
# held (the sliding levels need no input). measure() reads the time lost against going at
# speed (iChallenges.cpp, kRestartBonus*).
# GG02 is left out: its first lap trigger is at the start line, by ring 1, and the car put
# there drops off the road. PT02 too: the scripted run stops in Mindy's talk there
# (docs/CHALLENGES.md, Testing). The car is the same in every Patty Wagon level.
RESTART_CP = {"BB01": "LAPCOUNTER_TRIG_01", "TT02": "LAPCOUNTER_TRIG_01",
              "DE02": "CHECKPOINT_TRIG_00", "SC02": "CHECKPOINT_TRIG_01",
              "TR01": "CHECKPOINT_TRIG_01"}
for _scene, _cp in RESTART_CP.items():
    _car = _cp.startswith("LAP")
    RUNS["rs_" + _scene.lower()] = dict(
        scene=_scene, config="[rings]\ncheckpoints = on\n", every=5,
        events=["200:task:3", "900:after:" + _cp, "903:goto:" + _cp, "960:fail"],
        input=A_TALK + (",1000:a/1500" if _car else ""), exit=2500, capture="1300,1530")

GC_RUNS = ["next5", "cp_bb01", "rs_de02", "both", "tokens"]


def take_lock(lock):
    if not lock:
        return
    while True:
        try:
            os.mkdir(lock)
            with open(os.path.join(lock, "owner.txt"), "w") as f:
                f.write("challenge_runs.py pid %d %s\n" % (os.getpid(), time.ctime()))
            return
        except FileExistsError:
            time.sleep(0.05)


def drop_lock(lock):
    if not lock:
        return
    try:
        os.remove(os.path.join(lock, "owner.txt"))
    except OSError:
        pass
    os.rmdir(lock)


def records_text(save):
    path = os.path.join(save, SLOT_RECORDS)
    if not os.path.exists(path):
        return None
    with open(path, encoding="latin-1") as f:
        return f.read()


def write_facts(folder, facts):
    with open(os.path.join(folder, "facts.txt"), "w") as f:
        for k, v in facts.items():
            f.write("%s=%s\n" % (k, json.dumps(v)))


def read_facts(folder):
    facts = {}
    path = os.path.join(folder, "facts.txt")
    if os.path.exists(path):
        with open(path) as f:
            for line in f:
                k, _, v = line.rstrip("\n").partition("=")
                facts[k] = json.loads(v)
    return facts


def run_game(exe, assets, folder, spec, timeout, lock, out=None, fixture=None):
    for sub in ("save", "mods-none", "frames"):
        os.makedirs(os.path.join(folder, sub), exist_ok=True)
    save = os.path.join(folder, "save")
    if spec.get("save_of"):
        # The save folder another run left: the same slot, a new start of the game.
        save = os.path.join(out, spec["save_of"], "save")
    elif spec.get("fixture"):
        import shutil
        for name in os.listdir(save):
            p = os.path.join(save, name)
            if os.path.isfile(p):
                os.remove(p)
        shutil.copyfile(fixture, os.path.join(save, SLOT_SAVE))
    facts = {"records_before": records_text(save)}
    with open(os.path.join(folder, "config.ini"), "w", newline="\r\n") as f:
        f.write("[video]\naspect = 4:3\nwidth = 640\nheight = 480\nbackend = d3d9\n"
                "mode = windowed\n[game]\nintro_movies = off\nboot = %s\n" % spec["scene"] +
                spec["config"])
    env = dict(os.environ)
    for k in [k for k in env if k.upper().startswith("TSSM_")]:
        del env[k]
    env.update({
        "TSSM_ASSETS": assets,
        "TSSM_CONFIG": os.path.join(folder, "config.ini"),
        "TSSM_SAVE_DIR": save,
        "TSSM_MODS_DIR": os.path.join(folder, "mods-none"),
        "TSSM_LOG": os.path.join(folder, "tssm.log"),
        "TSSM_CAPTURE_DIR": os.path.join(folder, "frames"),
        "TSSM_CAPTURE_FRAMES": spec["capture"],
        "TSSM_TEST_CHALLENGELOG": str(spec.get("every", 10)),
        "TSSM_TEST_CHALLENGE": ",".join(spec["events"]),
        "TSSM_EXIT_AFTER": str(spec["exit"]),
        "TSSM_INPUT": spec["input"],
        "SDL_AUDIO_DRIVER": "dummy",
    })
    env.update(spec.get("env", {}))
    take_lock(lock)
    try:
        t0 = time.time()
        with open(os.path.join(folder, "stdout.txt"), "wb") as out:
            p = subprocess.Popen([exe], cwd=folder, env=env, stdout=out,
                                 stderr=subprocess.STDOUT)
            try:
                code = p.wait(timeout=timeout)
            except subprocess.TimeoutExpired:
                p.kill()
                p.wait()
                code = "timeout"
    finally:
        drop_lock(lock)
    facts["records_after"] = records_text(save)
    if spec.get("delete"):
        # The slot deleted with the game's own save tools (iSaveStoreDelete).
        with open(os.path.join(folder, "delete.txt"), "wb") as f:
            facts["delete_exit"] = subprocess.call(
                [exe, "--delete-save", spec["delete"], "--save-dir", save], cwd=folder, env=env,
                stdout=f, stderr=subprocess.STDOUT, timeout=60)
        facts["save_after_delete"] = os.path.exists(os.path.join(save, SLOT_SAVE))
        facts["records_after_delete"] = records_text(save)
    write_facts(folder, facts)
    text = ""
    log = os.path.join(folder, "tssm.log")
    if os.path.exists(log):
        with open(log, encoding="latin-1") as f:
            text = f.read()
    return code, text, time.time() - t0


def states(text):
    out = {}
    for m in LOG.finditer(text):
        g = m.groups()
        out[int(g[0])] = {
            "rc": int(g[1]), "active": int(g[2]), "count": int(g[3]), "shown": int(g[4]),
            "ring": g[5], "clock": float(g[6]), "running": g[7] is not None,
            "cp": int(g[8]), "cpclock": float(g[9]),
            "player": tuple(float(x) for x in g[10:13]),
            "checkpoint": tuple(float(x) for x in g[13:16]),
            "laps": int(g[16], 16), "counter": int(g[17]), "tasks": g[18],
            "timerace": float(g[19]), "mantime": float(g[21]), "best": float(g[23]),
            "held": int(g[24]), "tokens": int(g[25]), "cruise": int(g[26]),
            "char": int(g[27]), "speed": float(g[28] or 0.0),
            "ringtime": float(g[29] or 0.0), "timeout": float(g[30] or 0.0),
            "wave": float(g[31] or 0.0), "cptrigs": int(g[32]) if g[32] else -1}
    return out


def first(s, pred, after=0):
    for f in sorted(s):
        if f >= after and pred(s[f]):
            return f
    return None


# The Patty Wagon's top speed on the road (zCar::CarUpdate: speed / 25 is its "top speed
# percentage"; the throttle's push is 0.6 * (1 - that) a step, so from a standstill it
# closes on 25 units/s exponentially).
CAR_TOP = 25.0


def measure(s, lines):
    """After the restart's run event: the seconds until the player moves, the cruising
    speed, and the seconds lost against going at that speed from the run event.

    Sliding: the cruising speed is the 95th percentile of the next 10 s (the slide keeps
    gaining for about 4 s), and the loss is counted until 95% of it is first reached. The Patty Wagon, driven straight with
    A held, meets a wall before it is at speed, so its loss is the time to move plus the
    time constant of its climb to CAR_TOP (the whole loss of an exponential approach),
    worked out from the last rising sample before the wall."""
    car = any(" lap trigger" in l for l in lines)
    if car:
        return measure_car(s)
    restart = None
    for f in sorted(s):
        if s[f]["rc"] == 1 and s[f]["cp"] > 0 and f > 1000:
            restart = f
            break
    if restart is None:
        return None
    run = first(s, lambda x: x["rc"] == 2, restart)
    if run is None:
        return None
    frames = [f for f in sorted(s) if run < f <= run + 600]
    if len(frames) < 10:
        return None
    speeds = sorted(s[f]["speed"] for f in frames)
    cruise = speeds[int(len(speeds) * 0.95)]
    if cruise <= 0.0:
        return None
    moving = None
    lost = 0.0
    prev = run
    for f in frames:
        dt = (f - prev) / 60.0
        prev = f
        v = s[f]["speed"]
        if moving is None and v > 0.5:
            moving = (f - run) / 60.0
        if v >= 0.95 * cruise:
            break
        lost += dt * (1.0 - v / cruise)
    to = max(s[f]["timeout"] for f in frames[:24])
    return run, moving if moving is not None else -1.0, cruise, lost, to


def restart_run(s):
    restart = None
    for f in sorted(s):
        if s[f]["rc"] == 1 and s[f]["cp"] > 0 and f > 1000:
            restart = f
            break
    return first(s, lambda x: x["rc"] == 2, restart) if restart is not None else None


def measure_car(s):
    import math
    run = restart_run(s)
    if run is None:
        return None
    frames = [f for f in sorted(s) if run < f <= run + 480]
    if len(frames) < 10:
        return None
    moving = None
    last = None
    prev_v = -1.0
    for f in frames:
        v = s[f]["speed"]
        if moving is None and v > 0.5:
            moving = (f - run) / 60.0
            start = f
        if moving is not None:
            if v < prev_v or v >= 0.95 * CAR_TOP:
                break
            last = (f, v)
        prev_v = v
    if moving is None or last is None or last[1] <= 1.0:
        return None
    t = (last[0] - start) / 60.0
    tau = -t / math.log(1.0 - last[1] / CAR_TOP)
    to = max(s[f]["timeout"] for f in frames[:24])
    return run, moving, CAR_TOP, moving + tau, to


def near(a, b, d):
    return sum((x - y) ** 2 for x, y in zip(a, b)) <= d * d


class Rows:
    def __init__(self, run):
        self.run = run
        self.rows = []

    def add(self, what, ok, detail=""):
        self.rows.append((self.run, what, bool(ok), detail))


def check(name, s, text, rows, folder):
    base = name[:-3] if name.endswith("_gc") else name
    lines = [l for l in text.splitlines() if "tssm: challenges:" in l]
    if not s:
        rows.add("state logged", False, "no log lines")
        return
    if base == "off":
        run = first(s, lambda x: x["rc"] == 2)
        rows.add("the ring challenge runs, one ring shown",
                 run is not None and s[run]["shown"] == 1, "frame %s" % run)
        warn = first(s, lambda x: x["ring"] == "warning")
        rows.add("the ring turns red", warn is not None, "frame %s" % warn)
        rows.add("it runs out (the challenge fails)",
                 warn is not None and first(s, lambda x: x["rc"] == 0, warn) is not None)
        rows.add("nothing of the options in the log", not lines, "; ".join(lines[:2]))
    elif base == "next5":
        run = first(s, lambda x: x["rc"] == 2)
        rows.add("five rings shown", run is not None and s[run]["shown"] == 5,
                 "frame %s" % run)
        rows.add("fifteen rings passed", any(x["active"] >= 15 for x in s.values()))
    elif base == "nolimit":
        run = first(s, lambda x: x["rc"] == 2)
        waits = [f for f in s if run is not None and run <= f < 1600]
        rows.add("the first ring waits from the start to frame 1600",
                 run is not None and all(s[f]["rc"] == 2 and s[f]["active"] == 0 for f in waits),
                 "frames %s-1600" % run)
        rows.add("it never turns red", not any(x["ring"] == "warning" for x in s.values()))
        c = s.get(1590, {}).get("clock", 0.0)
        want = (1590 - run) / 60.0 if run else 0
        rows.add("the clock runs (about %.1f s by frame 1590)" % want, abs(c - want) < 1.5,
                 "%.2f s" % c)
        done = [l for l in lines if "ring challenge done" in l]
        rows.add("all 68 rings: the finish is logged", bool(done), done[0] if done else "")
        rows.add("a best time is kept", s[max(s)]["best"] > 0.0, "%.2f" % s[max(s)]["best"])
    elif base in ("cp_bb01", "cp_clock"):
        cp = [l for l in lines if "checkpoint: ring 8 " in l]
        rows.add("the first lap trigger is a checkpoint at ring 8", bool(cp),
                 cp[0] if cp else "; ".join(lines[:3]))
        rs = [l for l in lines if "restart at the checkpoint: ring 8" in l]
        rows.add("the challenge restarts at it", bool(rs), rs[0] if rs else "")
        bonus = [l for l in lines if "ring 8 gets" in l]
        rows.add("ring 8 gets its extra time", bool(bonus), bonus[0] if bonus else "")
        # The run after the restart (the challenge's start with a checkpoint held).
        restarted = first(s, lambda x: x["rc"] == 1 and x["cp"] > 0, 1000)
        again = restarted and first(s, lambda x: x["rc"] == 2, restarted)
        if again is None:
            rows.add("it runs again", False)
            return
        a = s[again]
        rows.add("ring 8 to pass after the restart", a["active"] == 7, "active %d" % a["active"])
        rows.add("the car at the lap trigger", near(a["player"], (56.5, 10.4, 246.7), 6.0),
                 "%s" % (a["player"],))
        rows.add("the next lap trigger on, the lap counter at 5",
                 a["laps"] == 0x02 and a["counter"] == 5,
                 "laps %02X counter %d" % (a["laps"], a["counter"]))
        if base == "cp_clock":
            # The time from the checkpoint to the wreck still counts.
            m = re.search(r"checkpoint: ring 8 of \d+, clock ([\d.]+)", "\n".join(lines))
            r = re.search(r"restart at the checkpoint: ring 8, clock ([\d.]+)", "\n".join(lines))
            rows.add("the clock goes on from the failure, not put back to the checkpoint's",
                     m is not None and r is not None and
                     float(r.group(1)) > float(m.group(1)) + 1.0,
                     "%s / %s" % (m and m.group(1), r and r.group(1)))
            restart = first(s, lambda x: x["rc"] == 1 and x["cp"] > 0, 1000)
            after = restart and first(s, lambda x: x["running"], restart)
            rows.add("and keeps counting from there after the restart",
                     r is not None and after is not None and
                     s[after]["clock"] >= float(r.group(1)) - 0.01,
                     "frame %s: %.2f s" % (after, s[after]["clock"] if after else 0.0))
    elif base == "cp_de02":
        cp = [l for l in lines if "checkpoint: ring 4 " in l]
        rows.add("CHECKPOINT_TRIG_00 is a checkpoint at ring 4", bool(cp),
                 cp[0] if cp else "; ".join(lines[:3]))
        rs = [l for l in lines if "restart at the checkpoint: ring 4" in l]
        rows.add("the slide restarts at it", bool(rs), rs[0] if rs else "")
        restart = first(s, lambda x: x["rc"] == 1, 1000)
        again = restart and first(s, lambda x: x["rc"] == 2 and x["active"] == 3, restart)
        rows.add("ring 4 to pass after the restart", again is not None, "frame %s" % again)
        if again is not None:
            rows.add("SpongeBob and Patrick at the flag", near(s[again]["player"],
                                                               (-25.1, 9.2, -17.5), 8.0),
                     "%s" % (s[again]["player"],))
    elif base.startswith("rs_"):
        cp = [l for l in lines if "checkpoint: ring" in l]
        rows.add("the checkpoint is taken", bool(cp), cp[0] if cp else "; ".join(lines[:3]))
        m = re.search(r"checkpoint: ring (\d+) ", cp[0]) if cp else None
        ring = int(m.group(1)) if m else -1
        rs = [l for l in lines if "restart at the checkpoint: ring %d," % ring in l]
        rows.add("the challenge restarts at it", bool(rs), rs[0] if rs else "")
        bonus = [l for l in lines if "ring %d gets" % ring in l]
        rows.add("the ring gets its extra time", bool(bonus), bonus[0] if bonus else "")
        res = measure(s, lines)
        if res is None:
            rows.add("the restart's speed is logged", False)
            return
        run, moving, cruise, lost, to = res
        b = re.search(r"gets ([\d.]+) s more after the restart \(([\d.]+) s\)",
                      bonus[0]) if bonus else None
        extra = float(b.group(1)) if b else 0.0
        rows.add("its time is its own plus the extra (logged %.2f s)" % to,
                 b is not None and abs(to - float(b.group(2))) < 0.01)
        rows.add("the extra covers the time lost (%.2f s lost: %.2f s to move, cruise "
                 "%.1f units/s)" % (lost, moving, cruise), extra >= lost, "extra %.1f s" % extra)
    elif base == "both":
        rows.add("the Time Challenge runs", any(x["timerace"] > 1.0 for x in s.values()))
    elif base in ("tokens", "tokens_de02"):
        won = [l for l in lines if "Macho Time won too" in l]
        rows.add("the Time Challenge's finish wins Macho Time too", bool(won),
                 won[0] if won else "; ".join(lines[:2]))
        held = first(s, lambda x: x["held"] == 1)
        rows.add("held in the records until Macho Time comes up", held is not None,
                 "frame %s" % held)
        given = [l for l in lines if "Macho Time's token" in l]
        rows.add("Mindy gives it when Macho Time would start", bool(given))
        last = s[max(s)]
        rows.add("tasks 1 to 4 done", last["tasks"][:4] == "xxxx", "tasks %s" % last["tasks"])
        start = s[min(s)]["tokens"]
        rows.add("two tokens more (Time Challenge and Macho Time)", last["tokens"] - start == 2,
                 "%d -> %d" % (start, last["tokens"]))
        # Kept until a level starts with Macho Time done (the autosave has the token
        # by then); in this level the task is done, so the talk cannot give it twice.
        rows.add("the mark kept to the level's next start", last["held"] == 1)
    elif base in ("leave_bb01", "leave_de02"):
        cp = [l for l in lines if "checkpoint: ring" in l]
        rows.add("a ring checkpoint is taken", bool(cp), cp[0] if cp else "; ".join(lines[:3]))
        left = [l for l in lines if "the ring challenge is left" in l]
        rows.add("Mindy's Time Challenge talk ends the ring challenge", bool(left))
        before = s.get(870)
        after = first(s, lambda x: True, 1010)
        rows.add("the level's checkpoint is put back",
                 before is not None and after is not None and
                 near(s[after]["checkpoint"], before["checkpoint"], 0.05),
                 "%s -> %s" % (before and before["checkpoint"], after and s[after]["checkpoint"]))
        rows.add("no ring checkpoint held after", after is not None and s[after]["cp"] == 0)
        if base == "leave_de02":
            on = s.get(990, {}).get("cptrigs", -1)
            rows.add("the checkpoint triggers on while the rings ran, off after",
                     on > 0 and after is not None and s[after]["cptrigs"] == 0,
                     "%d -> %d" % (on, s[after]["cptrigs"] if after else -1))
    elif base == "slot_win":
        f = read_facts(folder)
        rec = f.get("records_after") or ""
        rows.add("SpongeBobMovie01.challenges written beside slot A1, Macho Time held",
                 "[BB01]" in rec and "macho_held = 1" in rec, rec.replace("\n", " | "))
        rows.add("no records file before", f.get("records_before") is None)
    elif base == "slot_token":
        f = read_facts(folder)
        rows.add("the records file there at the start", "macho_held = 1" in
                 (f.get("records_before") or ""))
        slot = first(s, lambda x: x["held"] == 1)
        rows.add("read back from the file once slot A1 is in use (a new start of the level)",
                 slot is not None and slot >= 150, "frame %s" % slot)
        given = [l for l in lines if "Macho Time's token" in l]
        rows.add("Mindy gives Macho Time's token", bool(given))
        last = s[max(s)]
        start = s[min(s)]["tokens"]
        rows.add("one token more, task 4 done",
                 last["tokens"] - start == 1 and last["tasks"][3] == "x",
                 "%d -> %d, tasks %s" % (start, last["tokens"], last["tasks"]))
        rows.add("--delete-save A1 empties the slot",
                 f.get("delete_exit") == 0 and f.get("save_after_delete") is False,
                 "exit %s" % f.get("delete_exit"))
        rows.add("and removes its records file", f.get("records_before") is not None and
                 f.get("records_after_delete") is None)
    elif base == "sonic":
        run = first(s, lambda x: x["rc"] == 2)
        rows.add("the Sonic Wave ring challenge runs", run is not None, "frame %s" % run)
        if run is not None:
            # Unsteered, the wave flies on until it hits the scenery (a crash still ends it:
            # its fly state ends, which the log shows as a time of 0); while it flies its time
            # is renewed every frame, so it never runs down.
            flying = [f for f in sorted(s) if f > run and s[f]["rc"] == 2 and
                      s[f]["cruise"] == 1 and s[f]["wave"] > 0.0]
            low = min((s[f]["wave"] for f in flying), default=0.0)
            rows.add("the wave's own time stays full (6 s) while it flies",
                     len(flying) >= 10 and low > 5.8,
                     "%d log lines over %.1f s, lowest %.2f s" %
                     (len(flying), (flying[-1] - flying[0]) / 60.0 if flying else 0.0, low))
            last = flying[-1] if flying else run
            rows.add("the clock runs", s[last]["clock"] > (last - run) / 60.0 - 0.5,
                     "%.2f s at frame %d" % (s[last]["clock"], last))
            rows.add("no ring turns red", not any(x["ring"] == "warning" for x in s.values()))


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--exe", required=True)
    ap.add_argument("--assets", required=True)
    ap.add_argument("--gc-assets")
    ap.add_argument("--out", required=True)
    ap.add_argument("--runs", default=",".join(RUNS))
    ap.add_argument("--timeout", type=int, default=240)
    ap.add_argument("--lock")
    ap.add_argument("--rescore", action="store_true",
                    help="check the logs already in --out again, without running the game")
    ap.add_argument("--fixture-save",
                    help="a save file (SpongeBobMovieNN) for the slot_* runs' slot A1; "
                         "without it they are left out")
    args = ap.parse_args()

    names = [n for n in args.runs.split(",")
             if args.fixture_save or args.rescore or not RUNS[n].get("fixture") and
             not RUNS[n].get("save_of")]
    left = [n for n in args.runs.split(",") if n not in names]
    if left:
        print("left out without --fixture-save: %s" % ", ".join(left))
    todo = [(n, args.assets) for n in names]
    if args.gc_assets:
        todo += [(n + "_gc", args.gc_assets) for n in GC_RUNS if n in args.runs.split(",")]
    all_rows = []
    for name, assets in todo:
        spec = RUNS[name[:-3] if name.endswith("_gc") else name]
        folder = os.path.abspath(os.path.join(args.out, name))
        if args.rescore:
            log = os.path.join(folder, "tssm.log")
            with open(log, encoding="latin-1") as f:
                text = f.read()
            code, secs = 0, 0.0
        else:
            code, text, secs = run_game(os.path.abspath(args.exe), assets, folder, spec,
                                        args.timeout, args.lock, os.path.abspath(args.out),
                                        args.fixture_save and os.path.abspath(args.fixture_save))
        rows = Rows(name)
        rows.add("exited by itself", code == 0, "exit %s" % code)
        check(name, states(text), text, rows, folder)
        print("%s: %.0f s" % (name, secs))
        for run, what, ok, detail in rows.rows:
            print("  %s  %s%s" % ("PASS" if ok else "FAIL", what, " (%s)" % detail if detail else ""))
        sys.stdout.flush()
        all_rows += rows.rows
    failed = [r for r in all_rows if not r[2]]
    print("%d rows, %d failed" % (len(all_rows), len(failed)))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
