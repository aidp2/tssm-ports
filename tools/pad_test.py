#!/usr/bin/env python3
"""The overlay's on-screen keyboard (the pad) in every text field (docs/GUI.md, "Typing").

    python tools/pad_test.py --exe build-pc/tssm.exe --assets DIR --out DIR [--runs LIST] [--lock DIR]

Owner's test 2026-12-06: "Phone and switch need to have an on screen keyboard for everything,
with a small button for opening the system keyboard." Each run boots tssm.exe into BB02 with a
config.ini, save folder and log of its own in --out, opens the overlay on one tab and drives it
through TSSM_GUI_PAD_TEST (gui/iGuiPad.cpp): taps are SDL's touch-mouse events at the field or
the pad's key, as a finger sends them; a virtual SDL controller presses the buttons. The runs
marked "phone" start with TSSM_GUI_TOUCH=1 and a phone's window (--phone, 1200x540 at 1.5 by
default): the layout Android and the Switch have, where every field opens the pad.

  coop_touch   phone, Co-op tab: a tap on Your name opens the name pad under it (Shift on for the
               first letter); "Pad Tester" typed by taps (Shift, Space); Done closes it. A tap on
               Host's address opens the address pad (only 0-9, a-f, . : [ ] lit): 127.0.0.1:2171
               typed (: from the symbols' page). A tap on Join code or password moves the pad
               there: "Sp0nge Bob!x" typed (Shift, symbols, Space) and matched without logging it;
               the host form's Password the same. UDP port: its number pad, Clear, 2290, Done:
               the port reads 2290. The system keyboard stays off throughout; each pad and its
               field are all in view. The Keyboard button beside Your name: the pad closes, the
               field is typed in with the system keyboard on.
  coop_pad     phone, Co-op tab, a controller: A on Your name opens the name pad with the cursor
               on 1; down, right four times and A type t; Y (Shift) and A type T; B deletes it;
               Start is done: the name reads Padt.
  codes_touch  phone, Codes tab, the code box (Add a code): a tap opens the pad; two lines of a
               code typed with Enter, a capital by Shift; Delete takes the last character; Done.
               The name field and the list's filter the same; the box's Keyboard button opens the
               system keyboard in it.
  codes_pad    phone, Codes tab, a controller: the code box's pad opened by a tap, then the
               d-pad and A type 1, 2 and Enter, B deletes, Start is done.
  numbers      phone, Enhancements tab, Spinners' seconds (spinner_dizzy on): a tap on + with the
               pad closed saves the seconds to config.ini; + with the field's pad open shows the new
               value in the pad's copy, and Done keeps it; 25 typed on the pad and the pad closed
               without Done: the seconds read 25 and are saved.
  coop_numbers phone, Co-op tab, host form: 2290 typed on the port's pad, then a tap on Password
               without Done: the port reads 2290. Pad typed on the name pad, then the Keyboard
               button: the system keyboard's text goes on at the end (PadXy). The pad's close path
               (as the overlay closing calls it) lets go of the system keyboard, and a tap on the
               field opens its pad again.
  desktop      a computer's layout (no TSSM_GUI_TOUCH): a tap on Host's address and on the code
               box puts the real keyboard in them (the system's text input on), no pad opens and
               no Keyboard button is drawn: nothing changes on Windows, Linux and macOS.
  taps_moved   phone, Co-op tab, Host's address: the space above the field grows by 204 pixels (the
               Co-op tab's checklist, 5 s after the tab opens, at 1.5) on the frame a typed key's
               release reaches the overlay, shrinks back on the next key's press, grows by 40 (the
               field then lies over the top row's old place) on a press and shrinks on a release:
               each of the four keys types (127.), the pad and its field are in view afterwards.
  size_switch, size_docked, size_phone, size_short
               phone layout, Codes tab, at the sizes the devices' overlay has: the Switch in the
               hand (1280x720 at scale 1) and docked (1920x1080 at 1), a 3120x1440 phone at its
               automatic 2.375 (as 1560x720 at 1.1875: the same layout in units), and a window
               shorter than any device's (1200x500 at 1.5). The code box, the name and the filter
               each open their pad: the pad and its field all in view, the keys never shorter than
               the shortest (a line and a half of text), and the box showing 3 lines (1 in the
               short window, where 3 would not fit over a pad of the shortest keys).

Every view (the pad and its field all in view) also reads the keys' height against the shortest
allowed. Every key the `type` steps tap is checked to have typed its character: a tap that types
nothing or another key is logged, with the frames on which what is above the pad moved meanwhile.
The `type` steps aim at the keys as they have been on screen, not at a frame in which what is above
the pad moved (a finger cannot aim at one frame).

Run it under the GPU lock when other jobs use the GPU (--lock: a folder made while a run holds
it). Exits 0 when every row passed. Only the Python standard library is used.
"""

