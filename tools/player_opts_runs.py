#!/usr/bin/env python3
"""Scripted runs of the Enhancements tab's "Player options" (src/SB/Core/pc/iPlayerOpts.h).

    python tools/player_opts_runs.py --exe build-pc/tssm.exe --assets DIR --out DIR [--runs LIST]

Each run boots tssm.exe straight into a level with a config.ini, save folder and log of its own
in --out (tools/gameplay_runs.py's run_game) and reads the game from TSSM_TEST_OPTSLOG (every
frame or every few: the word in force, each move's power-up as saved and as used, the dash's
scale, whether the game is paused, the frame's time step, where the player is, which SpongeBowl
is out) and the Fogger lines the game logs once a size. A test keyboard (TSSM_TEST_KEYS) presses
backspace (the game's B) until Mindy's start-of-level talk is over, as gameplay_runs.py does;
every frame number is scaled with the frame rate (60 is 1x), so the runs at 30 and 120 frames a
second do the same in the same time.

The dash (PT01: SpongeBob put down on the start platform facing its long side, w held):
  dash_on_<fps>  [gameplay] hold_dash = on, w and tab (Back) held for 0.5 s, at 30, 60 and 120
                 frames a second: his top running speed is twice the off twin's (9 to 11 units a
                 second against 4.5 to 5.5), and the game is not paused when tab is let go (a
                 hold is no tap: no upgrade window).
  dash_off_<fps> the same with hold_dash off and w alone: 4.5 to 5.5 units a second.
  dash_unheld    hold_dash on, w alone: as the off twin.
  dash_lb        dash_button = lb: w and z (white) held: twice the speed; then a tab press opens
                 the upgrade window at once (Back is the game's again).
  tap_on         hold_dash on, tab tapped (5 frames): the press reaches the game when let go, and
                 the game's upgrade window opens (the game paused, a picture taken).
  tap_off        hold_dash off, the same tap: the window opens at the press, as the original.

The upgrades turned off (PT01, every move's power-up set to 2, the upgrade, as a save that bought
them all; the SpongeBowl bowled with backspace held, then let go):
  upg_bowl_off   [upgrades] spongebowl_off = on: the save's power-ups stay 22222222, the moves use
                 22122222, and the plain bowl rolls (bowl 10).
  upg_bowl_on    nothing turned off: 22222222 used, the upgraded (macho) bowl rolls (bowl 01).
  upg_all_off    every move's upgrade off: 11111111 used, the save's still 22222222.
  upg_switch     turned off while the upgraded bowl rolls: the moves keep 2 for the bowl until it
                 is gone, then use 1.

The Fogger size (AM01's arena: SpongeBob stands where its first Foggers come, kept from harm):
  fog_2x         [gameplay] fogger_size = 2: a Fogger is drawn at 2 times its model's size.
  fog_half_tiny  0.5 with the Tiny Foggers cheat on: 0.275 (the cheat's 0.55 times 0.5).
  fog_1x         1: no Fogger line (Process's own scale only, as the original), pictures to
                 compare.

The overlay's Upgrades button (TSSM_TEST_UPGRADES_BUTTON presses it as the button does):
  button_play    in play: the game gets one Back and its upgrade window opens (paused).
  button_paused  pressed with the pause screen up: nothing is handed to the game.

The same button clicked for real (TSSM_GUI_CLICK: SDL's mouse events at the button, as a mouse
sends them; the overlay opened over play with TSSM_GUI_OPEN_AT, a picture of it taken first):
  click_play     in play: the click closes the overlay, the game's upgrade window opens (paused, a
                 picture taken), and B closes it again (play goes on).
  click_off      menu_button off: no Upgrades button is drawn (the log says so, the picture shows
                 Resume and Quit game only); the game is never paused.
  click_paused   over the pause screen: the button is greyed out, the click does nothing.

Run it under the GPU lock when other jobs use the GPU. Exits 0 when every row passed. Only the
Python standard library is used.
"""

