#!/usr/bin/env python3
"""Scripted runs of Enhancements > Replay (replay.tasks, src/SB/Core/pc/iReplay.h) with real saves.

    python tools/replay_runs.py --exe build-pc/tssm.exe --assets DIR --saves DIR --out DIR
                                [--runs LIST] [--base EXE]

Each run copies --saves (a save folder: SpongeBobMovie01..03) into its own folder, loads slot 1
from the main menu with the scripted controller (TSSM_INPUT), chooses a task as the pause
menu's task select does (TSSM_TEST_REPLAY: Warp Set World, Warp Set Task, Warp Go), plays
Mindy's talks with A and ends a challenge with the level's own end script (TSSM_TEST_SEND), and
reads the game's log (TSSM_TEST_REPLAYLOG) and the save files the game wrote. The slot's file is
checked byte for byte against the one the run started from: the replayed scene's block, the
points, tokens and chests, and the task counters.

The save in slot 1 must be in SC02 with BB01's four tasks and SC02's first two finished and its
third not (the 83% test save; a run whose task is not finished in the save fails its first row).

  bb01_task2       replay.tasks on: BB01's Time Race (world 3 task 2), finished. Mindy's talk
                   for task 2 comes up (the chain at box 2), her end script gives no token and
                   cannot lower task 3's counter, the autosave writes BB01's block exactly as
                   it was, and points, tokens, chests and counters are unchanged.
  bb01_task2_off   the same choice with it off: the original, Best Time's talk (box 5).
  sc02_new_task    SC02's Time Race replayed, won, then its Ring Race, never finished before, won
                   in the same visit: one token (the new task's), task 3 at 3 and task 4 at 2,
                   and SC02's block is the old one with only the better best time and Mindy's
                   chain (her task boxes, the tasks' restart dispatchers) as the replay left
                   it, at the bits the game logged for them.
  sc02_after_new   the save sc02_new_task wrote (run it first, same --out), with the setting
                   off: SC02's task 4 chosen, Mindy offers task 4 (box 4 talks, box 3 never),
                   and a chance lost in it restarts task 4 (its restart dispatcher on, task
                   3's off).
  sc02_task3_off   with it off, SC02's task 3 (its Ring Race, current in the save) chosen and won
                   with the same end script as in sc02_new_task (enabled first): the original's
                   first finish, one token, its autosave.
  sc02_after_off   as sc02_after_new on the save sc02_task3_off wrote: the reference the rows
                   above must match.
  sc02_leave       SC02's Time Race replayed and won, then a story level chosen (DE01, not
                   replayed: the original) and an autosave there: SC02's block is the old one
                   with only the better best time in it.
  mindy_<scene>    each Mindy level's last finished task in the save (MINDY; "all" for them):
                   her talk for it comes up, then as first_<scene>.
  first_<scene>    a boss or side level (FIRST_VISIT; b101 and am01 by default, "all" for every
                   one): chosen, played as a first visit, left for DE01 and autosaved there: its
                   block as it was, tokens, points, chests and counters unchanged.
  sc02_lose_chance SC02's Time Race replayed and a chance lost in it (zSceneReset saves and
                   loads the block): still a replay, task 2's restart dispatcher on and task 1's
                   off, box 1 never talks, and nothing written to the slot.
  b401_end         B401 replayed and played to its end with its own end scripts (the token's
                   script, then the one that picks the ending): the token held back, the
                   autosave keeps B401's block as it was, nothing else changes.
  b401_end_100     B401 replayed and left through its 100% ending into B402 (B402 has no task
                   and no persistent object, so it is never replayed): the replay ends at
                   B401's exit, B402 is played as the original, and an autosave there keeps
                   B401's block as it was.
  off_same         with it off, the same save made by this build and by --base (a build without
                   the setting): SC02's third talk ended by its end script, whose token pickup
                   autosaves. The two files must be the same but for the leader's date.

Run it under the GPU lock when other jobs use the GPU. Exits 0 when every row passed. Only the
Python standard library is used.
"""

import argparse
import os
import re
import shutil
import struct
import subprocess
import sys
import time

LOAD_SLOT1 = "400:start,700:down,800:a,1050:a"
WARP_AT = 1300


def presses(first, last, step=40):
    return ",".join("%d:a" % f for f in range(first, last, step))