import argparse
import os
import re
import subprocess
import sys
import time

PHONE = "1200x540:1.5"
PASSWORD = "Sp0nge Bob!x"
HOST_PASSWORD = "Host Pass 7"
CODE_TEXT = "04123456 0000000A|04000010 00000001"
CODES_ON = "[codes]\nenabled = on\n"  # the Codes tab shows My codes only with codes on


def take_lock(lock):
    if not lock:
        return 0.0
    t0 = time.time()
    while True:
        try:
            os.mkdir(lock)
            with open(os.path.join(lock, "owner.txt"), "w") as f:
                f.write("pad_test.py pid %d %s\n" % (os.getpid(), time.ctime()))
            return time.time() - t0
        except FileExistsError:
            time.sleep(0.02)


def drop_lock(lock):
    if not lock:
        return
    try:
        os.remove(os.path.join(lock, "owner.txt"))
    except OSError:
        pass
    os.rmdir(lock)


def steps(*items):
    """'present:action' items, joined for TSSM_GUI_PAD_TEST."""
    return ";".join(items)


# The Codes tab's three fields, each with its pad open and looked at.
SIZE_RUN = dict(tab="codes", exit=420, click="110:Add a code", config=CODES_ON,
                pad=steps("150:tap=##code", "175:view", "176:shot=size_code", "190:tap=key:Done",
                          "210:tap=##name", "235:view", "250:tap=key:Done",
                          "270:tap=##filter", "295:view", "296:shot=size_filter", "310:tap=key:Done",
                          "330:check=##code"))