import argparse
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gameplay_runs as gp  # noqa: E402

OPTS = re.compile(
    r"tssm: player options: frame (\d+) word 0x([0-9A-F]{8}) following (\d) powerup (\d+) used (\d+) "
    r"dash (on|off) scale ([\d.]+) fogger ([\d.]+) paused (\d) control_off (\d) dt ([\d.]+) "
    r"at \((-?[\d.]+), (-?[\d.]+), (-?[\d.]+)\) bowl (\d)(\d)")
FOGGER = re.compile(r"tssm: player options: a Fogger \(this game's\) is drawn at ([\d.]+) times")

# PT01's start platform, facing its long side (z down from 51 to about 41).
PLACE = (35.60, 10.00, 51.00, 180)
NO_DAMAGE = "[cheats]\nno_damage = on\n"


def frames(f, fps):
    return int(round(f * fps / 60.0))


def quit_keys(fps):
    return ",".join("%d:backspace/%d" % (frames(f, fps), max(2, frames(3, fps)))
                    for f in range(650, 1360, 25))


def dash_env(fps, keys, every=1):
    """PT01, put down at 1450 (scaled), the test keys after Mindy's talk."""
    return {"TSSM_TEST_OPTSLOG": str(every), "TSSM_TEST_POWERUP": "%d:1" % frames(1440, fps),
            "TSSM_TEST_PLACE": "%d:%.2f:%.2f:%.2f:%d" % ((frames(1450, fps),) + PLACE),
            "TSSM_TEST_KEYS": quit_keys(fps) + ("," + keys if keys else "")}


def fps_config(fps):
    return "[video]\nframerate = %d\nvsync = off\n" % fps


def opts_log(text):
    out = []
    for m in OPTS.finditer(text):
        g = m.groups()
        out.append({"frame": int(g[0]), "word": int(g[1], 16), "following": int(g[2]), "raw": g[3],
                    "used": g[4], "dash": g[5], "scale": float(g[6]), "fogger": float(g[7]),
                    "paused": int(g[8]), "ctrl": int(g[9]), "dt": float(g[10]),
                    "pos": (float(g[11]), float(g[12]), float(g[13])), "bowl": g[14] + g[15]})
    return out


def top_speed(log, first, last):
    """The fastest ground speed over 6-frame spans inside frames first..last (by the log's time)."""
    span = [r for r in log if first <= r["frame"] <= last]
    best = 0.0
    for i in range(len(span) - 6):
        a, b = span[i], span[i + 6]
        t = sum(r["dt"] for r in span[i + 1:i + 7])
        if t <= 0:
            continue
        d = ((b["pos"][0] - a["pos"][0]) ** 2 + (b["pos"][2] - a["pos"][2]) ** 2) ** 0.5
        best = max(best, d / t)
    return best


def dash_run(fps, on, held, button="tab"):
    keys = "%d:w%s/%d" % (frames(1460, fps), "+" + button if held else "", frames(30, fps))
    cfg = NO_DAMAGE + fps_config(fps) + "[gameplay]\nhold_dash = %s\n" % ("on" if on else "off")
    if button == "z":
        cfg += "dash_button = lb\n"
        # Then Back, tapped: the game's own again.
        keys += ",%d:tab/%d" % (frames(1530, fps), frames(5, fps))
    return ("PT01", cfg, [], frames(1580, fps), "", dash_env(fps, keys))


RUNS = {}
for _fps in (30, 60, 120):
    RUNS["dash_on_%d" % _fps] = dash_run(_fps, True, True)
    RUNS["dash_off_%d" % _fps] = dash_run(_fps, False, False)