RUNS = {
    "bb01_task2": dict(on=True, warp=[(WARP_AT, 3, 2)], input=presses(1500, 2200, 60),
                       send="2600:MINDY_2_END_SCRIPT", exit=3500),
    "bb01_task2_off": dict(on=False, warp=[(WARP_AT, 3, 2)], input="", send="", exit=1700),
    "sc02_new_task": dict(on=True, warp=[(WARP_AT, 15, 2)], input=presses(1500, 5700),
                          send="2600:RACE_2_END_SCRIPT_W,4600:RACE_3_END_SCRIPT", exit=6000),
    "sc02_leave": dict(on=True, warp=[(WARP_AT, 15, 2), (3500, 4, 1)],
                       input=presses(1500, 3400), send="2600:RACE_2_END_SCRIPT_W",
                       save=4200, exit=4500),
    "sc02_lose_chance": dict(on=True, warp=[(WARP_AT, 15, 2)], input=presses(1500, 2200, 60),
                             send="", cheat="2700:losechance", exit=3400),
    "off_same": dict(on=False, warp=[], input="", send="1300:MINDY_3_END_SCRIPT", exit=1900),
    # The next visit after a replay that finished a task for the first time, and the same
    # after the original's own finish (off_same): Mindy's task 4, then a lost chance in it.
    "sc02_after_new": dict(on=False, warp=[(WARP_AT, 15, 4)], input=presses(1500, 2600, 60),
                           send="", cheat="2900:losechance", exit=3600,
                           saves_from="sc02_new_task"),
    # After the save's reload RACE_3_END_SCRIPT is off (in sc02_new_task, where Mindy offers the
    # task in the same visit, it is on), so it is enabled first, as B401's below; presses go on
    # through Mindy's success talk.
    "sc02_task3_off": dict(on=False, warp=[(WARP_AT, 15, 3)], input=presses(1500, 3800),
                           send="2600:RACE_3_END_SCRIPT:1,2601:RACE_3_END_SCRIPT", exit=4200),
    "sc02_after_off": dict(on=False, warp=[(WARP_AT, 15, 4)], input=presses(1500, 2600, 60),
                           send="", cheat="2900:losechance", exit=3600,
                           saves_from="sc02_task3_off"),
    # B401 to its end: the token's script (enabled first: its dispatcher disables it at every
    # scene start, the fight enables it), then the one that picks the ending.
    # Presses after the ending starts skip its movie, as a player may.
    "b401_end": dict(on=True, warp=[(WARP_AT, 19, 1)], input=presses(4200, 6000, 300),
                     send="3000:END_BATTLE_SCRIPT_01:1,3001:END_BATTLE_SCRIPT_01,"
                          "3800:END_BATTLE_SCRIPT_02:1,3801:END_BATTLE_SCRIPT_02",
                     exit=6500, scene="B401", capture="2900,3300,3900,4500,5100,5700,6400"),
    "b401_end_100": dict(on=True, warp=[(WARP_AT, 19, 1)], input=presses(3300, 5000, 300),
                         send="3000:END_SCRIPT_100PERCENT:1,3001:END_SCRIPT_100PERCENT",
                         save=6000, exit=6400, scene="B401",
                         capture="2900,3500,4200,4800,5400,6300"),
}

# The bosses and one-task side levels finished in the test save (world, task in sb04.ini's Menu
# lines). Each: chosen, played as a first visit for 1500 frames, left for DE01 (not replayed),
# then an autosave there; its block must be back as it was.
FIRST_VISIT = {"AM01": (2, 5), "FB01": (4, 4), "BL01": (4, 6), "BL02": (6, 5), "AM02": (6, 6),
               "B101": (8, 1), "FB02": (10, 4), "AM03": (10, 6), "FB03": (11, 5),
               "BL03": (11, 6), "B201": (12, 1), "B301": (16, 1), "BL04": (17, 4),
               "AM04": (17, 6), "B401": (19, 1)}
for _scene, (_w, _t) in FIRST_VISIT.items():
    RUNS["first_" + _scene.lower()] = dict(on=True, warp=[(WARP_AT, _w, _t), (2800, 4, 1)],
                                           input="", send="", save=3600, exit=3900,
                                           scene=_scene, capture="1700,2200,2700")