RUNS = {
    "coop_touch": dict(phone=True, tab="coop", exit=1500,
                       coop="60:name=,hostform,byaddress",
                       pad=steps("150:tap=Your name", "175:type=Pad Tester", "330:check=Your name", "331:view",
                                 "332:shot=coop_name", "340:tap=key:Done", "360:check=Your name",
                                 "370:tap=Host's address", "395:view", "396:type=127.0.0.1:2171",
                                 "600:check=Host's address", "601:shot=coop_address",
                                 "610:tap=Join code or password", "635:view",
                                 "636:type=" + PASSWORD, "830:match=Join code or password|" + PASSWORD,
                                 "831:check=Join code or password", "832:shot=coop_password",
                                 "840:tap=key:Done",
                                 "860:tap=Password", "885:view", "886:type=" + HOST_PASSWORD,
                                 "1060:match=Password|" + HOST_PASSWORD, "1070:tap=key:Done",
                                 "1090:tap=##UDP port", "1115:view", "1116:tap=key:Clear", "1130:type=2290",
                                 "1180:tap=key:Done", "1200:check=##UDP port",
                                 "1210:tap=kbd:Your name", "1240:check=Your name", "1241:shot=coop_keyboard")),
    "coop_pad": dict(phone=True, tab="coop", exit=700,
                     coop="60:name=Pad",
                     pad=steps("150:vpad=down.a.down.right*4.a.y.a.b.start", "400:check=Your name",
                               "401:typed")),
    "codes_touch": dict(phone=True, tab="codes", exit=1300, click="110:Add a code", config=CODES_ON,
                        pad=steps("150:tap=##code", "175:view", "176:shot=codes_box", "177:type=" + CODE_TEXT,
                                  "700:check=##code", "701:view", "702:shot=codes_typed",
                                  "710:tap=key:Delete", "730:check=##code", "740:tap=key:Done",
                                  "760:check=##code", "770:tap=##name", "795:type=Two lines",
                                  "900:check=##name", "910:tap=key:Done",
                                  "930:tap=##filter", "955:type=health", "1040:check=##filter", "1050:tap=key:Done",
                                  "1070:tap=kbd:##code", "1100:check=##code", "1101:shot=codes_keyboard")),
    "codes_pad": dict(phone=True, tab="codes", exit=800, click="110:Add a code", config=CODES_ON,
                      pad=steps("150:tap=##code", "180:vpad=down.a.right.a.down*4.right*5.a.b.start",
                                "500:check=##code", "501:typed")),
    "numbers": dict(phone=True, tab="enhancements", exit=520, config="[gameplay]\nspinner_dizzy = on\n",
                    pad=steps("150:tap=step+:##spinnerdizzysecs", "190:saved=spinner_dizzy_seconds",
                              "200:check=##spinnerdizzysecs",
                              "210:tap=##spinnerdizzysecs", "235:tap=step+:##spinnerdizzysecs",
                              "260:check=##spinnerdizzysecs", "270:tap=key:Done", "290:check=##spinnerdizzysecs",
                              "300:tap=##spinnerdizzysecs", "325:tap=key:Clear", "340:type=25", "380:close",
                              "400:check=##spinnerdizzysecs", "410:saved=spinner_dizzy_seconds")),
    "coop_numbers": dict(phone=True, tab="coop", exit=560, coop="60:name=,hostform",
                         pad=steps("150:tap=##UDP port", "175:tap=key:Clear", "190:type=2290",
                                   "240:tap=Password", "265:check=##UDP port", "270:tap=key:Done",
                                   "280:tap=Your name", "305:type=Pad", "340:tap=key:Done",
                                   "360:tap=kbd:Your name", "390:text=Xy", "410:check=Your name",
                                   "420:close", "440:check=Your name",
                                   "450:tap=Your name", "475:check=Your name")),
    "taps_moved": dict(phone=True, tab="coop", exit=480, coop="60:name=,hostform,byaddress",
                       pad=steps("150:tap=Host's address", "175:view",
                                 "180:shift=204", "181:type=1", "230:shiftdown=0", "231:type=2",
                                 "280:shiftdown=40", "281:type=7", "330:shift=0", "331:type=.",
                                 "380:check=Host's address", "381:view", "382:shot=taps_moved")),
    # The Codes tab at the sizes the devices' overlay has (size: WxH:scale).
    "size_switch": dict(phone=True, size="1280x720:1", lines=3, **SIZE_RUN),
    "size_docked": dict(phone=True, size="1920x1080:1", lines=3, **SIZE_RUN),
    "size_phone": dict(phone=True, size="1560x720:1.1875", lines=3, **SIZE_RUN),
    "size_short": dict(phone=True, size="1200x500:1.5", lines=1, **SIZE_RUN),
    "desktop": dict(phone=False, tab="coop", exit=500, coop="60:name=Desk,byaddress",
                    pad=steps("150:tap=Host's address", "180:check=Host's address", "190:tap=kbd:Host's address",
                              "330:check=Host's address", "331:view")),
}