RUNS["dash_unheld"] = dash_run(60, True, False)
RUNS["dash_lb"] = dash_run(60, True, True, "z")
for _name, _on in (("tap_on", True), ("tap_off", False)):
    RUNS[_name] = ("PT01", NO_DAMAGE + "[gameplay]\nhold_dash = %s\n" % ("on" if _on else "off"), [], 1560,
                   "1500", dash_env(60, "1470:tab/5", 1))

# The bowl: backspace held 30 frames from 1470 (wind-up), let go: it rolls.
UPG_ENV = {"TSSM_TEST_OPTSLOG": "1", "TSSM_TEST_POWERUP": "1440:2",
           "TSSM_TEST_PLACE": "1450:%.2f:%.2f:%.2f:%d" % PLACE,
           "TSSM_TEST_KEYS": quit_keys(60) + ",1470:backspace/30"}
ALL_OFF = "".join("%s = on\n" % k for k in ("karate_spin_off", "bash_off", "spongebowl_off", "sonic_wave_off",
                                            "star_spin_off", "cartwheel_off", "smash_off", "throw_off"))
RUNS["upg_bowl_off"] = ("PT01", NO_DAMAGE + "[upgrades]\nspongebowl_off = on\n", [], 1600, "1510", UPG_ENV)
RUNS["upg_bowl_on"] = ("PT01", NO_DAMAGE, [], 1600, "1510", UPG_ENV)
RUNS["upg_all_off"] = ("PT01", NO_DAMAGE + "[upgrades]\n" + ALL_OFF, [], 1600, "", UPG_ENV)
RUNS["upg_switch"] = ("PT01", NO_DAMAGE, [], 2200, "",
                      dict(UPG_ENV, TSSM_TEST_OPTSSET="0:upgrades.spongebowl_off:off"))

# The overlay's Upgrades button (TSSM_TEST_UPGRADES_BUTTON presses it as the button does): in
# play the game's upgrade window opens; at the pause screen (Start held from 1475) nothing.
RUNS["button_play"] = ("PT01", NO_DAMAGE + "[upgrades]\nmenu_button = on\n", [], 1560, "1500",
                       dict(dash_env(60, "", 1), TSSM_TEST_UPGRADES_BUTTON="1470"))
RUNS["button_paused"] = ("PT01", NO_DAMAGE + "[upgrades]\nmenu_button = on\n", [], 1560, "1500",
                         dict(dash_env(60, "1470:escape/4", 1), TSSM_TEST_UPGRADES_BUTTON="1475"))

# The real click: the overlay opens at present 1480 (frame 1468 or so, after the player is put down)
# and the button is clicked from present 1500; B (backspace) at 1600 closes the upgrade window.
CLICK_ENV = dict(TSSM_GUI_OPEN_AT="1480", TSSM_GUI_CLICK="1500:Upgrades", TSSM_GUI_CAPTURE_FRAMES="10")
MENU_BUTTON = NO_DAMAGE + "[upgrades]\nmenu_button = on\n"
RUNS["click_play"] = ("PT01", MENU_BUTTON, [], 1700, "1530,1620",
                      dict(dash_env(60, "1600:backspace/4", 1), **CLICK_ENV))
RUNS["click_off"] = ("PT01", NO_DAMAGE, [], 1700, "1530",
                     dict(dash_env(60, "", 1), **dict(CLICK_ENV, TSSM_GUI_CLICK="1500:Upgrades,1640:Resume")))
RUNS["click_paused"] = ("PT01", MENU_BUTTON, [], 1700, "1530",
                        dict(dash_env(60, "1470:escape/4", 1), **CLICK_ENV))

FOG_ENV = {"TSSM_TEST_PLACE": "1420:2.0:-0.1:-42.0:180", "TSSM_TEST_OPTSLOG": "100"}
RUNS["fog_2x"] = ("AM01", NO_DAMAGE + "[gameplay]\nfogger_size = 2\n", [], 2000, "1700,1900", FOG_ENV)
RUNS["fog_half_tiny"] = ("AM01", NO_DAMAGE + "[gameplay]\nfogger_size = 0.5\n",
                         [(280, "port:unlock_extras:on"), (300, "extra:tiny_foggers")], 2000, "1700,1900", FOG_ENV)
