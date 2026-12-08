#!/usr/bin/env python3
"""Which talks a co-op guest sees with the host (docs/MULTIPLAYER.md 29).

Reads the levels of your own game files (Xbox or GameCube) and prints, for every
level, each talk box, how the level starts it, each text it can show, and
whether that talk "does something" (the host's goes to the guest, whatever the
distance), is a task's talk that only repeats the task (shared too since
protocol 21: docs/MULTIPLAYER.md 34) or only chats (it stays the game's own
that starts it). The rule is the one the game decides with at a talk's start
(iCoopFlow.cpp, TalkDoesSomething and TalkSharing); this is a copy of it for
reading, kept in step by hand.

    coop_talks.py <assets folder> [LEVEL ...] [--all]

Without --all only the talks that do something and the level-start ones are
listed. Python 3 standard library only; reads nothing but the packages.
"""

import argparse
import glob
import os
import re
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import modkit  # noqa: E402

SRC = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "src", "SB")


def enum_names(path, start):
    names, on = [], False
    for line in open(path, encoding="latin-1"):
        if start in line:
            on = True
            continue
        if on:
            if line.strip().startswith("}"):
                break
            m = re.match(r"\s*(e\w+)\s*,?", line)
            if m:
                names.append(m.group(1))
    return names


EV = enum_names(os.path.join(SRC, "Core", "x", "xEvent.h"), "enum en_xEventTags")
BT = enum_names(os.path.join(SRC, "Game", "zBase.h"), "enum")


def E(n):
    return EV.index("eEvent" + n)


def T(n):
    return BT.index("eBaseType" + n)


def strhash(t):
    i = 0
    for ch in t.encode("latin-1"):
        c = ch - (ch & (ch >> 1) & 0x20)
        i = (i * 131 + c) & 0xFFFFFFFF
    return i


DYN = {}
for m in re.finditer(r'\{ "([^"]+)", (eBaseType\w+),', open(os.path.join(SRC, "Game", "zScene.cpp")).read()):
    if m.group(2) in BT:
        DYN[strhash(m.group(1))] = BT.index(m.group(2))
for f in glob.glob(os.path.join(SRC, "Game", "*.cpp")):
    for n in re.findall(r'"(Enemy:[^"]+)"', open(f, encoding="latin-1").read()):
        DYN[strhash(n)] = T("NPC")

SIGNALS = [E("TalkBox_OnSignal%d" % i) for i in range(20)]
STAGES = ["begin", "description", "reminder", "success", "failure", "end"]
MOVES_ON = {"description", "success", "failure"}

# --- the rule (iCoopFlow.cpp's TalkLooks, TalkFrames, TalkDoesSomething) ----------------------


def talk_looks(bt, ev):
    """What a guest's copy of the host's talk sends (its look and sound)."""
    if bt in (T("Camera"), T("SFX"), T("SoundGroup"), T("SoundFX"), T("TextBox"), T("HUD_model"),
              T("HUD_font_meter"), T("HUD_unit_meter"), T("HUD_text"), T("HUD_image"), T("UIText"), T("UIImage")):
        return True
    if bt == T("NPC"):
        return ev in (E("MindyStart"), E("MindyEnd"), E("StartConversation"), E("EndConversation"), E("Visible"),
                      E("Invisible"), E("FastVisible"), E("FastInvisible"))
    if bt == T("Env"):
        return ev in (E("JSPVisibilityIncrement"), E("JSPVisibilityDecrement"))
    if bt == T("Dispatcher"):
        return ev in (E("MusicNewSong"), E("MusicTempSong"), E("MusicTempSongStop"))
    return False


def talk_frames(bt, ev, portal_scene, here):
    """Also only a talk's framing, for the rule (not sent by a guest's copy)."""
    if talk_looks(bt, ev):
        return True
    if bt == T("Player"):
        return ev in (E("ControlOn"), E("ControlOff"))
    if bt == T("Portal"):
        return ev == E("TeleportPlayer") and portal_scene == here
    if bt in (T("ScreenFade"), T("TalkBox"), T("ParticleEmitter"), T("ParticleSystem"), T("VFX"), T("FFX")):
        return True
    if bt == T("TaskBox"):
        return ev in (E("StartConversation"), E("EndConversation"))
    if bt == T("Dispatcher"):
        return ev in (E("Dispatcher_SetPauseState_Pause"), E("Dispatcher_SetPauseState_Options"),
                      E("Dispatcher_SetPauseState_Count"), E("Dispatcher_ShowHud"), E("Dispatcher_HideHud"),
                      E("Dispatcher_FadeOut"), E("CameraFXShake"), E("DispatcherScreenAdjustON"),
                      E("DispatcherScreenAdjustOFF"))
    return ev in (E("Visible"), E("Invisible"), E("FastVisible"), E("FastInvisible"))