# B101 is left once its intro is over: the Frogfish makes its fight camera on its first update
# after the intro, and its Destroy removes that camera unchecked (zNMETypeBossFrogfish.cpp), so
# leaving during the intro, which a player cannot do, reads through a null pointer.
RUNS["first_b101"].update(warp=[(WARP_AT, 8, 1), (4800, 4, 1)], save=5600, exit=5900,
                          capture="1700,2700,3700,4700")
# Each Mindy level's last finished task in the test save: chosen, her talk for it must come up
# (that box talking), then left for DE01 and autosaved there: its block as it was.
MINDY = {"BB01": (3, 4), "DE02": (5, 3), "TT02": (7, 2), "TR01": (9, 1), "GG02": (14, 3),
         "SC02": (15, 1), "PT02": (18, 2)}
for _scene, (_w, _t) in MINDY.items():
    RUNS["mindy_" + _scene.lower()] = dict(on=True, warp=[(WARP_AT, _w, _t), (2800, 4, 1)],
                                           input="", send="", save=3600, exit=3900,
                                           scene=_scene, box=_t, capture="1700,2200,2700")
DEFAULT_RUNS = ["bb01_task2", "bb01_task2_off", "sc02_new_task", "sc02_leave",
                "sc02_lose_chance", "off_same", "sc02_after_new", "sc02_task3_off", "sc02_after_off",
                "b401_end", "b401_end_100", "first_b101", "first_am01"]


# --- the save payload (docs/SAVES.md section 1) ---------------------------------------------

def blocks(path):
    with open(path, "rb") as f:
        d = f.read()
    magic, _ver, size, _crc = struct.unpack(">4sIII", d[:16])
    if magic != b"GDAT":
        raise ValueError("%s is not a save payload" % path)
    out = {}
    o = 16
    while o < size:
        tag, room, _used = struct.unpack(">4sII", d[o:o + 12])
        out[tag.decode("latin-1")] = d[o + 12:o + 12 + room]
        o += 12 + room
    return out


class Bits:
    """xSerial's stream: bit k is bit k % 32 of big-endian word k / 32."""

    def __init__(self, data):
        n = len(data) // 4
        self.w = struct.unpack(">%dI" % n, data[:n * 4])
        self.k = 0

    def bit(self):
        v = (self.w[self.k // 32] >> (self.k % 32)) & 1
        self.k += 1
        return v

    def u32(self):
        # A U32's bytes in memory order (big-endian), bits 0..7 of each.
        b = bytes(sum(self.bit() << i for i in range(8)) for _ in range(4))
        return struct.unpack(">I", b)[0]


def player(data):
    b = Bits(data)
    if not b.bit():
        return None
    return {"points": b.u32(), "tokens": b.u32(), "chests": b.u32(), "opened": b.u32()}


def bit_runs(a, b):
    """The differing bits of two blocks, as [first, last] runs (gaps under 8 joined)."""
    ba, bb = Bits(a), Bits(b)
    runs = []
    for k in range(len(a) * 8):
        if ba.bit() != bb.bit():
            if runs and k - runs[-1][1] <= 8:
                runs[-1][1] = k
            else:
                runs.append([k, k])
    return runs


# --- a run ----------------------------------------------------------------------------------

def run_game(exe, assets, saves, folder, spec, timeout):
    if os.path.isdir(folder):
        shutil.rmtree(folder)
    os.makedirs(os.path.join(folder, "frames"))
    shutil.copytree(saves, os.path.join(folder, "save"))
    with open(os.path.join(folder, "config.ini"), "w", newline="\r\n") as f:
        f.write("[video]\naspect = 4:3\nwidth = 640\nheight = 480\nmode = windowed\n"
                "[game]\nintro_movies = off\nsave_text = xbox\n[gui]\nlauncher = never\n"
                "[replay]\ntasks = %s\n" % ("on" if spec["on"] else "off"))
    tests = ["%d:%d:%d" % w for w in spec["warp"]]
    if spec.get("save"):
        tests.append("%d:save" % spec["save"])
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
        "TSSM_CAPTURE_FRAMES": spec.get("capture", "1600,%d" % (spec["exit"] - 10)),
        "TSSM_EXIT_AFTER": str(spec["exit"]),
        "TSSM_INPUT": LOAD_SLOT1 + ("," + spec["input"] if spec["input"] else ""),
        "TSSM_TEST_REPLAYLOG": "100",
        "SDL_AUDIO_DRIVER": "dummy",
    })
    if tests:
        env["TSSM_TEST_REPLAY"] = ",".join(tests)
    if spec["send"]:
        env["TSSM_TEST_SEND"] = spec["send"]
    if spec.get("cheat"):
        env["TSSM_TEST_CHEAT"] = spec["cheat"]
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