RUNS["fog_1x"] = ("AM01", NO_DAMAGE, [], 2000, "1700,1900", FOG_ENV)


def check_dash(name, text, log, rows, code):
    rows.add("exited by itself", code == 0, "exit %s" % code)
    fps = int(name.rsplit("_", 1)[1]) if name.rsplit("_", 1)[1].isdigit() else 60
    on = name.startswith("dash_on") or name == "dash_lb"
    # The run: from his first step after he is put down (the log's frames run a few behind the
    # keys'), for the 0.5 s w is held.
    placed = [r for r in log if abs(r["pos"][0] - PLACE[0]) < 0.05 and abs(r["pos"][2] - PLACE[2]) < 0.05]
    first = placed[-1]["frame"] if placed else 0
    span = [r for r in log if r["frame"] >= first]
    speed = top_speed(span, first, first + frames(30, fps))
    want = (9.0, 11.0) if on else (4.5, 5.5)
    rows.add("top running speed %.0f to %.0f units a second" % want, want[0] <= speed <= want[1],
             "%.2f units a second at %d fps" % (speed, fps))
    scaled = [r for r in span if r["scale"] == 2.0]
    rows.add("the dash scale is %s while the button is held" % ("2" if on else "never 2"),
             bool(scaled) == on, "%d frames at 2" % len(scaled))
    if name.startswith("dash_on") or name == "dash_unheld" or name.startswith("dash_off"):
        rows.add("never paused (a hold is no tap)", not any(r["paused"] for r in span),
                 "paused frames %d" % sum(r["paused"] for r in span))
    if name == "dash_lb":
        rows.add("the dash started on lb", "dash started (lb held)" in text)
        after = [r for r in log if r["frame"] >= frames(1520, fps)]
        rows.add("then a tab press opens the upgrade window (the game paused)",
                 any(r["paused"] for r in after) and "tapped" not in text)
    if name.startswith("dash_off"):
        rows.add("no player options line (all off)", "dash started" not in text and "tapped" not in text)


def check_tap(name, text, log, rows, code):
    rows.add("exited by itself", code == 0, "exit %s" % code)
    on = name == "tap_on"
    # Put down at 1450 (keys' frames; the log's run a few behind), in play until the tap.
    play = [r for r in log if r["frame"] >= 1440]
    before = [r for r in play if r["frame"] < 1455]
    paused = [r["frame"] for r in play if r["paused"]]
    rows.add("in play before the tap", bool(before) and not any(r["paused"] for r in before))
    rows.add("the upgrade window opened (the game paused) after the tap", bool(paused) and paused[0] >= 1455,
             "first paused frame %s" % (paused[0] if paused else None))
    if on:
        rows.add("the tap was passed to the game on release", "dash button tapped: passed to the game" in text)
    else:
        rows.add("Back reached the game at once, nothing of the dash", "dash started" not in text)