def run(exe, assets, out, name, spec, lock, timeout):
    folder = os.path.join(out, name)
    for sub in ("save", "mods-none", "frames"):
        os.makedirs(os.path.join(folder, sub), exist_ok=True)
    if spec["phone"]:
        size, scale = spec.get("size", PHONE).split(":")
        w, h = size.split("x")
        video = ("[video]\nmode = windowed\naspect = custom\nwidth = %s\nheight = %s\nbackend = d3d9\n"
                 "[gui]\nscale = %s\n" % (w, h, scale))
    else:
        video = "[video]\nmode = windowed\naspect = 4:3\nwidth = 640\nheight = 480\nbackend = d3d9\n"
    with open(os.path.join(folder, "config.ini"), "w", newline="\r\n") as f:
        f.write(video + "[game]\nintro_movies = off\nboot = BB02\n" + spec.get("config", ""))
    log = os.path.join(folder, "tssm.log")
    if os.path.exists(log):
        os.remove(log)
    env = dict(os.environ)
    for k in [k for k in env if k.upper().startswith("TSSM_")]:
        del env[k]
    env.update({
        "TSSM_ASSETS": assets,
        "TSSM_CONFIG": os.path.join(folder, "config.ini"),
        "TSSM_SAVE_DIR": os.path.join(folder, "save"),
        "TSSM_MODS_DIR": os.path.join(folder, "mods-none"),
        "TSSM_LOG": log,
        "TSSM_CAPTURE_DIR": os.path.join(folder, "frames"),
        "TSSM_EXIT_AFTER": str(spec["exit"]),
        "TSSM_AUDIO": "0",
        "SDL_AUDIO_DRIVER": "dummy",
        "TSSM_GUI_OPEN_AT": "100",
        "TSSM_GUI_TAB": spec["tab"],
        "TSSM_GUI_PAD_TEST": spec["pad"],
        # The Co-op tab's search stays on 127.0.0.1 (no socket the network sees).
        "TSSM_COOP_LAN_PORT": "2391",
        "TSSM_COOP_BIND": "loopback",
    })
    if spec["phone"]:
        env["TSSM_GUI_TOUCH"] = "1"
    if spec.get("coop"):
        env["TSSM_TEST_COOP_TAB"] = spec["coop"]
    if spec.get("click"):
        env["TSSM_GUI_CLICK"] = spec["click"]
    waited = take_lock(lock)
    try:
        t0 = time.time()
        with open(os.path.join(folder, "stdout.txt"), "wb") as o:
            p = subprocess.Popen([exe], cwd=folder, env=env, stdout=o, stderr=subprocess.STDOUT)
            try:
                code = p.wait(timeout=timeout)
            except subprocess.TimeoutExpired:
                p.kill()
                p.wait()
                code = "timeout"
    finally:
        drop_lock(lock)
    # The log (stdout has the same lines).
    text = open(log, "rb").read().decode("utf-8", "replace") if os.path.exists(log) else ""
    return code, text, time.time() - t0, waited


CHECK = re.compile(r"pad test: present \d+: check '(.*?)': (\d+) characters(?:: \"([^\"]*)\")?; the pad is ([^;]+); "
                   r"the field (is being typed in|is not being typed in); the system keyboard is (on|off)"
                   r"(?: \(the overlay (asks for it|does not ask for it); the window (has|does not have) the keyboard "
                   r"focus\))?")


def checks(text):
    """The check lines in order: (label, length, text or None, pad, typed in, SDL's text input on, the overlay
    asks for text input, the window has the keyboard focus)."""
    return [(m.group(1), int(m.group(2)), m.group(3), m.group(4), m.group(5) == "is being typed in",
             m.group(6) == "on", m.group(7) == "asks for it", m.group(8) == "has") for m in CHECK.finditer(text)]


def keyboard_on(x):
    """The system keyboard is on: SDL's text input is on. ImGui's SDL backend starts it only in the window with
    the keyboard focus, and a test window may open behind another one: there the overlay asking for it is what
    can be seen (a phone's or a Switch's game always has the focus)."""
    return x[5] or (x[6] and not x[7])


def keyboard_off(x):
    """The system keyboard is off: SDL's text input off and the overlay not asking for it."""
    return not x[5] and not x[6]


def views(text):
    return re.findall(r"view: the pad for '(.*?)' and its field (are all in view, the pad under the field|"
                      r"are NOT all in view)", text)


KEYS = re.compile(r"view: the pad for '(.*?)' and its field .*?; keys (\d+) tall, the shortest (\d+)"
                  r"(?:; the box shows (\d+) lines)?")