class Rows:
    def __init__(self, run):
        self.run = run
        self.rows = []

    def add(self, what, ok, detail=""):
        self.rows.append((self.run, what, bool(ok), detail))


def box_running(text, frame_from, box):
    """Whether Mindy's box `box` was the one talking in a log line from frame_from on."""
    for m in re.finditer(r"replay: frame (\d+) (\w{4}): box (\d) state (-?\d+) enabled (\d) "
                         r"running (\d)", text):
        if int(m.group(1)) >= frame_from and int(m.group(3)) == box and m.group(6) == "1":
            return True
    return False


def warp_counters(text, world):
    m = re.search(r"replay: warp: counters %02d ([-\d ]+); tokens (\d+)" % world, text)
    return [int(x) for x in m.group(1).split()] if m else None


def noted_bits(text):
    return {int(m.group(1)): m.group(2) for m in
            re.finditer(r"replay: block bit (\d+): (race timer|task box|chain dispatcher)", text)}


def noted_ranges(text):
    """[first, end) of each object the game logged (race timers, task boxes, Mindy's chain)."""
    return {int(m.group(1)): (int(m.group(3)), m.group(2)) for m in
            re.finditer(r"replay: block bit (\d+): (race timer|task box|chain dispatcher) "
                        r"[0-9A-F]{8} \(to bit (-?\d+)\)", text)}


def in_noted(run, ranges, kinds):
    # The block's last object has no next one: a race timer's best time is 32 bits.
    return any(k <= run[0] and run[1] < (end if end >= 0 else k + 32) and kind in kinds
               for k, (end, kind) in ranges.items())