def check_upg(name, text, log, rows, code):
    rows.add("exited by itself", code == 0, "exit %s" % code)
    after = [r for r in log if r["frame"] >= 1450]
    raws = set(r["raw"] for r in after)
    rows.add("the save's power-ups stay 22222222", raws == {"22222222"}, " ".join(sorted(raws)))
    used = set(r["used"] for r in after)
    bowls = set(r["bowl"] for r in after) - {"00"}
    want_used = {"upg_bowl_off": {"22122222"}, "upg_bowl_on": {"22222222"},
                 "upg_all_off": {"11111111"}}.get(name)
    if want_used is not None:
        rows.add("the moves use %s" % "/".join(want_used), used == want_used, " ".join(sorted(used)))
    if name in ("upg_bowl_off", "upg_all_off"):
        rows.add("the plain bowl rolled (bowl 10), never the upgraded one", bowls == {"10"}, " ".join(bowls))
    if name == "upg_bowl_on":
        rows.add("the upgraded bowl rolled (bowl 01)", bowls == {"01"}, " ".join(bowls))
    if name == "upg_switch":
        # Turned off at the frame the macho bowl is first out (OPTSSET is filled in below).
        out = [r for r in after if r["bowl"] == "01"]
        rows.add("the upgraded bowl rolled", bool(out))
        if out:
            last = out[-1]["frame"]
            during = set(r["used"][2] for r in after if r["frame"] <= last and r["frame"] >= out[0]["frame"])
            later = set(r["used"][2] for r in after if r["frame"] > last + 2)
            rows.add("the bowl keeps 2 while it rolls, 1 once it is gone", during == {"2"} and later == {"1"},
                     "during %s, after %s" % (sorted(during), sorted(later)))


def check_button(name, text, log, rows, code):
    rows.add("exited by itself", code == 0, "exit %s" % code)
    play = [r for r in log if r["frame"] >= 1440]
    # The pause key (1470 by the keys' count) lands about 10 log frames earlier.
    before = [r for r in play if r["frame"] < (1468 if name == "button_play" else 1455)]
    rows.add("in play before the press%s" % ("" if name == "button_play" else " and the pause"),
             bool(before) and not any(r["paused"] for r in before))
    if name == "button_paused":
        rows.add("paused when the button is pressed", any(r["paused"] for r in play if r["frame"] == 1475))
    if name == "button_play":
        rows.add("the press was ready and handed the game Back",
                 "Upgrades button (ready)" in text and "Back pressed for the game's upgrade window" in text)
        paused = [r["frame"] for r in play if r["paused"]]
        rows.add("the game's upgrade window opened (paused) within 3 frames",
                 bool(paused) and 1470 <= paused[0] <= 1473, "first paused frame %s" % (paused[0] if paused else None))
    else:
        rows.add("at the pause screen nothing was pressed",
                 "not in play any more, nothing pressed" in text or "Upgrades button (not ready)" in text)
        rows.add("no Back handed to the game", "Back pressed for the game's upgrade window" not in text)


def check_click(name, text, log, rows, code):
    rows.add("exited by itself", code == 0, "exit %s" % code)
    shot = re.search(r"captured the window \(\d+x\d+\) with the overlay -> (\S+)", text)
    rows.add("a picture of the open overlay", shot is not None, shot.group(1) if shot else "")
    drawn = re.search(r"test click: present \d+: 'Upgrades' drawn at \S+ \((enabled|greyed out)\)", text)
    pressed = text.find("gui: Upgrades button pressed")
    play = [r for r in log if r["frame"] >= 1440]
    if name == "click_play":
        rows.add("the button drawn, enabled, and clicked (down, then up)",
                 drawn is not None and drawn.group(1) == "enabled" and "mouse button up" in text,
                 drawn.group(0) if drawn else "")
        rows.add("the click pressed it (ready): the overlay closed, the game got Back",
                 "Upgrades button pressed (ready)" in text and
                 0 <= pressed < text.find("overlay closed", pressed) <
                 text.find("Back pressed for the game's upgrade window", pressed))
        # The log lines after the press: the first paused frame, then the frame play went on.
        after = opts_log(text[pressed:]) if pressed >= 0 else []
        paused = [r["frame"] for r in after if r["paused"]]
        rows.add("the game's upgrade window opened (paused) within 3 frames of the press",
                 bool(after) and bool(paused) and paused[0] - after[0]["frame"] <= 3,
                 "first paused frame %s" % (paused[0] if paused else None))
        resumed = [r["frame"] for r in after if paused and r["frame"] > paused[0] and not r["paused"]]
        rows.add("B closed it: play went on (not paused) before frame 1610",
                 bool(resumed) and resumed[0] < 1610 and not any(r["paused"] for r in play if r["frame"] >= 1610),
                 "play again at %s" % (resumed[0] if resumed else None))
    elif name == "click_off":
        rows.add("no Upgrades button drawn, so no click",
                 drawn is None and "no 'Upgrades' button drawn" in text and pressed < 0)
        rows.add("the Resume click closed the overlay", "'Resume' drawn" in text and "overlay closed" in text)
        rows.add("never paused", bool(play) and not any(r["paused"] for r in play))
    else:
        rows.add("the button drawn greyed out over the pause screen, and clicked",
                 drawn is not None and drawn.group(1) == "greyed out" and "mouse button up" in text,
                 drawn.group(0) if drawn else "")
        rows.add("the click did nothing: no press, no Back for the game",
                 pressed < 0 and "Back pressed for the game's upgrade window" not in text)
        rows.add("still paused (the pause screen) after the click",
                 all(r["paused"] for r in play if r["frame"] >= 1500), "")