def keys(text):
    """Each view's keys: (label, height, the shortest allowed, the box's lines or None)."""
    return [(m.group(1), int(m.group(2)), int(m.group(3)), int(m.group(4)) if m.group(4) else None)
            for m in KEYS.finditer(text)]


def keys_row(row, v, k):
    row("every view read the keys' height: never shorter than the shortest (a line and a half of text)",
        len(k) == len(v) and len(k) > 0 and all(x[1] >= x[2] for x in k), str(k))


def judge(name, code, text, folder):
    rows = []

    def row(what, ok, detail=""):
        rows.append((ok, what, detail))

    row("the game ran to its exit frame", code == 0 and "TSSM_EXIT_AFTER reached" in text,
        "exit %s" % code)
    if name != "desktop":
        row("every tap found its target", "; no tap" not in text and "typing stopped" not in text)
    c = checks(text)
    v = views(text)
    k = keys(text)
    if "type=" in RUNS[name]["pad"]:
        lost = re.findall(r"a tap on '(key:.*?)' typed (nothing|another key|'.')", text)
        row("every key the typing tapped typed its character", not lost, str(lost))
    if name == "coop_touch":
        opened = re.search(r"pad: open for 'Your name' \(a tap on Your name\)", text)
        row("a tap on Your name opened the name pad (the coop tab logs it as the name pad)",
            opened is not None and "coop tab: the name pad opened (a tap on Your name)" in text)
        row("Pad Tester typed on the name pad (Shift by itself first, then by its key); Done closed it",
            len(c) >= 2 and c[0][:3] == ("Your name", 10, "Pad Tester") and c[0][3] == "open for it" and
            c[1][3] == "closed" and "pad: closed for 'Your name' (Done)" in text,
            str(c[:2]))
        row("127.0.0.1:2171 typed on the address pad (the colon from the symbols' page)",
            len(c) >= 3 and c[2][:3] == ("Host's address", 14, "127.0.0.1:2171"), str(c[2:3]))
        row("a tap on another field moved the pad there",
            "pad: closed for 'Host's address' (another field's pad opened)" in text)
        row("the join password typed on the pad (Shift, Space, symbols): the field reads it",
            "match 'Join code or password': the field reads the text" in text and len(c) >= 4 and
            c[3][0] == "Join code or password" and c[3][1] == len(PASSWORD) and c[3][2] is None, str(c[3:4]))
        row("the host form's Password typed on the pad: the field reads it",
            "match 'Password': the field reads the text" in text)
        row("UDP port: Clear, 2290 and Done on its number pad: the port reads 2290",
            len(c) >= 5 and c[4][:3] == ("##UDP port", 4, "2290"), str(c[4:5]))
        row("the system keyboard stayed off while the pads typed",
            len(c) >= 5 and all(keyboard_off(x) for x in c[:5]) and not any(x[4] for x in c[:5]))
        row("each pad and its field were all in view, the pad under the field (5 fields)",
            len(v) == 5 and all(x[1].startswith("are all") for x in v), str(v))
        keys_row(row, v, k)
        row("the Keyboard button beside Your name: the pad closed, the field typed in, the system keyboard on",
            len(c) >= 6 and c[5][0] == "Your name" and c[5][3] == "closed" and c[5][4] and keyboard_on(c[5]) and
            "pad: the system keyboard for 'Your name' (its Keyboard button)" in text, str(c[5:6]))
        row("no password reached the log", PASSWORD not in text and HOST_PASSWORD not in text)
    elif name == "coop_pad":
        row("a controller's A on Your name opened the name pad",
            "pad: open for 'Your name' (a controller's A on Your name)" in text)
        typed = re.search(r"keys typed on the pad: (\S+)", text)
        row("down, right four times and A typed t from the cursor's start on 1; Y and A typed T",
            typed is not None and typed.group(1) == "tT", typed.group(1) if typed else "-")
        row("B deleted the T and Start was done: the name reads Padt, the pad closed",
            len(c) >= 1 and c[0][:3] == ("Your name", 4, "Padt") and c[0][3] == "closed" and
            "pad: closed for 'Your name' (Done)" in text, str(c[:1]))
    elif name == "codes_touch":
        want = CODE_TEXT
        row("a tap on the code box opened its pad", "pad: open for '##code' (a tap on ##code)" in text)
        row("two lines typed with Enter and Shift: the box reads them",
            len(c) >= 1 and c[0][:3] == ("##code", len(want), want), str(c[:1]))
        row("Delete took the last character", len(c) >= 2 and c[1][2] == want[:-1], str(c[1:2]))
        row("Done closed the pad, the text kept", len(c) >= 3 and c[2][3] == "closed" and c[2][2] == want[:-1],
            str(c[2:3]))
        row("the name field and the filter typed on the pad",
            len(c) >= 5 and c[3][:3] == ("##name", 9, "Two lines") and c[4][:3] == ("##filter", 6, "health"),
            str(c[3:5]))
        row("the system keyboard stayed off while the pads typed", len(c) >= 5 and all(keyboard_off(x) for x in c[:5]))
        row("the box and its pad were all in view (twice)", len(v) == 2 and all(x[1].startswith("are all") for x in v),
            str(v))
        keys_row(row, v, k)
        row("the box showed fewer than 3 lines only because 3 do not fit over a pad of the shortest keys "
            "(2 at 1200x540, scale 1.5)", len(k) == 2 and all(x[3] == 2 for x in k), str(k))
        row("the box's Keyboard button: the pad closed, the box typed in with the system keyboard",
            len(c) >= 6 and c[5][0] == "##code" and c[5][3] == "closed" and c[5][4] and keyboard_on(c[5]), str(c[5:6]))
    elif name == "codes_pad":
        typed = re.search(r"keys typed on the pad: (\S+)", text)
        row("the d-pad and A typed 1, 2 and Enter, then B deleted the Enter",
            typed is not None and typed.group(1) == "12|", typed.group(1) if typed else "-")
        row("Start was done: the box reads 12, the pad closed",
            len(c) >= 1 and c[0][:3] == ("##code", 2, "12") and c[0][3] == "closed", str(c[:1]))
    elif name == "numbers":
        saved = re.findall(r"saved 'spinner_dizzy_seconds': (?:the file reads \"[^\"]*?= *([0-9.]+)\"|not in the file)",
                           text)
        row("a tap on + (the pad closed) saved the seconds to config.ini: 11",
            len(saved) >= 1 and saved[0] != "" and float(saved[0]) == 11.0, str(saved[:1]))
        row("the field reads 11.0 after the +", len(c) >= 1 and c[0][:3] == ("##spinnerdizzysecs", 4, "11.0"),
            str(c[:1]))
        row("+ with the field's pad open: the field (the pad's copy) reads 12.0 at once",
            len(c) >= 2 and c[1][2] == "12.0" and c[1][3] == "open for it", str(c[1:2]))
        row("Done after the +: the value stays 12.0", len(c) >= 3 and c[2][2] == "12.0" and c[2][3] == "closed",
            str(c[2:3]))
        row("25 typed on the pad and the pad closed without Done: the value reads 25.0 and is saved",
            len(c) >= 4 and c[3][2] == "25.0" and c[3][3] == "closed" and len(saved) >= 2 and saved[1] != "" and
            float(saved[1]) == 25.0, "%s %s" % (c[3:4], saved[1:2]))
    elif name == "coop_numbers":
        row("2290 typed on the port's pad, then a tap on Password (no Done): the port reads 2290",
            len(c) >= 1 and c[0][:3] == ("##UDP port", 4, "2290") and c[0][3] == "open for another field",
            str(c[:1]))
        row("the Keyboard button after the pad typed Pad: the system keyboard's Xy goes on at the end (PadXy)",
            len(c) >= 2 and c[1][:3] == ("Your name", 5, "PadXy") and c[1][4] and keyboard_on(c[1]), str(c[1:2]))
        row("the pad closed by the overlay's close path: the field let go of the system keyboard",
            len(c) >= 3 and c[2][0] == "Your name" and not c[2][4] and keyboard_off(c[2]) and
            "pad: the system keyboard's field let go (the test closed it)" in text, str(c[2:3]))
        row("a tap on the field afterwards opens its pad again, not the system keyboard",
            len(c) >= 4 and c[3][3] == "open for it" and not c[3][4] and keyboard_off(c[3]) and
            text.count("pad: open for 'Your name' (a tap on Your name)") == 2, str(c[3:4]))
    elif name == "taps_moved":
        grew = re.findall(r"the space above the field is now (\d+) pixels \(on the (press|release)'s frame\)", text)
        row("the space above the field changed on the four taps' frames: 204 on a release, 0 on a press, "
            "40 on a press, 0 on a release",
            grew == [("204", "release"), ("0", "press"), ("40", "press"), ("0", "release")], str(grew))
        moved = re.findall(r"a tap on '(key:.)' typed its key while what is above the pad moved on 1 of", text)
        row("each of the four keys typed although the field and what is above it moved on its frame",
            moved == ["key:1", "key:2", "key:7", "key:."], str(moved))
        row("the address reads 127.", len(c) == 1 and c[0][:3] == ("Host's address", 4, "127."), str(c))
        row("the pad and its field in view before and after", len(v) == 2 and all(x[1].startswith("are all") for x in v),
            str(v))
    elif name.startswith("size_"):
        want = RUNS[name]["lines"]
        row("the code box, the name and the filter: each pad and its field all in view, the pad under it",
            len(v) == 3 and [x[0] for x in v] == ["##code", "##name", "##filter"] and
            all(x[1].startswith("are all") for x in v), str(v))
        keys_row(row, v, k)
        row("the code box showed %d line%s with its pad open" % (want, "" if want == 1 else "s"),
            len(k) == 3 and k[0][3] == want, str(k[:1]))
        row("the pads closed by Done, the box empty", len(c) == 1 and c[0][:2] == ("##code", 0) and
            c[0][3] == "closed", str(c))
    elif name == "desktop":
        row("a tap on Host's address put the real keyboard in it: no pad, no Keyboard button",
            len(c) >= 1 and c[0][0] == "Host's address" and c[0][3] == "closed" and c[0][4] and keyboard_on(c[0]) and
            "pad: open for" not in text and "no 'kbd:Host's address' shown; no tap" in text, str(c[:1]))
        row("no pad was drawn", "view: no pad shown" in text)
    return rows