def fired(text):
    """The talk box's own events a text can send."""
    evs = {E("TalkBox_OnStart"), E("TalkBox_OnStop")}
    if text is None or "yesno" in text:
        evs |= {E("TalkBox_OnYes"), E("TalkBox_OnNo")}
    if text is None:
        return evs | set(SIGNALS)
    for m in re.finditer(r"\{signal(?::([^};]*))?", text):
        nums = re.findall(r"\d+", m.group(1) or "")
        if not nums:
            evs |= set(SIGNALS)
        for n in nums:
            if int(n) < 20:
                evs.add(SIGNALS[int(n)])
    return evs


def does_something(level, talk, text, stage):
    """None (only chats) or why the talk does something."""
    if stage in MOVES_ON:
        return "its task's %s stage moves the task on" % stage
    objs = level.objs
    first = fired(text)
    # (thing, the event it got, every link: switched on or off rather than run)
    nodes = [(talk, None, False)]
    seen = {talk["id"]}
    depth = {talk["id"]: 0}
    # A script, timer, trigger, counter, condition or group a talk runs,
    # counts, switches, resets or stops does what its own links and events
    # do; a dispatcher switched on or off likewise (any other event to a
    # dispatcher is an action of its own: a movie, a level reset).
    walked = (T("Trigger"), T("Timer"), T("Script"), T("Counter"), T("Cond"), T("Group"))
    switchable = (T("Dispatcher"),)
    i = 0
    while i < len(nodes):
        b, ev_in, every = nodes[i]
        i += 1
        bt = b["bt"]
        sends = []
        if b is talk:
            sends = [(l["dst"], l["dev"]) for l in b["links"] if l["src"] in first]
        else:
            if bt == T("Script"):
                sends = [(e[1], e[2]) for e in b.get("script", [])]
            if bt == T("Group"):
                sends += [(m, ev_in) for m in b.get("items", [])]
            if every:
                sends += [(l["dst"], l["dev"]) for l in b["links"]]
            elif bt == T("Timer"):
                sends += [(l["dst"], l["dev"]) for l in b["links"] if l["src"] == E("Expired")]
            elif bt == T("Cond"):
                sends += [(l["dst"], l["dev"]) for l in b["links"] if l["src"] in (E("True"), E("False"))]
        for dst, ev in sends:
            to = objs.get(dst)
            if to is None or to is talk:
                continue
            tb = to["bt"]
            if talk_frames(tb, ev, to.get("portal_scene"), level.scene):
                continue
            runs = ((tb in (T("Script"), T("Timer")) and ev == E("Run")) or (tb == T("Cond") and ev == E("Evaluate"))
                    or tb == T("Group"))
            switched = not runs and (tb in walked or (tb in switchable and ev in (E("Enable"), E("Disable"))))
            if runs or switched:
                if dst not in seen and depth[b["id"]] < 4 and len(nodes) < 32:
                    seen.add(dst)
                    depth[dst] = depth[b["id"]] + 1
                    nodes.append((to, ev, switched))
                continue
            return "%s to %s %s" % (EV[ev][6:], BT[tb][9:], to["name"] or "%08x" % dst)
    return None


def shared(level, talk, text, stage):
    """None (stays the starter's own) or why the other player sees it too.
    Protocol 21 (docs/MULTIPLAYER.md 34, the owner's answer of 2026-12-08,
    "Share reminder talks"): a task's talk at its reminder or end stage, which
    only repeats the task, is shared too (iCoopFlow.cpp, TalkSharing); the
    host leads the guest's. The begin stage is not (in the game's data only
    Mindy's line for the wrong character, which speaks to its starter)."""
    why = does_something(level, talk, text, stage)
    if why is None and stage in ("reminder", "end"):
        why = "its task's %s stage, a task's talk that only repeats it" % stage
    return why


# --- the level's data -----------------------------------------------------------------------