def check_fog(name, text, log, rows, code):
    rows.add("exited by itself", code == 0, "exit %s" % code)
    drawn = [float(x) for x in FOGGER.findall(text)]
    if name == "fog_1x":
        rows.add("no Fogger size line at 1x (the original's scale)", not drawn, str(drawn))
        rows.add("the word is 0", all(r["word"] == 0 for r in log), "")
    else:
        want = 2.0 if name == "fog_2x" else 0.275
        rows.add("a Fogger is drawn at %.3f" % want, any(abs(d - want) < 0.001 for d in drawn), str(drawn))
        pct = 200 if name == "fog_2x" else 50
        rows.add("the word carries %d%%" % pct, any((r["word"] >> 16) == pct for r in log),
                 " ".join(sorted(set("0x%08X" % r["word"] for r in log))))


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--exe", required=True)
    ap.add_argument("--assets", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--runs", default=",".join(RUNS))
    ap.add_argument("--timeout", type=int, default=240)
    args = ap.parse_args()

    all_rows = []
    for name in args.runs.split(","):
        scene, config, events, exit_after, capture, extra = RUNS[name]
        extra = dict(extra)
        if name == "upg_switch":
            # Turned off 5 frames into the macho bowl's roll, found from the twin run's log.
            twin = os.path.join(args.out, "upg_bowl_on", "tssm.log")
            out = [r for r in opts_log(open(twin, encoding="latin-1").read()) if r["bowl"] == "01"] \
                if os.path.exists(twin) else []
            at = out[0]["frame"] + 5 if out else 1505
            extra["TSSM_TEST_OPTSSET"] = "%d:upgrades.spongebowl_off:on" % at
        folder = os.path.join(args.out, name)
        if name.startswith("click"):
            extra["TSSM_GUI_CAPTURE"] = os.path.join(os.path.abspath(folder), "overlay.png")
        code, text, secs = gp.run_game(os.path.abspath(args.exe), args.assets, folder, scene, config, events,
                                       exit_after, capture, args.timeout, extra)
        log = opts_log(text)
        rows = gp.Rows(name)
        if name.startswith("dash"):
            check_dash(name, text, log, rows, code)
        elif name.startswith("tap"):
            check_tap(name, text, log, rows, code)
        elif name.startswith("upg"):
            check_upg(name, text, log, rows, code)
        elif name.startswith("button"):
            check_button(name, text, log, rows, code)
        elif name.startswith("click"):
            check_click(name, text, log, rows, code)
        else:
            check_fog(name, text, log, rows, code)
        print("%s: %.0f s" % (name, secs))
        for run, what, ok, detail in rows.rows:
            print("  %s  %s%s" % ("PASS" if ok else "FAIL", what, " (%s)" % detail if detail else ""))
        all_rows += rows.rows
    failed = [r for r in all_rows if not r[2]]
    print("%d rows, %d failed" % (len(all_rows), len(failed)))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