def check(name, spec, code, text, folder, saves, rows):
    if spec.get("saves_from"):
        saves = os.path.join(os.path.dirname(folder), spec["saves_from"], "save")
    rows.add("exited by itself", code == 0, "exit %s" % code)
    before = blocks(os.path.join(saves, "SpongeBobMovie01"))
    path = os.path.join(folder, "save", "SpongeBobMovie01")
    after = blocks(path)
    pb, pa = player(before["PLYR"]), player(after["PLYR"])
    saved = text.count("tssm: saved ") > 0

    if name == "bb01_task2":
        c = warp_counters(text, 3)
        rows.add("BB01's task 2 is finished in the save", c is not None and c[1] == 3,
                 "counters %s" % c)
        rows.add("chosen as a replay of Mindy's chain", "replay, Mindy's chain" in text)
        rows.add("Mindy's talk for task 2 (box 2)", box_running(text, WARP_AT + 100, 2))
        rows.add("her end script's token held back", "token picked up: held back" in text)
        rows.add("task 3's counter kept at 3", "kept at 3 (asked for 2)" in text)
        rows.add("autosaved", saved and "saved with the level as the player left it" in text)
        rows.add("BB01's block as before the replay", before["BB01"] == after["BB01"])
        rows.add("points, tokens and chests unchanged", pa == pb, "%s -> %s" % (pb, pa))
        rows.add("task counters unchanged", before["CNTR"] == after["CNTR"])
    elif name == "bb01_task2_off":
        rows.add("not replayed", "replay.tasks off" in text and "first visit" not in text)
        rows.add("as the original: Best Time's talk (box 5)", box_running(text, WARP_AT + 100, 5))
    elif name == "sc02_new_task":
        c = warp_counters(text, 15)
        rows.add("SC02: tasks 1 and 2 finished, 3 not", c is not None and c[:3] == [3, 3, 2],
                 "counters %s" % c)
        rows.add("Mindy's talk for task 2 (box 2)", box_running(text, WARP_AT + 100, 2))
        rows.add("task 2's token held back", "token picked up: held back" in text)
        rows.add("task 3 finished for the first time: its token given",
                 "finished for the first time: its token is given" in text or
                 text.count("token picked up: given") == 1)
        rows.add("one token more", pa and pb and pa["tokens"] == pb["tokens"] + 1,
                 "%s -> %s" % (pb, pa))
        rows.add("points and chests unchanged", pa and pb and pa["points"] == pb["points"] and
                 pa["chests"] == pb["chests"], "%s -> %s" % (pb, pa))
        rows.add("autosaved", saved)
        runs = bit_runs(before["SC02"], after["SC02"])
        ranges = noted_ranges(text)
        timer_runs = [r for r in runs if in_noted(r, ranges, ("race timer",))]
        chain_runs = [r for r in runs if in_noted(r, ranges, ("task box", "chain dispatcher"))]
        ok = runs and len(timer_runs) == 1 and len(timer_runs) + len(chain_runs) == len(runs)
        rows.add("SC02's block: only a best time and Mindy's chain changed", ok,
                 "bits %s; objects %s" % (runs, sorted(ranges.items())))
        rows.add("the better best time kept", "best time" in text)
        rows.add("box 3 kept finished", "task box 3 newly finished, kept" in text)
        rows.add("Mindy's chain kept as the replay left it", "Mindy's chain kept" in text)
    elif name.startswith("first_") or name.startswith("mindy_"):
        scene = spec["scene"]
        if name.startswith("mindy_"):
            rows.add("%s chosen as a replay of Mindy's chain" % scene,
                     "replay, Mindy's chain" in text)
            rows.add("Mindy's talk for task %d" % spec["box"],
                     box_running(text, WARP_AT + 100, spec["box"]))
        else:
            rows.add("%s chosen as a first-visit replay" % scene,
                     "replay, first-visit level" in text)
        rows.add("%s started from its first visit" % scene,
                 "%s task %d starts from its first visit" % (scene, spec["warp"][0][2]) in text)
        rows.add("its real block put back on leaving", "its real block is back" in text)
        rows.add("autosaved in DE01", saved and "autosave (TSSM_TEST_REPLAY)" in text)
        rows.add("%s's block as before the replay" % scene, before.get(scene) == after.get(scene))
        rows.add("tokens, points and chests unchanged", pa == pb, "%s -> %s" % (pb, pa))
        rows.add("task counters unchanged", before["CNTR"] == after["CNTR"])
    elif name == "sc02_task3_off":
        rows.add("not a replay", "replay.tasks off" in text and "first visit" not in text)
        rows.add("Mindy's talk for task 3 (box 3)", box_running(text, WARP_AT + 100, 3))
        rows.add("one token more", pa and pb and pa["tokens"] == pb["tokens"] + 1,
                 "%s -> %s" % (pb, pa))
        rows.add("autosaved", saved)
    elif name in ("sc02_after_new", "sc02_after_off"):
        c = warp_counters(text, 15)
        rows.add("SC02: tasks 1 to 3 finished, 4 not", c is not None and c[:4] == [3, 3, 3, 2],
                 "counters %s" % c)
        rows.add("not a replay", "first visit" not in text)
        rows.add("Mindy offers task 4 (box 4 talks)", box_running(text, WARP_AT + 100, 4))
        rows.add("task 3 is not offered again (box 3 never talks)",
                 not box_running(text, WARP_AT + 100, 3))
        rows.add("a lost chance restarts task 4: its restart dispatcher on, task 3's off",
                 re.search(r"frame 3[0-5]00 SC02: MINDY_4_ON_DEATH_DISP enabled 1", text) and
                 re.search(r"frame 3[0-5]00 SC02: MINDY_3_ON_DEATH_DISP enabled 0", text))
        rows.add("the chance was lost", "losechance" in text)
    elif name in ("b401_end", "b401_end_100"):
        rows.add("B401 chosen as a first-visit replay", "replay, first-visit level" in text)
        rows.add("B401 started from its first visit", "B401 task 1 starts from its first visit" in text)
        rows.add("no token given", "its token is given" not in text and
                 "token picked up: given" not in text)
        if name == "b401_end":
            rows.add("its token held back", "token picked up: held back" in text)
            rows.add("the token's script autosaved", saved)
        else:
            rows.add("B401's real block put back on leaving for B402",
                     "B401 task 1 ends (left the level; its real block is back)" in text)
            rows.add("B402 played as the original (no replay there)",
                     "B402 task" not in text and re.search(r"frame \d+ B402: tokens", text))
            rows.add("autosaved in B402", saved and "autosave (TSSM_TEST_REPLAY)" in text)
        rows.add("B401's block as before the replay", before.get("B401") == after.get("B401"))
        rows.add("tokens, points and chests unchanged", pa == pb, "%s -> %s" % (pb, pa))
        rows.add("task counters unchanged", before["CNTR"] == after["CNTR"])
    elif name == "sc02_lose_chance":
        rows.add("replay started", "SC02 task 2 starts from its first visit" in text)
        m = [int(x) for x in re.findall(r"replay: frame (\d+) SC02: tokens \d+ manliness \d+ "
                                         r"chests \d+ replay 1", text)]
        rows.add("still a replay after the lost chance", any(f >= 3000 for f in m),
                 "replay logged at %s" % m[-3:])
        rows.add("box 1 never talks again", not box_running(text, WARP_AT + 100, 1))
        rows.add("box 2's restart dispatcher on, box 1's off after the lost chance",
                 re.search(r"frame 3[0-3]00 SC02: MINDY_2_ON_DEATH_DISP enabled 1", text) and
                 re.search(r"frame 3[0-3]00 SC02: MINDY_1_ON_DEATH_DISP enabled 0", text))
        rows.add("nothing saved to the slot", before == after)
    elif name == "sc02_leave":
        rows.add("DE01 not replayed (a story level)", "not replayed yet" in text)
        rows.add("SC02's real block put back on leaving", "its real block is back" in text)
        rows.add("autosaved in DE01", saved and "autosave (TSSM_TEST_REPLAY)" in text)
        runs = bit_runs(before["SC02"], after["SC02"])
        timers = [k for k, v in noted_bits(text).items() if v == "race timer"]
        ok = len(runs) == 1 and any(k <= runs[0][0] and runs[0][1] < k + 32 for k in timers)
        rows.add("SC02's block: only the best time changed", ok,
                 "bits %s; timers at %s" % (runs, timers))
        rows.add("tokens, points and chests unchanged", pa == pb, "%s -> %s" % (pb, pa))
    return after


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--exe", required=True)
    ap.add_argument("--assets", required=True)
    ap.add_argument("--saves", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--runs", default=",".join(DEFAULT_RUNS),
                    help="runs to make; also first_<scene> for each of FIRST_VISIT, or all")
    ap.add_argument("--base", help="a build without the setting, for off_same")
    ap.add_argument("--timeout", type=int, default=300)
    args = ap.parse_args()

    all_rows = []
    names = list(RUNS) if args.runs == "all" else args.runs.split(",")
    for name in names:
        spec = RUNS[name]
        rows = Rows(name)
        folder = os.path.join(args.out, name)
        saves = args.saves
        if spec.get("saves_from"):
            saves = os.path.join(args.out, spec["saves_from"], "save")
            if not os.path.isdir(saves):
                rows.add("%s ran first" % spec["saves_from"], False, saves)
                all_rows += rows.rows
                print("%s: no save from %s" % (name, spec["saves_from"]))
                continue
        code, text, secs = run_game(os.path.abspath(args.exe), args.assets, saves, folder,
                                    spec, args.timeout)
        if name == "off_same":
            rows.add("exited by itself", code == 0, "exit %s" % code)
            if not args.base:
                rows.add("--base given", False)
            else:
                bfolder = folder + "_base"
                bcode, _btext, _ = run_game(os.path.abspath(args.base), args.assets,
                                            args.saves, bfolder, spec, args.timeout)
                rows.add("the base build exited by itself", bcode == 0, "exit %s" % bcode)
                mine = blocks(os.path.join(folder, "save", "SpongeBobMovie01"))
                base = blocks(os.path.join(bfolder, "save", "SpongeBobMovie01"))
                start = blocks(os.path.join(args.saves, "SpongeBobMovie01"))
                differ = sorted(t for t in set(mine) | set(base)
                                if t != "LEDR" and mine.get(t) != base.get(t))
                rows.add("the same save as the base build's but for the leader",
                         not differ, "differ: %s" % differ)
                rows.add("the save changed (a token, a counter)", mine["PLYR"] != start["PLYR"])
        else:
            try:
                check(name, spec, code, text, folder, args.saves, rows)
            except (OSError, ValueError, KeyError) as e:
                rows.add("save readable", False, str(e))
        print("%s: %.0f s" % (name, secs))
        for _run, what, ok, detail in rows.rows:
            print("  %s  %s%s" % ("PASS" if ok else "FAIL", what, " (%s)" % detail if detail else ""))
        sys.stdout.flush()
        all_rows += rows.rows
    failed = [r for r in all_rows if not r[2]]
    print("%d rows, %d failed" % (len(all_rows), len(failed)))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