def main():
    global PHONE
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--exe", required=True)
    ap.add_argument("--assets", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--runs", default=",".join(RUNS))
    ap.add_argument("--lock", default=None)
    ap.add_argument("--hold", action="store_true", help="hold --lock across all the runs (one locked set)")
    ap.add_argument("--phone", default=PHONE)
    ap.add_argument("--timeout", type=int, default=240)
    a = ap.parse_args()
    PHONE = a.phone
    total = passed = 0
    held = take_lock(a.lock) if a.hold else 0.0
    if a.hold:
        print("(the lock held for the whole set after %.0f s)" % held)
    try:
        results = []
        for name in a.runs.split(","):
            spec = RUNS[name]
            results.append((name, run(a.exe, a.assets, a.out, name, spec, None if a.hold else a.lock, a.timeout)))
    finally:
        if a.hold:
            drop_lock(a.lock)
    for name, (code, text, secs, waited) in results:
        rows = judge(name, code, text, os.path.join(a.out, name))
        print("== %s (%.0f s, lock wait %.0f s)" % (name, secs, waited))
        for ok, what, detail in rows:
            total += 1
            passed += ok
            print("  %s  %s%s" % ("PASS" if ok else "FAIL", what, ("  [%s]" % detail) if detail and not ok else ""))
    print("%d of %d rows passed" % (passed, total))
    sys.exit(0 if passed == total else 1)


if __name__ == "__main__":
    main()