class Level:
    def __init__(self, folder, name):
        self.name = name
        self.scene = struct.unpack(">I", name[:4].encode("latin-1"))[0]
        self.objs, self.texts = {}, {}
        world = os.path.join(folder, name[:2])
        files = {os.path.basename(p).lower(): p for p in glob.glob(os.path.join(world, "*"))}
        for f in (name + ".hip", name + ".hop", name + "_us.hip"):
            p = files.get(f.lower())
            if p:
                self.read(p)

    def read(self, path):
        b, assets, _ = modkit.read_package(path)
        gc = modkit.is_gamecube(b)
        en = ">" if gc else "<"
        for a in assets:
            d = modkit.asset_bytes(b, a)
            if a.type == "TEXT":
                self.texts[a.id] = (a.name, modkit.text_of(d, gc))
                continue
            if len(d) < 8:
                continue
            aid, bt, lc = struct.unpack_from(en + "IBB", d, 0)
            if aid != a.id:
                continue
            o = {"id": a.id, "name": a.name, "type": a.type, "bt": bt, "data": d, "en": en, "links": []}
            if a.type == "DYNA":
                o["bt"] = DYN.get(struct.unpack_from(en + "I", d, 8)[0], 0)
            if lc and len(d) >= 8 + 32 * lc:
                lo = len(d) - 32 * lc
                for k in range(lc):
                    s, de, dst = struct.unpack_from(en + "HHI", d, lo + 32 * k)
                    param = struct.unpack_from(en + "I", d, lo + 32 * k + 8)[0]
                    o["links"].append({"src": s, "dev": de, "dst": dst, "param": param})
            if a.type == "SCRP":
                cnt = struct.unpack_from(en + "I", d, 12)[0]
                o["script"] = []
                for k in range(min(cnt, 256)):
                    off = 20 + 32 * k
                    if off + 32 > len(d):
                        break
                    t, w, pe = struct.unpack_from(en + "fII", d, off)
                    o["script"].append((t, w, pe, struct.unpack_from(en + "I", d, off + 12)[0]))
            if a.type == "GRUP":
                n = struct.unpack_from(en + "H", d, 8)[0]
                if 12 + 4 * n <= len(d):
                    o["items"] = list(struct.unpack_from(en + "%dI" % n, d, 12))
            if a.type == "PORT":
                # xPortalAsset: base 8, camera, marker, angle, scene
                o["portal_scene"] = struct.unpack_from(en + "I", d, 20)[0]
            self.objs[a.id] = o

    def text(self, tid):
        return self.texts.get(tid, (None, None))


def task_info(o):
    d, en = o["data"], o["en"]
    talk = struct.unpack_from(en + "I", d, 20)[0]
    nxt = struct.unpack_from(en + "I", d, 24)[0]
    stages = struct.unpack_from(en + "6I", d, 28)
    return talk, nxt, stages


def starts_of(level, talk):
    """(how, stage, text id or None) for each way the level starts the talk."""
    objs = level.objs
    out = []
    for o in objs.values():
        for l in o["links"]:
            if l["dst"] == talk["id"] and l["dev"] == E("StartConversation"):
                out.append(("%s %s on %s" % (BT[o["bt"]][9:], o["name"], EV[l["src"]][6:]), None,
                            l["param"] if l["param"] in level.texts else 0))
        for e in o.get("script", []):
            if e[1] == talk["id"] and e[2] == E("StartConversation"):
                out.append(("script %s at %.1f s" % (o["name"], e[0]), None, e[3] if e[3] in level.texts else 0))
    for k in objs.values():
        if k["bt"] != T("TaskBox"):
            continue
        tb, _, stages = task_info(k)
        if tb != talk["id"]:
            continue
        who = []
        for o in objs.values():
            for l in o["links"]:
                if l["dst"] == k["id"] and l["dev"] == E("StartConversation"):
                    who.append("%s %s" % (BT[o["bt"]][9:], o["name"]))
            for e in o.get("script", []):
                if e[1] == k["id"] and e[2] == E("StartConversation"):
                    who.append("script %s" % o["name"])
            if o["bt"] == T("NPC"):
                d = o["data"]
                for off in range(16, len(d) - 3, 4):
                    if struct.unpack_from(o["en"] + "I", d, off)[0] == k["id"]:
                        who.append("talking to %s" % o["name"])
                        break
            if o["bt"] == T("TaskBox") and o is not k and task_info(o)[1] == k["id"]:
                who.append("after task %s" % o["name"])
        how = "task %s (%s)" % (k["name"], ", ".join(sorted(set(who))) or "no starter in the data")
        for si, sid in enumerate(stages):
            ids = []
            if sid in level.texts:
                ids = [sid]
            elif sid in objs and "items" in objs[sid]:
                ids = [i for i in objs[sid]["items"] if i in level.texts]
            for tid in ids:
                out.append((how, STAGES[si], tid))
    return out


