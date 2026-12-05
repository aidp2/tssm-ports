#!/usr/bin/env python3
"""Scripted runs of the Cheats tab's two halves (src/SB/Core/pc/iCheats.h, docs/CHEATS.md).

    python tools/cheat_runs.py --exe build-pc/tssm.exe --assets DIR --out DIR [--runs LIST]

Each run boots tssm.exe straight into PT03 (no menu, no cutscene, SpongeBob standing on solid
ground) with a config.ini, save folder and log of its own in --out, asks for cheats at given
frames (TSSM_TEST_CHEAT, the same requests the tab makes) and reads the game's state from the
log (TSSM_TEST_CHEATLOG, one line every 10 frames). No picture is compared.

  game     every one of the game's nine button codes, entered from the tab: the cheat word's
           bit, and the code's effect in the game (health units, moves, task counters, points
           multiplier, one costume taking the other off); the Extras screen's switches locked
           without the treasure chests and working with the port's unlock_extras; the port's
           no_damage against a real hit (zEntPlayer_Damage), its refill, and its flight started
           and stopped with white and black; a co-op host's state taken through its wire form,
           the joiner's own request refused, and its own settings back after the release.
  buttons  a code entered the original's way: pause, hold LT and RT, eight presses of X and Y.
  off      nothing asked for: the developers' switches stay at the original's values in every
           line, no cheat is in force, and the only "tssm: cheats:" line is the table check.
  config   [cheats] no_damage = on in config.ini from the start: in force from the first frame
           of the level, and a hit takes nothing.

The 0.9.9 port cheats (docs/CHEATS.md, "More port cheats"), each run with an "off" twin of the same
buttons that must show the original game (checks that compare read the twin's log):

  health_on/off  PT03: infinite_health (a hit refilled), moon_jump (A+B rises 8 a second),
           super_jump (LT+A far higher), points_button (Y held: 120 points a second; the tab's
           Give points: 1,000, refused with the cheat off), upgrade_points (30), teleport_box (a
           hit does nothing), quick_death (LT+RT+Back: 0, then back at the checkpoint), and the
           record's version 3 words.
  death_dash  quick_death with hold to dash on Back: LT+RT+Back held 40 frames kills at the press
           (no dash starts on that Back), not when Back is let go.
  move_off/speed/slip/spin/float  PT03 with moon jump on: player_speed double (twice the run),
           slippery (slides on after letting go), spin_stall infinite and floaty (three spins high
           up: it lands later; floaty does not fall during a stall).
  speed_120, speed_30  player_speed double at 120 and 30 frames a second: move_speed's distance
           in a second.
  cruise_*  cruise_boost: a bowl from a run carries on at the run's speed.
  guitar_*  infinite_guitar: the Sonic Wave's life stays 6. bowl_*  bowl_aim: wound up until let
           go. timer_*  BB01's Time Challenge, pause_timer: the clock stays 0. fly_*  BB01's
           opening fly-through, flythrough_skip: A skips it in its first second. talk_*  BB01's
           start talk, talk_control: no control taken (neither by the talk box nor by a trap tag
           in its text; the game's own texts have no trap tag, so that line never shows here).
  char_off/on/pad/held/fly/pt03/dash  PT01, character_switch: LB tapped twice (Patrick and back),
           D-pad up with D-pad movement off, LB held (nothing), white+black for flight (nothing),
           PT03 (one character: nothing, the log says why), and with hold to dash set to LB (the
           taps still switch; no dash starts on LB).
  hans_off/edge/all  the player put far outside PT03's box: Hans comes only without no_hans.
  car_off/nitro/far/noboost/always/death  BB01's Patty Wagon: 15 nitros given (10 held, or 15
           with nitro_limit 20), RT boosts (one nitro each, none with infinite_nitros), nitro_far
           faster, always_boost boosting with no RT, quick_death in the car (wrecked, a lost chance).
  goo_on/off  PT01's goo pit by the second freezy fruit (GOO_SIMP_02), frozen at 1500 as a freezy
           fruit's hit freezes it (the test word goofreeze, zFXGooFreeze): with goo_frozen it is still
           frozen 21 s later; off, freezing 2 s, frozen 15 s, melting 2 s, then normal goo again.
  fruit_on/off  PT01 as Patrick (character_switch): the third freezy fruit picked up at 1560 and
           thrown at 1630. fruit_no_decay: its timer stays 15 s; off, it runs down and the fruit is
           gone 15 s after the pick-up.
  fruitkill_on/off  the same fruit picked up, then a hit while it is carried (the game breaks
           it: zEntPlayerKillCarry): broken at once, with fruit_no_decay too.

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

# TSSM_TEST_CHEAT for the "game" run; the checks below name the same frames.
GAME_EVENTS = [
    (200, "code:max_health"),
    (220, "code:all_moves"),
    (240, "code:all_macho_moves"),
    (260, "code:all_tasks"),
    (280, "code:double_points"),
    (300, "code:double_points"),
    (320, "code:spongebob_caveman"),
    (340, "code:spongebob_ripped_shorts"),
    (360, "code:patrick_caveman"),
    (380, "code:patrick_goofy_goober"),
    (400, "extra:magnetic_pickup"),
    (420, "port:unlock_extras:on"),
    (440, "extra:magnetic_pickup"),
    (460, "extra:mermaid_spongebob"),
    (480, "extra:tiny_foggers"),
    (500, "extra:tiny_foggers"),
    (520, "hit:1"),
    (540, "refill"),
    (560, "port:no_damage:on"),
    (760, "hit:1"),
    (780, "port:no_damage:off"),
    (980, "hit:1"),
    (1000, "port:fly:on"),
    (1160, "port:fly:off"),
    # A host with no damage on, all health upgrades and SpongeBob's caveman costume entered,
    # the Extras list's third row (Long Buckethead Antennas) on, and points not doubled.
    (1260, "host:1:02000100:4:0:1"),
    (1300, "code:all_tasks"),
    (1320, "release"),
    (1340, "port:alloff"),
    # The host's Extras item is still on, and locked again now: it can be switched off, and
    # then not on.
    (1360, "extra:long_antennas"),
    (1380, "extra:long_antennas"),
]
# Flight: white held with black pressed starts it, Y rises, the same again lands.
GAME_INPUT = "1040:white/30,1050:black/4,1080:y/60,1200:white/30,1210:black/4,9000:start"
GAME_EXIT = 1440

# The original's entry: Start pauses, LT and RT held, then X X X X Y X Y X.
BUTTON_CODE = "xxxxyxyx"
BUTTONS_INPUT = "200:start/4,260:lt+rt/160," + ",".join(
    "%d:lt+rt+%s/4" % (290 + 12 * i, b) for i, b in enumerate(BUTTON_CODE)) + ",9000:start"
BUTTONS_EXIT = 480

LINE = re.compile(
    r"tssm: test: frame (\d+): cheats word 0x([0-9A-F]+) multiplier (\d+) health (\d+)/(\d+) "
    r"max sb (\d+) pat (\d+) powerups ([\d,]+) takedamage (\d+) flytoggle (\d+) flying (-?\d+) "
    r"extras 0x([0-9A-F]{8})([0-9A-F]{8}) chests (\d+) tasks (\d+)/(\d+)/(\d+) port 0x([0-9A-F]+) "
    r"following (\d+) y (-?[\d.]+)")


def run_game(exe, assets, folder, config, env_extra, timeout, boot="PT03", video=""):
    """One process of our own build with everything it writes in `folder`."""
    for sub in ("save", "mods-none", "frames"):
        os.makedirs(os.path.join(folder, sub), exist_ok=True)
    with open(os.path.join(folder, "config.ini"), "w", newline="\r\n") as f:
        f.write("[video]\naspect = 4:3\nwidth = 640\nheight = 480\nbackend = d3d9\n"
                "mode = windowed\n" + video + "[game]\nintro_movies = off\nboot = " + boot + "\n" + config)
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
        "SDL_AUDIO_DRIVER": "dummy",
    })
    env.update(env_extra)
    t0 = time.time()
    with open(os.path.join(folder, "stdout.txt"), "wb") as out:
        p = subprocess.Popen([exe], cwd=folder, env=env, stdout=out, stderr=subprocess.STDOUT)
        try:
            code = p.wait(timeout=timeout)
        except subprocess.TimeoutExpired:
            p.kill()
            p.wait()
            code = "timeout"
    log = os.path.join(folder, "tssm.log")
    text = ""
    if os.path.exists(log):
        with open(log, encoding="latin-1") as f:
            text = f.read()
    return code, text, time.time() - t0


def states(text):
    out = {}
    for m in LINE.finditer(text):
        g = m.groups()
        out[int(g[0])] = {
            "word": int(g[1], 16), "multiplier": int(g[2]), "health": int(g[3]),
            "max": int(g[4]), "sbmax": int(g[5]), "patmax": int(g[6]),
            "powerups": [int(x) for x in g[7].split(",")], "takedamage": int(g[8]),
            "flytoggle": int(g[9]), "flying": int(g[10]),
            "extras": (int(g[11], 16) << 32) | int(g[12], 16), "chests": int(g[13]),
            "not_given": int(g[14]), "given": int(g[15]), "done": int(g[16]),
            "port": int(g[17], 16), "following": int(g[18]), "y": float(g[19]),
        }
    return out


class Rows:
    def __init__(self, run):
        self.run = run
        self.rows = []

    def add(self, what, ok, detail=""):
        self.rows.append((self.run, what, bool(ok), detail))


def check_game(text, code, rows):
    s = states(text)
    rows.add("exited by itself", code == 0, "exit %s" % code)
    rows.add("the tab's codes are the game's",
             "tssm: cheats: the tab's 9 button codes are the game's" in text)
    need = [190, 210, 230, 250, 270, 290, 310, 330, 350, 370, 390, 410, 450, 470, 490, 510, 530,
            550, 570, 750, 770, 790, 970, 990, 1010, 1030, 1070, 1140, 1170, 1250, 1270, 1310, 1330, 1350,
            1370, 1390]
    missing = [f for f in need if f not in s]
    rows.add("state logged at every frame checked", not missing, "missing %s" % missing)
    if missing:
        return

    b = s[190]
    rows.add("before: nothing on",
             b["word"] == 0 and b["multiplier"] == 1 and b["takedamage"] == 1 and
             b["flytoggle"] == 0 and b["extras"] == 0 and b["port"] == 0,
             "word 0x%X, health %d/%d, tasks %d not given" % (b["word"], b["health"], b["max"],
                                                               b["not_given"]))

    a = s[210]
    rows.add("code max_health: six units each, bit 0x100",
             a["word"] == 0x100 and a["sbmax"] == 6 and a["patmax"] == 6 and
             a["powerups"][8:] == [3, 3] and a["health"] == b["health"],
             "max sb %d pat %d, health upgrades %s, health still %d" % (
                 a["sbmax"], a["patmax"], a["powerups"][8:], a["health"]))

    a = s[230]
    rows.add("code all_moves: every move at least 1, bit 0x20000",
             a["word"] == 0x20100 and all(x >= 1 for x in a["powerups"][:8]) and
             a["powerups"][:8] == [max(1, x) for x in b["powerups"][:8]],
             "moves %s (were %s)" % (a["powerups"][:8], b["powerups"][:8]))

    a = s[250]
    rows.add("code all_macho_moves: every move 2, bit 0x400000",
             a["word"] == 0x420100 and a["powerups"][:8] == [2] * 8, "moves %s" % a["powerups"][:8])

    a = s[270]
    rows.add("code all_tasks: no task left ungiven, bit 0x800000",
             a["word"] == 0xC20100 and a["not_given"] == 0 and
             a["given"] == b["given"] + b["not_given"] and a["done"] == b["done"],
             "tasks not given/given/done %d/%d/%d (were %d/%d/%d)" % (
                 a["not_given"], a["given"], a["done"], b["not_given"], b["given"], b["done"]))

    a = s[290]
    rows.add("code double_points: multiplier 2, bit 0x40000",
             a["word"] == 0xC60100 and a["multiplier"] == 2, "multiplier %d" % a["multiplier"])
    a = s[310]
    rows.add("code double_points again: bit off, multiplier stays 2 (the original's)",
             a["word"] == 0xC20100 and a["multiplier"] == 2,
             "word 0x%X multiplier %d" % (a["word"], a["multiplier"]))

    a = s[330]
    rows.add("code spongebob_caveman: bit 0x2000000", a["word"] == 0x2C20100, "0x%X" % a["word"])
    a = s[350]
    rows.add("code spongebob_ripped_shorts: takes the caveman costume off",
             a["word"] == 0x4C20100, "0x%X" % a["word"])
    a = s[370]
    rows.add("code patrick_caveman: bit 0x10000000, SpongeBob's kept",
             a["word"] == 0x14C20100, "0x%X" % a["word"])
    a = s[390]
    rows.add("code patrick_goofy_goober: takes Patrick's caveman costume off",
             a["word"] == 0xCC20100, "0x%X" % a["word"])

    rows.add("extra without the treasure chests: stays locked",
             "tssm: cheats: extra magnetic_pickup stays locked" in text and s[410]["extras"] == 0,
             "extras 0x%X with %d chests" % (s[410]["extras"], s[410]["chests"]))
    a = s[450]
    rows.add("port unlock_extras, then the extra: on", a["extras"] != 0 and a["port"] == 0x4 and
             "tssm: cheats: extra magnetic_pickup switched on from the tab" in text,
             "extras 0x%X" % a["extras"])
    magnet = a["extras"]
    a = s[470]
    rows.add("extra mermaid_spongebob: on beside it",
             a["extras"] & magnet and bin(a["extras"]).count("1") == 2 and
             "tssm: cheats: extra mermaid_spongebob switched on from the tab" in text,
             "extras 0x%X" % a["extras"])
    two = a["extras"]
    rows.add("extra tiny_foggers: on, then off again",
             bin(s[490]["extras"]).count("1") == 3 and s[510]["extras"] == two,
             "0x%X then 0x%X" % (s[490]["extras"], s[510]["extras"]))

    rows.add("a hit with no cheat: one health unit gone",
             s[530]["health"] == s[510]["health"] - 1,
             "%d to %d" % (s[510]["health"], s[530]["health"]))
    rows.add("refill: health at the maximum", s[550]["health"] == s[550]["max"] == 6,
             "%d/%d" % (s[550]["health"], s[550]["max"]))
    rows.add("port no_damage on: the developers' switch", s[570]["takedamage"] == 0 and
             s[570]["port"] == 0x5 and "tssm: cheats: no damage on" in text,
             "takedamage %d" % s[570]["takedamage"])
    rows.add("a hit with no_damage: no health gone", s[770]["health"] == s[750]["health"] == 6,
             "%d to %d" % (s[750]["health"], s[770]["health"]))
    rows.add("port no_damage off: the original's value back", s[790]["takedamage"] == 1 and
             "tssm: cheats: no damage off" in text, "takedamage %d" % s[790]["takedamage"])
    rows.add("a hit after it: one health unit gone", s[990]["health"] == s[970]["health"] - 1,
             "%d to %d" % (s[970]["health"], s[990]["health"]))

    rows.add("port fly on: the developers' switch, not flying yet",
             s[1010]["flytoggle"] == 1 and s[1010]["flying"] == 0 and s[1030]["flying"] == 0,
             "flytoggle %d" % s[1010]["flytoggle"])
    rows.add("white held, black pressed: flying", s[1070]["flying"] == 1,
             "flying %d" % s[1070]["flying"])
    rows.add("Y held: rising", s[1140]["y"] > s[1070]["y"] + 1.0,
             "y %.2f to %.2f" % (s[1070]["y"], s[1140]["y"]))
    rows.add("port fly off in mid-air: the buttons stay until landed",
             s[1170]["flytoggle"] == 1 and s[1170]["flying"] == 1 and s[1170]["port"] == 0x4,
             "flytoggle %d flying %d" % (s[1170]["flytoggle"], s[1170]["flying"]))
    rows.add("white and black again: landed, and the switch back at the original's",
             s[1250]["flying"] == 0 and s[1250]["flytoggle"] == 0 and
             "tssm: cheats: flight off" in text,
             "flytoggle %d flying %d" % (s[1250]["flytoggle"], s[1250]["flying"]))

    a = s[1270]
    rows.add("co-op: the host's state taken",
             a["following"] == 1 and a["word"] == 0x02000100 and a["extras"] == 0x4 and
             a["multiplier"] == 1 and a["takedamage"] == 0 and a["port"] == 0x1 and
             "taken from the host" in text,
             "word 0x%X extras 0x%X multiplier %d takedamage %d" % (
                 a["word"], a["extras"], a["multiplier"], a["takedamage"]))
    rows.add("co-op: a joiner's own request refused",
             "cheat code:all_tasks: not understood, or refused" in text and
             s[1310]["word"] == 0x02000100, "word 0x%X" % s[1310]["word"])
    a = s[1330]
    rows.add("co-op: released, its own settings back (unlock_extras only)",
             a["following"] == 0 and a["takedamage"] == 1 and a["port"] == 0x4,
             "port 0x%X takedamage %d" % (a["port"], a["takedamage"]))
    rows.add("all port cheats off", s[1350]["port"] == 0 and s[1350]["takedamage"] == 1 and
             s[1350]["flytoggle"] == 0, "port 0x%X" % s[1350]["port"])
    rows.add("an extra left on, locked again: can be switched off",
             s[1350]["extras"] == 0x4 and s[1370]["extras"] == 0 and
             "tssm: cheats: extra long_antennas switched off from the tab" in text,
             "extras 0x%X to 0x%X" % (s[1350]["extras"], s[1370]["extras"]))
    rows.add("and not on again: stays locked",
             s[1390]["extras"] == 0 and "tssm: cheats: extra long_antennas stays locked" in text,
             "extras 0x%X" % s[1390]["extras"])


def check_buttons(text, code, rows):
    s = states(text)
    rows.add("exited by itself", code == 0, "exit %s" % code)
    if 190 not in s or 470 not in s:
        rows.add("state logged", False, "frames 190 and 470 not both logged")
        return
    b, a = s[190], s[470]
    rows.add("before: nothing on", b["word"] == 0 and b["sbmax"] == 3 and b["patmax"] == 3,
             "word 0x%X max sb %d pat %d" % (b["word"], b["sbmax"], b["patmax"]))
    rows.add("X X X X Y X Y X on the pause screen: all health upgrades",
             a["word"] == 0x100 and a["sbmax"] == 6 and a["patmax"] == 6 and
             a["powerups"][8:] == [3, 3],
             "word 0x%X max sb %d pat %d" % (a["word"], a["sbmax"], a["patmax"]))
    rows.add("entered by the game, not the tab", "entered from the tab" not in text)


def check_off(text, code, rows):
    s = states(text)
    rows.add("exited by itself", code == 0, "exit %s" % code)
    rows.add("state logged", len(s) >= 40, "%d lines" % len(s))
    bad = [f for f, v in sorted(s.items())
           if v["word"] or v["multiplier"] != 1 or v["takedamage"] != 1 or v["flytoggle"] or
           v["flying"] or v["extras"] or v["port"] or v["following"]]
    rows.add("the original's values in every line", not bad and bool(s), "differs at %s" % bad[:5])
    lines = [l for l in text.splitlines() if l.startswith("tssm: cheats:")]
    rows.add("no cheat line but the table check",
             lines == ["tssm: cheats: the tab's 9 button codes are the game's"], "%s" % lines[:3])


def check_config(text, code, rows):
    s = states(text)
    rows.add("exited by itself", code == 0, "exit %s" % code)
    if 250 not in s or 270 not in s:
        rows.add("state logged", False, "frames 250 and 270 not both logged")
        return
    rows.add("[cheats] no_damage = on: in force from the level's start",
             all(v["takedamage"] == 0 and v["port"] == 0x1 for f, v in s.items() if f >= 100),
             "takedamage %d at frame 250" % s[250]["takedamage"])
    rows.add("a hit: no health gone", s[270]["health"] == s[250]["health"],
             "%d to %d" % (s[250]["health"], s[270]["health"]))
    rows.add("the other developers' switch untouched",
             all(v["flytoggle"] == 0 for v in s.values()))


# --- the 0.9.9 port cheats (iCheats.h, docs/CHEATS.md "More port cheats") ---------------------
#
# Each cheat's run has an "off" twin with the same input: the twin must show the original game.
# The second log line of TSSM_TEST_CHEATLOG gives the points and upgrade points, the third (the
# "more" line) the character, the SpongeBall, Hans, the flying Sonic Wave's life, the Patty
# Wagon's nitros, control, the challenge clocks and the record's two version 3 words;
# TSSM_TEST_PLAYERLOG and TSSM_TEST_CARLOG give the player's and the car's movement every frame.

MORE = re.compile(
    r"tssm: test: frame (\d+): more char (-?\d+) ball (\d+) oob (\d+) guitar ([-\d.]+) nitros (-?\d+) "
    r"ctl (\d+) timers ([-\d.]+)/([-\d.]+) goo (\d+)/(\d+)/(\d+) fruit ([-\d.]+) vy ([-\d.]+) "
    r"switches 0x([0-9A-F]+) values 0x([0-9A-F]+)")
POINTS = re.compile(r"tssm: test: frame (\d+): points (\d+) range (\d+) skill (-?\d+)")
PLAYER = re.compile(r"tssm: test: frame (\d+): player at \(([-\d.]+), ([-\d.]+), ([-\d.]+)\) vel y "
                    r"([-\d.]+) jump (\d+) anim (\S+)")
CARLINE = re.compile(r"tssm: test: frame (\d+): car dt [\d.]+ share [\d.]+ at \(([-\d.]+), ([-\d.]+), "
                     r"([-\d.]+)\) vel \(([-\d.]+), ([-\d.]+), ([-\d.]+)\)")
CAMLINE = re.compile(r"tssm: test: frame (\d+): camera at \([^)]*\), fly-through (on|off)")


def more_states(text):
    out = {}
    for m in MORE.finditer(text):
        g = m.groups()
        out[int(g[0])] = {"char": int(g[1]), "ball": int(g[2]), "oob": int(g[3]),
                          "guitar": float(g[4]), "nitros": int(g[5]), "ctl": int(g[6]),
                          "timer": float(g[7]), "macho": float(g[8]), "vy": float(g[13]),
                          "goo": (int(g[9]), int(g[10]), int(g[11])), "fruit": float(g[12]),
                          "switches": int(g[14], 16),
                          "values": int(g[15], 16)}
    return out


def points_states(text):
    return {int(m.group(1)): {"points": int(m.group(2)), "skill": int(m.group(4))}
            for m in POINTS.finditer(text)}


def player_states(text):
    return {int(m.group(1)): {"x": float(m.group(2)), "y": float(m.group(3)), "z": float(m.group(4)),
                              "vy": float(m.group(5)), "jump": int(m.group(6)), "anim": m.group(7)}
            for m in PLAYER.finditer(text)}


def car_states(text):
    out = {}
    for m in CARLINE.finditer(text):
        vx, vz = float(m.group(5)), float(m.group(7))
        out[int(m.group(1))] = {"x": float(m.group(2)), "z": float(m.group(4)),
                                "speed": (vx * vx + vz * vz) ** 0.5}
    return out


def flat(p, a, b):
    """The distance the player went over the ground from frame a to frame b."""
    return ((p[b]["x"] - p[a]["x"]) ** 2 + (p[b]["z"] - p[a]["z"]) ** 2) ** 0.5


def landed_after(p, first):
    """The first frame from `first` on with the player on the ground again (jump state 0)."""
    return next((f for f in sorted(p) if f >= first and p[f]["jump"] == 0), None)


def anim_runs(p):
    out, last = [], None
    for f in sorted(p):
        if p[f]["anim"] != last:
            out.append((f, p[f]["anim"]))
            last = p[f]["anim"]
    return out


# PT03, SpongeBob. The "on" run turns each cheat on, uses it and turns it off again; the twin has
# the same requests and buttons without the port: requests.
HEALTH_EVENTS = [
    (200, "port:infinite_health:on"), (220, "hit:1"), (260, "port:infinite_health:off"), (270, "refill"),
    (300, "port:moon_jump:on"), (420, "port:moon_jump:off"),
    (500, "port:super_jump:on"), (620, "port:super_jump:off"),
    (640, "port:points_button:on"), (735, "givebutton"), (740, "port:points_button:off"),
    (760, "port:upgrade_points:on"),
    (800, "port:teleport_box:on"), (820, "hit:1"), (860, "port:teleport_box:off"), (870, "refill"),
    (900, "port:quick_death:on"),
]
HEALTH_INPUT = "320:a+b/60,520:lt+a/60,660:y/60,920:lt+rt+back/4,9000:start"
HEALTH_EXIT = 1150


def check_health(text, code, rows, texts, on):
    s, pts, more, p = states(text), points_states(text), more_states(text), player_states(text)
    rows.add("exited by itself", code == 0, "exit %s" % code)
    need = [190, 230, 280, 310, 330, 380, 510, 650, 730, 740, 770, 830, 910, 930, 1140]
    missing = [f for f in need if f not in s or f not in pts or f not in more]
    rows.add("state logged at every frame checked", not missing, "missing %s" % missing)
    if missing or not p:
        return
    top = s[190]["max"]
    rows.add("infinite_health: a hit refilled at once" if on else "a hit takes one unit (the original)",
             s[230]["health"] == (top if on else top - 1), "%d/%d" % (s[230]["health"], s[230]["max"]))
    rise = p[380]["y"] - p[310]["y"]
    rows.add("moon_jump: A+B held rises (8 a second)" if on else "A+B: an ordinary jump",
             (rise > 4.0 and more[330]["vy"] > 7.0) if on else rise < 3.0,
             "rose %.2f, vel y %.2f" % (rise, more[330]["vy"]))
    peak = max(p[f]["y"] for f in range(520, 640) if f in p) - p[510]["y"]
    rows.add("super_jump: LT+A jumps far higher" if on else "LT+A: an ordinary jump",
             peak > 3.5 if on else peak < 2.5, "peak %.2f above the start" % peak)
    gained = pts[730]["points"] - pts[650]["points"]
    rows.add("points_button: Y held a second gives about 120" if on else "Y: no points",
             100 <= gained <= 140 if on else gained == 0, "%d points" % gained)
    given = pts[740]["points"] - pts[730]["points"]
    rows.add("the tab's Give points: 1,000 at once" if on else
             "Give points with the cheat off: refused, no points",
             given == 1000 and "1000 Manliness Points given from the tab" in text if on else
             given == 0 and "Give points refused" in text, "%d points" % given)
    rows.add("upgrade_points: 30 unspent upgrade points" if on else "no upgrade points",
             pts[770]["skill"] == (30 if on else 0), "skill %d" % pts[770]["skill"])
    rows.add("teleport_box: a hit does nothing" if on else "a hit takes one unit",
             s[830]["health"] == (top if on else top - 1), "%d/%d" % (s[830]["health"], s[830]["max"]))
    rows.add("quick_death: LT+RT+Back, health 0, then back at the checkpoint" if on else
             "LT+RT+Back: nothing happens",
             (s[930]["health"] == 0 and s[1140]["health"] == s[1140]["max"] and
              "tssm: cheats: quick death" in text) if on else
             (s[930]["health"] == top and "quick death" not in text),
             "health %d, then %d" % (s[930]["health"], s[1140]["health"]))
    words = set((v["switches"], v["values"]) for f, v in more.items() if f >= 950)
    rows.add("the record's words: only quick death and the upgrade points left on" if on else
             "the record's words: nothing on", words == ({(0x18, 0)} if on else {(0, 0)}),
             " ".join("%X/%X" % w for w in sorted(words)))


# PT03 again, with moon jump on in every run (it lifts the player for the spins): SpongeBob runs
# (up) at 300 for a second, runs again at 450 and lets go at 480, then rises and spins three times.
MOVE_INPUT = "300:up/60,450:up/30,600:a+b/60,665:x/4,715:x/4,765:x/4,9000:start"
MOVE_EXIT = 900


def check_move(text, code, rows, texts, which):
    p = player_states(text)
    rows.add("exited by itself", code == 0, "exit %s" % code)
    base = p if which == "off" else player_states(texts.get("move_off", ""))
    if not all(f in p for f in (300, 360, 480, 540)) or not all(f in base for f in (300, 360, 480, 540)):
        rows.add("player logged (this run and move_off)", False)
        return
    run, run0 = flat(p, 300, 360), flat(base, 300, 360)
    slide, slide0 = flat(p, 480, 540), flat(base, 480, 540)
    land, land0 = landed_after(p, 665), landed_after(base, 665)
    if which == "off":
        rows.add("the original: about 5 units in the second's run, no slide after letting go",
                 4.0 < run < 6.0 and slide < 0.1, "%.2f, slide %.2f" % (run, slide))
        rows.add("lands after the first spin's stall only", land is not None, "landed at %s" % land)
    elif which == "speed":
        rows.add("player_speed double: twice the distance", 1.8 * run0 < run < 2.2 * run0,
                 "%.2f against %.2f" % (run, run0))
    elif which == "slip":
        rows.add("slippery: slides on after letting go", slide > 1.0 and slide0 < 0.1,
                 "%.2f against %.2f" % (slide, slide0))
    elif which in ("spin", "float"):
        rows.add("spin_stall %s: later spins stall too, it lands later" % which,
                 land is not None and land0 is not None and land > land0 + 10,
                 "landed at %s against %s" % (land, land0))
        if which == "float":
            # A stalled frame: falling no faster than one frame's gravity (-0.5 at 60 fps).
            def held(q):
                return sum(1 for v in q.values() if v["anim"] == "Bspin01" and abs(v["vy"]) <= 0.6)
            mine, inf = held(p), held(player_states(texts.get("move_spin", "")))
            rows.add("floaty: the fall stops while spinning, more than with infinite", mine > inf + 10,
                     "%d frames against %d" % (mine, inf))
            spin = landed_after(player_states(texts.get("move_spin", "")), 665)
            rows.add("floaty lands later than infinite", spin is not None and land > spin,
                     "%s against %s" % (land, spin))


# Player speed at the owner's 120 frames a second and at 30: the same distance in a second.
def check_speed_rate(text, code, rows, texts, rate):
    p = player_states(text)
    rows.add("exited by itself", code == 0, "exit %s" % code)
    # The frames: TSSM_INPUT runs a second (60 frames of 60 fps time) from 300 at any rate, so
    # measure over the player's own run: from its first move to 1 s later is the same at any rate.
    base = player_states(texts.get("move_speed", ""))
    if 300 not in base or 360 not in base or not p:
        rows.add("player logged (this run and move_speed)", False)
        return
    moving = [f for f in sorted(p) if f > 300 and flat(p, 300, f) > 0.01]
    if not moving:
        rows.add("the player ran", False)
        return
    start = moving[0] - 1
    end = start + rate  # one second of frames
    if end not in p:
        rows.add("player logged a second after the start", False, "frame %d" % end)
        return
    one, one0 = flat(p, start, end), flat(base, 299, 359)
    rows.add("player_speed double at %d fps: the 60 fps distance in a second" % rate,
             abs(one - one0) < 0.15 * one0, "%.2f against %.2f" % (one, one0))


# The Sonic Wave (every move given): RT at 400. Its life stands at 6 with the cheat (the wave
# then ends by hitting the scenery), and counts down without it.
def check_guitar(text, code, rows, texts, on):
    more = more_states(text)
    rows.add("exited by itself", code == 0, "exit %s" % code)
    flying = [more[f]["guitar"] for f in sorted(more) if 470 <= f <= 700 and more[f]["guitar"] > 0]
    rows.add("the wave flew", len(flying) > 5, "%d lines" % len(flying))
    if not flying:
        return
    rows.add("infinite_guitar: its life stays 6" if on else "its life counts down (the original)",
             (min(flying) > 5.9) if on else (flying[-1] < flying[0] - 2.0),
             "%.2f to %.2f" % (flying[0], flying[-1]))


# The SpongeBowl (every move given): its button held from 400 for 5 s.
def check_bowl(text, code, rows, texts, on):
    p = player_states(text)
    rows.add("exited by itself", code == 0, "exit %s" % code)
    toss = next((f for f, a in anim_runs(p) if a == "BbowlToss01"), None)
    rows.add("bowl_aim: wound up until the button is let go (700)" if on else
             "bowled when the wind-up timed out (the original)",
             toss is not None and (toss >= 700 if on else toss < 500), "tossed at %s" % toss)


# Cruise boost (the bowl given at its first level): SpongeBob runs (up) from 380 and bowls at 420,
# 510 (and presses in between). A bowl started from a run keeps the whole run's speed.
CRUISE_INPUT = "380:up/240,420:b/4,450:b/4,480:b/4,510:b/4,540:b/4,9000:start"


def check_cruise(text, code, rows, texts, on):
    p = player_states(text)
    rows.add("exited by itself", code == 0, "exit %s" % code)
    base = player_states(texts.get("cruise_off", "")) if on else p
    start = next((f for f, a in anim_runs(p) if a == "BbowlStart01"), None)
    if start is None or start + 30 not in p or start not in base or start + 30 not in base:
        rows.add("a bowl from the run, logged here and in cruise_off", False, "start %s" % start)
        return
    went, went0 = flat(p, start, start + 30), flat(base, start, start + 30)
    if on:
        rows.add("cruise_boost: the bowl carries on at the run's speed (farther than cruise_off)",
                 went > 1.5 * went0, "%.2f against %.2f" % (went, went0))
    else:
        rows.add("a bowl from the run slows to a fifth of the speed (the original)", went < 1.6,
                 "%.2f units in its first 30 frames" % went)


# The character switch: PT01 (both characters), Mindy's start talk ended with the keyboard's
# backspace (B), then the white button (z) tapped at 1450 and 1650, or D-pad up, or held.
QUIT_KEYS = ",".join("%d:backspace/3" % f for f in range(650, 1360, 25))


def check_char(text, code, rows, texts, which):
    more = more_states(text)
    rows.add("exited by itself", code == 0, "exit %s" % code)
    if not all(f in more for f in (1440, 1500, 1640, 1700)):
        rows.add("state logged", False)
        return
    seq = (more[1440]["char"], more[1500]["char"], more[1640]["char"], more[1700]["char"])
    if which in ("on", "pad"):
        rows.add("switched to Patrick and back (%s)" % ("D-pad up" if which == "pad" else "LB tapped"),
                 seq == (0, 1, 1, 0) and "tssm: cheats: switched to Patrick" in text and
                 "tssm: cheats: switched to SpongeBob" in text, "characters %s" % (seq,))
    elif which == "held":
        rows.add("LB held a second: no switch", seq == (0, 0, 0, 0) and "switch tapped" not in text,
                 "characters %s" % (seq,))
    elif which == "fly":
        rows.add("white held and black pressed (flight): no switch",
                 seq[1] == 0 and "switch tapped" not in text, "characters %s" % (seq,))
    elif which == "dash":
        rows.add("hold to dash on LB too: the LB taps still switch (Patrick and back)",
                 seq == (0, 1, 1, 0) and "tssm: cheats: switched to SpongeBob" in text,
                 "characters %s" % (seq,))
        rows.add("no dash starts on LB while the character switch has it",
                 "no dash on lb: the character switch's button" in text and "dash started" not in text)
    else:
        rows.add("off: no switch", seq == (0, 0, 0, 0) and "switch tapped" not in text,
                 "characters %s" % (seq,))


def check_char_one(text, code, rows, texts):
    rows.add("exited by itself", code == 0, "exit %s" % code)
    rows.add("PT03 (SpongeBob only): no switch, the log says why",
             "could not switch to Patrick within 3 s (this level has one character only)" in text,
             "")


# Quick death with hold to dash on Back (the default button): LT+RT+Back pressed at 400 and held
# to 440. Back is quick death's at the press (no dash starts on it), so health is 0 by 420.
def check_death_dash(text, code, rows, texts):
    s = states(text)
    rows.add("exited by itself", code == 0, "exit %s" % code)
    if not all(f in s for f in (390, 420)):
        rows.add("state logged", False)
        return
    rows.add("LT+RT+Back with the dash on Back: health 0 at the press, before Back is let go",
             s[390]["health"] > 0 and s[420]["health"] == 0 and "tssm: cheats: quick death" in text,
             "health %d, then %d at 420" % (s[390]["health"], s[420]["health"]))
    rows.add("no dash started on that Back (the log says why)",
             "no dash: LT+RT+Back is quick death's" in text and "dash started" not in text)


# No Hans: the player put at (3000, 20, 3000), far outside PT03's box, at 300.
def check_hans(text, code, rows, texts, which):
    more = more_states(text)
    rows.add("exited by itself", code == 0, "exit %s" % code)
    late = [more[f]["oob"] for f in sorted(more) if f >= 330]
    if which == "off":
        rows.add("outside the box: Hans comes (the original)", late and max(late) == 1, "oob %s" % late[:3])
    else:
        rows.add("no_hans %s: Hans never comes" % which, late and max(late) == 0, "oob %s" % late[:3])


# Pause timers: BB01's Time Challenge (task 2) started at 200, the talk gone through with A.
A_TALK = ",".join("%d:a/4" % f for f in range(400, 760, 40))


def check_timer(text, code, rows, texts, on):
    more = more_states(text)
    rows.add("exited by itself", code == 0, "exit %s" % code)
    off = more if not on else more_states(texts.get("timer_off", ""))
    if 1100 not in more or 1100 not in off:
        rows.add("state logged (this run and timer_off)", False)
        return
    if on:
        rows.add("pause_timer: the challenge clock stands at 0 while it runs in timer_off",
                 more[1100]["timer"] == 0.0 and off[1100]["timer"] > 2.0,
                 "%.2f against %.2f" % (more[1100]["timer"], off[1100]["timer"]))
    else:
        rows.add("the challenge clock runs (the original)", more[1100]["timer"] > 2.0,
                 "%.2f" % more[1100]["timer"])


# The Patty Wagon: BB01, Mindy's ring challenge (task 3) talked through, then driven with A held
# from 1000; 15 nitros given at 1050 through the pickup check; RT at 1150 and 1250. (The first ring
# runs out at about 1290 and takes control: everything is checked before that.)
CAR_INPUT = A_TALK + ",1000:a/800,1150:rt/4,1250:rt/4,9000:start"
CAR_EXIT = 1400


def check_car(text, code, rows, texts, which):
    more, car = more_states(text), car_states(text)
    rows.add("exited by itself", code == 0, "exit %s" % code)
    if which == "death":
        s = states(text)
        rows.add("quick_death in the Patty Wagon: wrecked, then the game's own lost chance",
                 "tssm: cheats: quick death (Patty Wagon: wrecked)" in text and
                 any(v["health"] == 0 for f, v in s.items() if 1000 < f < 1300) and
                 "tssm: a lost chance: the level is reset" in text[text.find("quick death"):],
                 "first 0 at %s" % next((f for f in sorted(s) if f > 1000 and s[f]["health"] == 0), None))
        return
    if not all(f in more for f in (1060, 1190, 1240, 1280)) or not car:
        rows.add("state logged", False)
        return
    n = (more[1060]["nitros"], more[1240]["nitros"], more[1280]["nitros"])
    base = car_states(texts.get("car_off", ""))
    top = max((v["speed"] for f, v in car.items() if 1150 <= f <= 1285), default=0.0)
    top0 = max((v["speed"] for f, v in base.items() if 1150 <= f <= 1285), default=0.0)
    if which == "off":
        rows.add("15 given: held to 10, one used by a boost, none by RT during it (the original)",
                 n == (10, 9, 9),
                 "nitros %s" % (n,))
    elif which == "nitro":
        rows.add("nitro_limit 20, infinite_nitros: 15 held, none used", n == (15, 15, 15),
                 "nitros %s" % (n,))
    elif which == "far":
        rows.add("nitro_far: faster than car_off's boost", top > top0 + 1.0,
                 "%.2f against %.2f" % (top, top0))
    elif which == "always":
        noboost = car_states(texts.get("car_noboost", ""))
        top1 = max((v["speed"] for f, v in noboost.items() if 1100 <= f <= 1190), default=0.0)
        mine = max((v["speed"] for f, v in car.items() if 1100 <= f <= 1190), default=0.0)
        rows.add("always_boost: boosting before any RT, faster than without", mine > top1 + 1.0 and
                 more[1190]["nitros"] == 10, "%.2f against %.2f, nitros %d" % (mine, top1, more[1190]["nitros"]))



# Instant fly-through skips: BB01's opening fly-through (from about frame 20), A at 60.
def check_fly(text, code, rows, texts, on):
    cam = {int(m.group(1)): m.group(2) for m in CAMLINE.finditer(text)}
    rows.add("exited by itself", code == 0, "exit %s" % code)
    rows.add("the fly-through running before the press", cam.get(50) == "on", "%s" % cam.get(50))
    rows.add("flythrough_skip: A skips it at once" if on else
             "A in its first second: not skipped (the original)",
             cam.get(80) == ("off" if on else "on"), "at 80: %s" % cam.get(80))


# Move while talking: BB01's start talk (Mindy), after the fly-through is skipped with A at 100,
# takes control (talk box, 0x10) without it.
def check_talk(text, code, rows, texts, on):
    more = more_states(text)
    rows.add("exited by itself", code == 0, "exit %s" % code)
    talk = [f for f, v in more.items() if 300 <= f <= 700 and v["ctl"] & 0x10]
    rows.add("talk_control: the talk takes no control" if on else "the talk takes control (0x10)",
             (not talk) if on else bool(talk), "%d lines with 0x10" % len(talk))
    # A trap tag partway through a text (trigger_trap) is gated too; BB01's talk has none, so
    # only its log line could show one, and with the cheat off it never prints.
    traps = text.count("a trap tag in the text took no control")
    rows.add("talk_control: no trap tag took control either" if on else
             "off: the trap tag gate stays out of the way",
             (not talk) if on else traps == 0, "%d trap tags skipped" % traps)


NL = "\n"
MORE_RUNS = {}


def more_run(name, check, config="", boot="PT03", video="", **env):
    MORE_RUNS[name] = (config, env, check, boot, video)


more_run("health_on", lambda t, c, r, x: check_health(t, c, r, x, True),
         TSSM_TEST_CHEAT=",".join("%d:%s" % e for e in HEALTH_EVENTS), TSSM_INPUT=HEALTH_INPUT,
         TSSM_TEST_PLAYERLOG="300-650", TSSM_EXIT_AFTER=str(HEALTH_EXIT))
more_run("health_off", lambda t, c, r, x: check_health(t, c, r, x, False),
         TSSM_TEST_CHEAT=",".join("%d:%s" % e for e in HEALTH_EVENTS if not e[1].startswith("port:")),
         TSSM_INPUT=HEALTH_INPUT, TSSM_TEST_PLAYERLOG="300-650", TSSM_EXIT_AFTER=str(HEALTH_EXIT))
for _w, _cfg in (("off", ""), ("speed", "player_speed = double"), ("slip", "slippery = on"),
                 ("spin", "spin_stall = infinite"), ("float", "spin_stall = floaty")):
    more_run("move_" + _w, (lambda w: lambda t, c, r, x: check_move(t, c, r, x, w))(_w),
             "[cheats]" + NL + "moon_jump = on" + NL + _cfg + NL, TSSM_INPUT=MOVE_INPUT,
             TSSM_TEST_PLAYERLOG="280-900", TSSM_EXIT_AFTER=str(MOVE_EXIT))
for _rate in (120, 30):
    more_run("speed_%d" % _rate, (lambda r_: lambda t, c, r, x: check_speed_rate(t, c, r, x, r_))(_rate),
             "[cheats]" + NL + "player_speed = double" + NL,
             video="framerate = %d%svsync = off%s" % (_rate, NL, NL),
             TSSM_INPUT="300:up/%d,9000:start" % (_rate + _rate // 2),
             TSSM_TEST_PLAYERLOG="280-%d" % (300 + 2 * _rate + 60), TSSM_EXIT_AFTER=str(300 + 2 * _rate + 80))
for _on in (False, True):
    _s = "on" if _on else "off"
    more_run("guitar_" + _s, (lambda o: lambda t, c, r, x: check_guitar(t, c, r, x, o))(_on),
             "[cheats]" + NL + ("infinite_guitar = on" if _on else "") + NL, TSSM_TEST_POWERUP="200:2",
             TSSM_INPUT="400:rt/4,9000:start", TSSM_EXIT_AFTER="1000")
    more_run("bowl_" + _s, (lambda o: lambda t, c, r, x: check_bowl(t, c, r, x, o))(_on),
             "[cheats]" + NL + ("bowl_aim = on" if _on else "") + NL, TSSM_TEST_POWERUP="200:1",
             TSSM_INPUT="400:b/300,9000:start", TSSM_TEST_PLAYERLOG="390-760", TSSM_EXIT_AFTER="760")
    more_run("timer_" + _s, (lambda o: lambda t, c, r, x: check_timer(t, c, r, x, o))(_on),
             "[cheats]" + NL + ("pause_timer = on" if _on else "") + NL + "[extras]" + NL + "frame_lock = xbox" + NL,
             boot="BB01", TSSM_TEST_CHALLENGE="200:task:2", TSSM_INPUT=A_TALK + ",9000:start",
             TSSM_EXIT_AFTER="1110")
    more_run("fly_" + _s, (lambda o: lambda t, c, r, x: check_fly(t, c, r, x, o))(_on),
             "[cheats]" + NL + ("flythrough_skip = on" if _on else "") + NL, boot="BB01",
             TSSM_INPUT="60:a/4,9000:start", TSSM_TEST_CAMLOG="10", TSSM_EXIT_AFTER="120")
    more_run("talk_" + _s, (lambda o: lambda t, c, r, x: check_talk(t, c, r, x, o))(_on),
             "[cheats]" + NL + ("talk_control = on" if _on else "") + NL, boot="BB01",
             TSSM_INPUT="100:a/4,9000:start", TSSM_EXIT_AFTER="720")
for _on in (False, True):
    more_run("cruise_" + ("on" if _on else "off"), (lambda o: lambda t, c, r, x: check_cruise(t, c, r, x, o))(_on),
             "[cheats]" + NL + ("cruise_boost = on" if _on else "") + NL, TSSM_TEST_POWERUP="200:1",
             TSSM_INPUT=CRUISE_INPUT, TSSM_TEST_PLAYERLOG="370-600", TSSM_EXIT_AFTER="600")
for _w, _cfg, _keys in (("off", "", ",1450:z/10,1650:z/10"),
                        ("on", "character_switch = on", ",1450:z/10,1650:z/10"),
                        ("pad", "character_switch = on" + NL + "character_switch_button = dpad_up" + NL +
                         "[input]" + NL + "dpad_move_off = on", ",1450:up/4,1650:up/4"),
                        ("held", "character_switch = on", ",1450:z/60"),
                        ("fly", "character_switch = on" + NL + "fly = on", ",1450:z/20,1458:c/4"),
                        ("dash", "character_switch = on" + NL + "[gameplay]" + NL + "hold_dash = on" + NL +
                         "dash_button = lb", ",1450:z/10,1650:z/10")):
    more_run("char_" + _w, (lambda w: lambda t, c, r, x: check_char(t, c, r, x, w))(_w),
             "[cheats]" + NL + _cfg + NL, boot="PT01", TSSM_TEST_KEYS=QUIT_KEYS + _keys,
             TSSM_EXIT_AFTER="1800")
more_run("death_dash", check_death_dash,
         "[cheats]" + NL + "quick_death = on" + NL + "[gameplay]" + NL + "hold_dash = on" + NL,
         TSSM_INPUT="400:lt+rt+back/40,9000:start", TSSM_EXIT_AFTER="500")
more_run("char_pt03", check_char_one, "[cheats]" + NL + "character_switch = on" + NL,
         TSSM_INPUT="400:white/10,9000:start", TSSM_EXIT_AFTER="700")
for _w, _cfg in (("off", ""), ("edge", "no_hans = world_edge"), ("all", "no_hans = all")):
    more_run("hans_" + _w, (lambda w: lambda t, c, r, x: check_hans(t, c, r, x, w))(_w),
             "[cheats]" + NL + _cfg + NL, TSSM_TEST_PLACE="300:3000:20:3000", TSSM_INPUT="9000:start",
             TSSM_EXIT_AFTER="600")
for _w, _cfg, _input in (("off", "", CAR_INPUT), ("nitro", "infinite_nitros = on" + NL + "nitro_limit = 20", CAR_INPUT),
                         ("far", "nitro_far = on", CAR_INPUT),
                         ("noboost", "", A_TALK + ",1000:a/800,9000:start"),
                         ("always", "always_boost = on", A_TALK + ",1000:a/800,9000:start")):
    more_run("car_" + _w, (lambda w: lambda t, c, r, x: check_car(t, c, r, x, w))(_w),
             "[cheats]" + NL + _cfg + NL + "[extras]" + NL + "frame_lock = xbox" + NL, boot="BB01",
             TSSM_TEST_CHALLENGE="200:task:3", TSSM_TEST_CHEAT="1050:nitro:15", TSSM_INPUT=_input,
             TSSM_TEST_CARLOG="1000-1300", TSSM_EXIT_AFTER=str(CAR_EXIT))
# Quick death in the Patty Wagon standing at BB01's start (as gameplay_runs.py's wrecks): the
# fly-through skipped, Mindy's start talk gone through, LT+RT+Back at 1000.
more_run("car_death", lambda t, c, r, x: check_car(t, c, r, x, "death"),
         "[cheats]" + NL + "quick_death = on" + NL + "[extras]" + NL + "frame_lock = xbox" + NL, boot="BB01",
         TSSM_INPUT="100:a/4," + A_TALK + ",1000:lt+rt+back/4,9000:start", TSSM_EXIT_AFTER="1600")


# Goo Stays Frozen and No Fruit Decay (PT01, the level with goo and freezy fruit). The "more" line's
# goo field counts the goo instances freezing/frozen/melting; zFXGooFreeze also sets the level's
# unused instance slots of the same freeze group (the original's own way), which run through to
# normal at once without the cheat and stay frozen with it. Its fruit field is the lowest running
# fruit timer (-1: none; 0.00: a fruit the game has broken, waiting for the next frame).
GOO_FREEZE = 1500
GOO_EXIT = 2800


def check_goo(text, code, rows, texts, on):
    more = more_states(text)
    rows.add("exited by itself", code == 0, "exit %s" % code)
    rows.add("the goo froze as a freezy fruit's hit freezes it",
             "frozen as by a freezy fruit" in text and "cheat goofreeze: not understood" not in text)
    need = [GOO_FREEZE - 10, 1610, 1640, 2500, 2560, 2700, 2790]
    missing = [f for f in need if f not in more]
    rows.add("state logged", not missing, "missing %s" % missing)
    if missing:
        return
    seq = " ".join("%d:%d/%d/%d" % ((f,) + more[f]["goo"]) for f in need)
    rows.add("normal goo before the freeze", more[GOO_FREEZE - 10]["goo"] == (0, 0, 0), seq)
    if on:
        frozen = [f for f in sorted(more) if f >= 1640 and more[f]["goo"][1] == 0]
        rows.add("goo_frozen: frozen from 1640 to the end (21 s), never melting",
                 not frozen and all(more[f]["goo"][2] == 0 for f in more if f >= GOO_FREEZE), seq)
    else:
        rows.add("the original: frozen at 1640 and 2500, melting at 2560, normal by 2700",
                 more[1640]["goo"][1] > 0 and more[2500]["goo"][1] > 0 and more[2560]["goo"][2] > 0 and
                 more[2700]["goo"] == (0, 0, 0), seq)


def check_fruit(text, code, rows, texts, on):
    more = more_states(text)
    rows.add("exited by itself", code == 0, "exit %s" % code)
    rows.add("switched to Patrick", "tssm: cheats: switched to Patrick" in text)
    need = [1550, 1600, 1700, 2300, 2500, 2690]
    missing = [f for f in need if f not in more]
    rows.add("state logged", not missing, "missing %s" % missing)
    if missing:
        return
    seq = " ".join("%d:%.2f" % (f, more[f]["fruit"]) for f in need)
    rows.add("no fruit timer before the pick-up, one after", more[1550]["fruit"] < 0 < more[1600]["fruit"], seq)
    if on:
        rows.add("fruit_no_decay: the timer stays 15.00 (carried, thrown, lying)",
                 all(more[f]["fruit"] == 15.0 for f in need[1:]), seq)
    else:
        rows.add("the original: about 15 s after the pick-up the fruit is gone",
                 more[1700]["fruit"] < more[1600]["fruit"] and 0.0 < more[2300]["fruit"] < 3.0 and
                 more[2500]["fruit"] < 0 and more[2690]["fruit"] < 0, seq)


def check_fruitkill(text, code, rows, texts, on):
    more = more_states(text)
    rows.add("exited by itself", code == 0, "exit %s" % code)
    rows.add("the hit landed while the fruit was carried",
             "frame 1600: hit 1: zEntPlayer_Damage returned 1" in text, "")
    if not all(f in more for f in (1590, 1620, 1890)):
        rows.add("state logged", False)
        return
    seq = " ".join("%d:%.2f" % (f, more[f]["fruit"]) for f in (1590, 1620, 1890))
    rows.add("carried before the hit, broken by it%s" % (" (fruit_no_decay does not keep it)" if on else ""),
             more[1590]["fruit"] > 0 and more[1620]["fruit"] < 0 and more[1890]["fruit"] < 0, seq)


_GOO_PLACE = "1450:17.27:-9:1.18:90"
# Patrick stands south of the third freezy fruit (-12.8, -26.9), facing it.
_FRUIT_PLACE = "1520:-12.8:-9:-28.4:0"
for _on in (True, False):
    _s = "on" if _on else "off"
    more_run("goo_" + _s, (lambda o: lambda t, c, r, x: check_goo(t, c, r, x, o))(_on),
             "[cheats]" + NL + "no_damage = on" + NL + "goo_frozen = " + _s + NL, boot="PT01",
             TSSM_TEST_KEYS=QUIT_KEYS, TSSM_TEST_PLACE=_GOO_PLACE, TSSM_TEST_PLACE_CAMERA="reset",
             TSSM_TEST_HOLD="1451-%d" % GOO_EXIT, TSSM_TEST_CHEAT="%d:goofreeze" % GOO_FREEZE,
             TSSM_CAPTURE_FRAMES="1490,1700,2700", TSSM_EXIT_AFTER=str(GOO_EXIT))
    more_run("fruit_" + _s, (lambda o: lambda t, c, r, x: check_fruit(t, c, r, x, o))(_on),
             "[cheats]" + NL + "no_damage = on" + NL + "character_switch = on" + NL +
             "fruit_no_decay = " + _s + NL, boot="PT01",
             TSSM_TEST_KEYS=QUIT_KEYS + ",1450:z/10,1560:e/4,1630:e/4", TSSM_TEST_POWERUP="1440:1",
             TSSM_TEST_PLACE=_FRUIT_PLACE, TSSM_TEST_PLACE_CAMERA="reset",
             TSSM_CAPTURE_FRAMES="1600,1700,2600", TSSM_EXIT_AFTER="2700")
    more_run("fruitkill_" + _s, (lambda o: lambda t, c, r, x: check_fruitkill(t, c, r, x, o))(_on),
             "[cheats]" + NL + "character_switch = on" + NL + "fruit_no_decay = " + _s + NL, boot="PT01",
             TSSM_TEST_KEYS=QUIT_KEYS + ",1450:z/10,1560:e/4", TSSM_TEST_POWERUP="1440:1",
             TSSM_TEST_PLACE=_FRUIT_PLACE, TSSM_TEST_PLACE_CAMERA="reset", TSSM_TEST_CHEAT="1600:hit:1",
             TSSM_CAPTURE_FRAMES="1595,1800", TSSM_EXIT_AFTER="1900")


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--exe", required=True)
    ap.add_argument("--assets", default=os.environ.get("TSSM_ASSETS"))
    ap.add_argument("--out", required=True)
    ap.add_argument("--runs", default=",".join(["game", "buttons", "off", "config"] + list(MORE_RUNS)))
    ap.add_argument("--timeout", type=float, default=150.0)
    args = ap.parse_args()
    if not args.assets:
        sys.exit("--assets (or TSSM_ASSETS) is needed")
    exe = os.path.abspath(args.exe)
    out = os.path.abspath(args.out)

    runs = {
        "game": ("", {"TSSM_TEST_CHEAT": ",".join("%d:%s" % e for e in GAME_EVENTS),
                      "TSSM_INPUT": GAME_INPUT, "TSSM_EXIT_AFTER": str(GAME_EXIT)}, check_game),
        "buttons": ("", {"TSSM_INPUT": BUTTONS_INPUT, "TSSM_EXIT_AFTER": str(BUTTONS_EXIT)},
                    check_buttons),
        "off": ("", {"TSSM_INPUT": "9000:start", "TSSM_EXIT_AFTER": "600"}, check_off),
        "config": ("[cheats]\nno_damage = on\n",
                   {"TSSM_TEST_CHEAT": "260:hit:1", "TSSM_INPUT": "9000:start",
                    "TSSM_EXIT_AFTER": "300"}, check_config),
    }

    all_rows = []
    texts = {}
    for name in args.runs.split(","):
        if name not in runs and name not in MORE_RUNS:
            sys.exit("unknown run '%s'" % name)
        folder = os.path.join(out, name)
        rows = Rows(name)
        if name in runs:
            config, env, check = runs[name]
            code, text, seconds = run_game(exe, args.assets, folder, config, env, args.timeout)
            check(text, code, rows)
        else:
            # The 0.9.9 cheats' runs: their checks also see the runs before them (the twins).
            config, env, check, boot, video = MORE_RUNS[name]
            code, text, seconds = run_game(exe, args.assets, folder, config, env, args.timeout,
                                           boot=boot, video=video)
            try:
                check(text, code, rows, texts)
            except (KeyError, ValueError, TypeError, ZeroDivisionError) as e:
                rows.add("the log has what the checks read", False, "%s: %s" % (type(e).__name__, e))
        texts[name] = text
        all_rows += rows.rows
        print("%s: exit %s after %.1f s, %d log lines" % (name, code, seconds,
                                                        len(text.splitlines())), flush=True)

    failed = 0
    for run, what, ok, detail in all_rows:
        failed += 0 if ok else 1
        print("%-4s %-11s %s%s" % ("PASS" if ok else "FAIL", run, what,
                                  " [%s]" % detail if detail else ""))
    print("%d of %d rows passed" % (len(all_rows) - failed, len(all_rows)))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