def level_start(level, talk):
    """Whether a chain from the level's SceneBegin starts this talk (or its task)."""
    objs = level.objs
    targets = {talk["id"]} | {k["id"] for k in objs.values() if k["bt"] == T("TaskBox") and task_info(k)[0] == talk["id"]}
    inc = {}
    for o in objs.values():
        for l in o["links"]:
            if l["dev"] in (E("StartConversation"), E("Run"), E("Evaluate")):
                inc.setdefault(l["dst"], []).append((o, l["src"]))
        for e in o.get("script", []):
            if e[2] in (E("StartConversation"), E("Run"), E("Evaluate")):
                inc.setdefault(e[1], []).append((o, None))
    todo, seen = list(targets), set(targets)
    for _ in range(6):
        nxt = []
        for t in todo:
            for o, src in inc.get(t, []):
                if src == E("SceneBegin"):
                    return True
                if o["bt"] in (T("Trigger"), T("NPC"), T("Button"), T("TalkBox")) or o["id"] in seen:
                    continue
                seen.add(o["id"])
                nxt.append(o["id"])
        todo = nxt
    return False


def report(folder, names, every):
    print("| Level | Talk box | Started by | Text | Seen by the guest | Why |")
    print("| --- | --- | --- | --- | --- | --- |")
    totals = [0, 0]
    for name in names:
        level = Level(folder, name)
        for talk in sorted((o for o in level.objs.values() if o["bt"] == T("TalkBox")), key=lambda o: o["name"]):
            begin = level_start(level, talk)
            starts = starts_of(level, talk) or [("no starter in the data", None, 0)]
            for how, stage, tid in starts:
                tname, text = level.text(tid) if tid else (None, None)
                why = shared(level, talk, text, stage)
                totals[why is not None] += 1
                if not (every or why or begin):
                    continue
                label = (tname or "(its current text)") + (" [%s]" % stage if stage else "")
                seen = "yes" if why else "no (only chats)"
                print("| %s | %s | %s%s | %s | %s | %s |" % (name, talk["name"], how, " (level start)" if begin else "",
                                                          label, seen, why or "-"))
    sys.stderr.write("talks that do something: %d, only chat: %d\n" % (totals[1], totals[0]))


def summary(folder, names):
    """One row per talk box: what starts it, its texts the guest sees (with
    why) and those that stay the starter's own."""
    print("| Level | Talk box (what starts it) | The guest sees it with the host | Stays the starter's own |")
    print("| --- | --- | --- | --- |")
    for name in names:
        level = Level(folder, name)
        for talk in sorted((o for o in level.objs.values() if o["bt"] == T("TalkBox")), key=lambda o: o["name"]):
            starts = starts_of(level, talk) or [("no starter in the data", None, 0)]
            hows, seen, own = [], [], []
            for how, stage, tid in starts:
                tname, text = level.text(tid) if tid else (None, None)
                label = (tname or "its current text") + (" (%s)" % stage if stage else "")
                why = shared(level, talk, text, stage)
                # A task's stage names itself; a link says what it sends.
                item = "%s: %s" % (label, why) if why and not why.startswith("its task's") else label
                how = re.sub(r" at [0-9.]+ s$", "", how)
                if how not in hows:
                    hows.append(how)
                lst = seen if why else own
                if item not in lst:
                    lst.append(item)
            begin = " (level start)" if level_start(level, talk) else ""
            print("| %s | %s%s: %s | %s | %s |" % (name, talk["name"], begin, "; ".join(hows), "; ".join(seen) or "-",
                                                 "; ".join(own) or "-"))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("assets")
    ap.add_argument("levels", nargs="*")
    ap.add_argument("--all", action="store_true", help="list the talks that only chat too")
    ap.add_argument("--summary", action="store_true", help="one row per talk box (MULTIPLAYER.md 29's list)")
    a = ap.parse_args()
    names = [n.upper() for n in a.levels]
    if not names:
        skip = {"MNUC", "MNUI", "MNUS", "BOOT", "FONT", "PLAT"}
        names = sorted({os.path.splitext(os.path.basename(p))[0].upper() for p in glob.glob(os.path.join(a.assets, "*", "*.HIP"))
                        if not os.path.basename(p).upper().endswith("_US.HIP")} - skip)
    if a.summary:
        summary(a.assets, names)
    else:
        report(a.assets, names, a.all)


if __name__ == "__main__":
    main()
