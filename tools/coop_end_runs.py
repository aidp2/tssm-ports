"""Two-copy runs of the 0.9.9 co-op review's fixes (docs/MULTIPLAYER.md 19.1): a session that
ends with the guest still in its level, the host's same-level reload and the host's movies. A run
with a save is followed by a solo load of the guest's slot.

    python tools/coop_end_runs.py --exe EXE --assets DIR --out DIR [scenario ...]

Run it under the GPU lock when other jobs use the GPU. Exits 0 when every row passed.

Scenarios:
  pt01-switch   Astra 2: both in PT01 (the guest joins in its own level), the host presses
                SPIKEWALL_BUTTON_01, kicks the guest, the guest saves into slot 1; a solo
                reload of that slot must find the button up (state 0).
  bb01-task     Astra 1: both in BB01, the guest runs Mindy's first end script (the host gets
                the token), is kicked and saves; a solo reload must find the guest's own task
                counters (as a solo control's) and no token.
  bb01-control  the control for bb01-task: the guest's game alone, same frames, no co-op.
  am01-again    Astra 4: both in AM01; the host's task transport loads AM01 again; the guest
                must load it again too (its barrier, the host's block, EV_GO).
  bb01-movie    Astra 5: both in BB01; the host plays story 4 (a held game thread): the guest
                must keep holding the host's world (the partner reported stalled) until the
                host's frames come again.
  n1-blackout   network review N1: the host's double points; the guest's connection is cut for
                80 s (joining again gives up); the guest must have its own cheats back and
                save without them.
  pt01-chest    Astra 6: the guest touches a shiny object in PT01 (the host gives it: it flies
                to the guest, moved away at once) and stops co-op 4, 6, 8 or 11 frames later:
                one that lands after the guest's own progress came back gives nothing.
Only the Python standard library; it uses tools/coop_test.py's environment and boot helpers.
"""
import argparse, os, re, shutil, subprocess, sys, time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import coop_test as ct  # noqa: E402

LOAD_SLOT1 = "400:start,700:down,800:a,1050:a"


def launch(exe, folder, env):
    out = open(os.path.join(folder, "stdout.txt"), "wb")
    return subprocess.Popen([exe], cwd=folder, env=env, stdout=out, stderr=subprocess.STDOUT), out


def wait(procs, timeout):
    t0 = time.time()
    codes = []
    for p, f in procs:
        left = max(1, timeout - (time.time() - t0))
        try:
            codes.append(p.wait(timeout=left))
        except subprocess.TimeoutExpired:
            p.kill()
            p.wait()
            codes.append("timeout")
        f.close()
    return codes


def read(folder):
    for name in ("tssm.log", "stdout.txt"):
        path = os.path.join(folder, name)
        if os.path.exists(path):
            with open(path, encoding="latin-1") as f:
                return f.read()
    return ""


def pair(a, name, scene, host_extra, guest_extra, host_exit, guest_exit, host_script=None, guest_script=None,
         port=24900, boot=True, join_at=0):
    """join_at: the guest starts with co-op off and joins through its Co-op tab at that frame,
    in the level it loaded by itself (a level not loaded from the host's block)."""
    if join_at:
        guest_extra = dict(guest_extra)
        guest_extra["TSSM_COOP"] = "off"
        guest_extra["TSSM_TEST_COOP_TAB"] = "%d:name=Guest,address=127.0.0.1:%d,password=coopfix,join" % (
            join_at, port) + guest_extra.pop("TAB_MORE", "")
    out = os.path.join(a.out, "%s_%s" % (name, time.strftime("%H%M%S")))
    host_dir, guest_dir = os.path.join(out, "host"), os.path.join(out, "join")
    os.makedirs(host_dir)
    os.makedirs(guest_dir)
    mod = ct.boot_mod(a.assets, out, scene) if boot else os.path.join(out, "mod_none")
    os.makedirs(mod, exist_ok=True)
    sc = ct.SCENES.get(scene, {"host_script": "10:a", "guest_script": "10:a"})
    th = {"exit": host_exit, "frames": [host_exit - 50], "hud": host_exit - 100, "gui": host_exit - 60}
    tg = {"exit": guest_exit, "frames": [guest_exit - 50], "hud": guest_exit - 100, "gui": guest_exit - 60}
    he = ct.env_for("host", host_dir, a.assets, mod, port, "coopfix", host_script or sc["host_script"],
                    host_extra, th, host_extra.pop("PLACE", ""))
    ge = ct.env_for("join", guest_dir, a.assets, mod, port, "coopfix", guest_script or sc["guest_script"],
                    guest_extra, tg, guest_extra.pop("PLACE", ""))
    for e in (he, ge):
        e["TSSM_COOP_LOG"] = "30"
    procs = [launch(a.exe, host_dir, he)]
    time.sleep(1.0)
    procs.append(launch(a.exe, guest_dir, ge))
    codes = wait(procs, a.timeout)
    return out, host_dir, guest_dir, codes


def solo_verify(a, name, save_from, extra, exit_frame=1600, script=""):
    folder = os.path.join(a.out, "%s_%s" % (name, time.strftime("%H%M%S")))
    os.makedirs(os.path.join(folder, "frames"))
    shutil.copytree(save_from, os.path.join(folder, "save"))
    os.makedirs(os.path.join(folder, "mods-none"))
    with open(os.path.join(folder, "config.ini"), "w", newline="\r\n") as f:
        f.write("[video]\naspect = 4:3\nwidth = 640\nheight = 480\nmode = windowed\nbackend = d3d9\n"
                "[game]\nintro_movies = off\nsave_text = xbox\n[gui]\nlauncher = never\n")
    env = dict(os.environ)
    for k in [k for k in env if k.upper().startswith("TSSM_")]:
        del env[k]
    env.update({
        "TSSM_ASSETS": a.assets,
        "TSSM_CONFIG": os.path.join(folder, "config.ini"),
        "TSSM_SAVE_DIR": os.path.join(folder, "save"),
        "TSSM_MODS_DIR": os.path.join(folder, "mods-none"),
        "TSSM_LOG": os.path.join(folder, "tssm.log"),
        "TSSM_CAPTURE_DIR": os.path.join(folder, "frames"),
        "TSSM_CAPTURE_FRAMES": str(exit_frame - 20),
        "TSSM_EXIT_AFTER": str(exit_frame),
        "TSSM_INPUT": LOAD_SLOT1 + ("," + script if script else ""),
        "TSSM_AUDIO": "0",
        "SDL_AUDIO_DRIVER": "dummy",
    })
    env.update(extra)
    codes = wait([launch(a.exe, folder, env)], a.timeout)
    return folder, codes


class Rows:
    def __init__(self, name):
        self.name, self.rows = name, []

    def __call__(self, what, ok, detail=""):
        self.rows.append((what, bool(ok), detail))
        print("  %-92s %s %s" % (what, "PASS" if ok else "FAIL", detail), flush=True)

    def done(self, where):
        n = sum(1 for r in self.rows if r[1])
        print("%s: PASS %d of %d (%s)" % (self.name, n, len(self.rows), where), flush=True)
        return n == len(self.rows)


BUTTON = "dd7812d7"


def button_states(log):
    return [int(m.group(2)) for m in re.finditer(r"watch: frame (\d+) %s .* button (\d+)" % BUTTON, log)]


def run_pt01_switch(a):
    r = Rows("pt01-switch")
    host = {"PLACE": "950:%s" % ct.PRESS_BUTTON_VIEW, "TSSM_TEST_PRESS": "1050:SPIKEWALL_BUTTON_01:8",
            "TSSM_TEST_COOP_KICK": "1900", "TSSM_TEST_WATCH": "900-2000/50:%s" % BUTTON,
            "TSSM_TEST_HEALTH_KEEP": "3"}
    guest = {"TSSM_TEST_WATCH": "900-2600/50:%s" % BUTTON, "TSSM_TEST_SAVE": "2400",
             "TSSM_TEST_HEALTH_KEEP": "3"}
    out, hd, gd, codes = pair(a, "pt01-switch", "PT01", host, guest, 2100, 2700, join_at=650)
    h, g = read(hd), read(gd)
    r("both exited by themselves", codes == [0, 0], str(codes))
    r("the host pressed the button", "SPIKEWALL_BUTTON_01 pressed" in h)
    told = g.find("coop: disconnected: the host removed you from the game")
    r("the guest was kicked", told >= 0)
    before = button_states(g[:told]) if told >= 0 else []
    r("the guest's button went down with the host's press", 3 in before or 1 in before, str(before[-3:]))
    reset = g.find("the level goes back to how this game had it")
    r("the guest's level went back to its own after the kick", reset > told >= 0)
    saved = re.search(r"tssm: saved \S+SpongeBobMovie01", g)
    r("the guest's save by hand after that was written", saved is not None and saved.start() > reset)
    after = button_states(g[reset:]) if reset >= 0 else []
    r("the guest's button is up after the reset", after != [] and after[-1] == 0, str(after[-3:]))
    if saved is None:
        return r.done(out)
    folder, vcodes = solo_verify(a, "pt01-switch-verify", os.path.join(gd, "save"),
                                 {"TSSM_TEST_WATCH": "1200-1520/60:%s" % BUTTON}, 1550)
    v = read(folder)
    st = button_states(v)
    r("solo reload of the guest's slot: in PT01", "A1" in v and "PT01" in v)
    r("solo reload: the button is up (state 0), as the guest's own game had it", st != [] and set(st) == {0},
      str(st))
    return r.done(out + " / " + folder)


def counters(log):
    m = re.findall(r"replay: warp: counters (\S+) ([\d ]+); tokens (\d+)", log)
    return m[-1] if m else None


def run_bb01_task(a, control=False):
    name = "bb01-control" if control else "bb01-task"
    r = Rows(name)
    # After the kick the guest goes to AM01 (the pause menu's task select) and saves there: its
    # leaving writes BB01's progress (CNTR) whether BB01 was reset to its own or was loaded from
    # the host's block (5.7: no save there until it is left).
    guest = {"TSSM_TEST_SEND": "850:MINDY_1_END_SCRIPT", "TSSM_TEST_REPLAY": "2250:2:5",
             "TSSM_TEST_SAVE": "2700", "CONFIG": "skip_all_movies = on" + chr(10)}
    if control:
        # The guest's game alone: the same boot, frames, warp and save, no co-op and no script.
        guest = {"TSSM_TEST_REPLAY": "2250:2:5", "TSSM_TEST_SAVE": "2700",
                 "CONFIG": "skip_all_movies = on" + chr(10)}
        out = os.path.join(a.out, "%s_%s" % (name, time.strftime("%H%M%S")))
        gd = os.path.join(out, "join")
        os.makedirs(gd)
        mod = ct.boot_mod(a.assets, out, "BB01")
        tg = {"exit": 2900, "frames": [2850], "hud": 2800, "gui": 2840}
        ge = ct.env_for("join", gd, a.assets, mod, 0, "coopfix", ct.SCENES["BB01"]["guest_script"], guest, tg, "")
        for k in [k for k in ge if k.startswith("TSSM_COOP")]:
            del ge[k]
        codes = wait([launch(a.exe, gd, ge)], a.timeout)
        g = read(gd)
    else:
        host = {"TSSM_TEST_COOP_KICK": "1900"}
        out, hd, gd, codes = pair(a, name, "BB01", host, guest, 2100, 2900, join_at=650)
        h, g = read(hd), read(gd)
        r("the host got the token the guest's script gave", "the host gave this player pickup" in g)
        told = g.find("coop: disconnected: the host removed you from the game")
        r("the guest was kicked", told >= 0)
        backs = re.findall(r"own task counters are back \(([^)]*)\): (\d+) of them had changed", g[told:])
        r("the guest's own task counters came back at the kick", any(int(n) > 0 for _, n in backs), str(backs))
        reset = g.find("the level goes back to how this game had it")
        hostblock = g.find("loads again to take the host's level block")
        r("the guest's BB01 went back to its own after the kick, or was the host's block (left before saving)",
          reset > told >= 0 or hostblock >= 0, "reset" if reset > told else "host's block")
    saved = re.search(r"tssm: saved \S+SpongeBobMovie01", g)
    r("the guest's save by hand was written", saved is not None)
    if saved is None:
        return r.done(out), None
    folder, vcodes = solo_verify(a, name + "-verify", os.path.join(gd, "save"),
                                 {"TSSM_TEST_REPLAY": "1500:3:1", "TSSM_TEST_REPLAYLOG": "100"}, 1600)
    v = read(folder)
    c = counters(v)
    r("solo reload: the world 3 counters and tokens were logged", c is not None, str(c))
    return r.done(out + " / " + folder), c


def run_am01_again(a):
    r = Rows("am01-again")
    # The host's own task transport to AM01 (world 3 task 4 in the task table?): TSSM_TEST_REPLAY's warp.
    host = {"TSSM_TEST_REPLAY": "1200:%s" % a.am01_task, "TSSM_TEST_REPLAYLOG": "100"}
    guest = {}
    out, hd, gd, codes = pair(a, "am01-again", "AM01", host, guest, 2600, 2500)
    h, g = read(hd), read(gd)
    r("both exited by themselves", codes == [0, 0], str(codes))
    sent = re.search(r"going to AM01; the guest is told \(EV_LEVEL\)", h)
    r("the host told the guest it loads AM01 again", sent is not None)
    again = g.find("the host is going to AM01 (EV_LEVEL): it loads this level again")
    r("the guest heard it as this level again", again >= 0)
    follow = g.find("following the host to AM01", again)
    r("the guest loaded AM01 again", again >= 0 and follow > again)
    asked = len(re.findall(r"AM01 is loaded; asked the host for its level block", g))
    r("the guest asked for the host's block on both loads", asked >= 2, str(asked))
    started = re.search(r"the host starts AM01 \(EV_GO", g[follow:] if follow > 0 else "")
    r("the guest started the new visit with the host (EV_GO)", started is not None)
    waited = re.search(r"the guest has loaded AM01 \(waited", h)
    r("the host waited for the guest at its barrier", waited is not None)
    return r.done(out)


def run_bb01_movie(a):
    r = Rows("bb01-movie")
    # The host's game plays BB01's story 4 by its own dispatcher event (TSSM_TEST_SEND is a script;
    # TSSM_TEST_EVENT plays the movie by name if the build has it).
    host = {"TSSM_TEST_SEND": "720:MINDY_1_END_SCRIPT"}
    guest = {}
    out, hd, gd, codes = pair(a, "bb01-movie", "BB01", host, guest, 2100, 2400)
    h, g = read(hd), read(gd)
    r("both exited by themselves", codes == [0, 0], str(codes))
    mv = h.find("tssm: movie ")
    r("the host played a movie", mv >= 0, h[mv:mv + 80].splitlines()[0] if mv >= 0 else "")
    r("the host told the guest it stalled (STALL) during the movie",
      "telling the other player (STALL)" in h[mv:] if mv >= 0 else False)
    waits = [int(x) for x in re.findall(r"the partner's game has run no frame for (\d+) ms; waiting for it", g)]
    r("the guest waited for the host's game", waits != [], str(waits))
    shown = g.find("coop: the host's world is shown")
    off = g.find("posing the host's things off")
    r("the guest kept the host's world through the movie (never posed it off while joined)",
      shown >= 0 and off < 0, g[off:off + 60] if off >= 0 else "")
    return r.done(out)


def run_pt01_chest(a, leave_after):
    """Astra 6: the guest touches PT01's chest (the host is asked and gives it: it flies to the
    guest, who was moved away at once), and leaves the session while it flies."""
    r = Rows("pt01-chest+%d" % leave_after)
    chest = "ccdd4133"  # TREASURECHEST_PICKUP_01
    host = {"TSSM_TEST_HEALTH_KEEP": "3"}
    guest = {"PLACE": "1300:38.33:1.9:36.57:0,1303:37.4:10.0:52.2:0",
             "TSSM_TEST_HEALTH_KEEP": "3", "TAB_MORE": ";%d:stop" % (1300 + leave_after)}
    out, hd, gd, codes = pair(a, "pt01-chest", "PT01", host, guest, 1800, 1700, join_at=650)
    # the leave: the Co-op tab's, a few frames after the touch
    h, g = read(hd), read(gd)
    gave = re.search(r"the host gave this player pickup (\d+) \(type 1 index \d+\)", g)
    r("the host gave the guest the shiny object it touched", gave is not None)
    left = g.find("coop: left")
    if left < 0:
        left = g.find("disconnected")
    r("the guest left the session", left >= 0)
    orphan = re.search(r"pickup (\d+) the host gave arrived after this player's own progress came back", g)
    r("the shiny object arrived after the guest's own progress came back, and gave nothing", orphan is not None,
      orphan.group(0) if orphan else "")
    return r.done(out)


def run_n1(a):
    r = Rows("n1-blackout")
    host = {"TSSM_TEST_CHEAT": "800:code:double_points"}
    guest = {"TSSM_TEST_CHEATLOG": "30", "TSSM_TEST_BLACKOUT": "1200:80", "TSSM_TEST_SAVE": "7000"}
    out, hd, gd, codes = pair(a, "n1-blackout", "BB02", host, guest, 7300, 7200)
    h, g = read(hd), read(gd)
    samples = r"cheats word (\w+) multiplier (\d+)[^\n]* following (\d+)"
    gave = g.find("joining again gave up")
    r("the guest joined again and gave up", gave >= 0)
    before = re.findall(samples, g[:gave]) if gave >= 0 else []
    after = re.findall(samples, g[gave:]) if gave >= 0 else []
    r("the guest borrowed the host's double points", ("0x00040000", "2", "1") in before)
    r("the guest's own cheats came back after joining again gave up", after != [] and after[-1] == ("0x00000000", "1", "0"),
      str(after[-1:]))
    saved = re.search(r"tssm: saved \S+SpongeBobMovie01", g)
    r("the guest's save was written", saved is not None)
    if saved is None:
        return r.done(out)
    folder, vcodes = solo_verify(a, "n1-verify", os.path.join(gd, "save"), {"TSSM_TEST_CHEATLOG": "100"}, 1600)
    v = read(folder)
    vs = re.findall(samples, v)
    r("solo reload: no cheats and multiplier 1 in the guest's save", vs != [] and vs[-1][:2] == ("0x00000000", "1"),
      str(vs[-1:]))
    return r.done(out + " / " + folder)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--exe", required=True)
    ap.add_argument("--assets", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--timeout", type=float, default=400)
    ap.add_argument("--am01-task", default="2:5")
    ap.add_argument("--movie-send", default="")
    ap.add_argument("scenarios", nargs="*")
    a = ap.parse_args()
    a.exe = os.path.abspath(a.exe)
    os.makedirs(a.out, exist_ok=True)
    want = set(a.scenarios) or {"pt01-switch", "bb01-task", "bb01-control"}
    ok = True
    ctrl = task = None
    if "pt01-switch" in want:
        ok &= run_pt01_switch(a)
    if "bb01-control" in want:
        o, ctrl = run_bb01_task(a, control=True)
        ok &= o
    if "bb01-task" in want:
        o, task = run_bb01_task(a)
        ok &= o
    if ctrl and task:
        same = ctrl == task
        print("  %-92s %s %s" % ("bb01: the kicked guest's slot has the control's counters and tokens",
                                 "PASS" if same else "FAIL", "%s vs %s" % (task, ctrl)), flush=True)
        ok &= same
    if "am01-again" in want:
        ok &= run_am01_again(a)
    if "bb01-movie" in want:
        ok &= run_bb01_movie(a)
    for k in (4, 6, 8, 11):
        if "pt01-chest" in want:
            ok &= run_pt01_chest(a, k)
    if "n1-blackout" in want:
        ok &= run_n1(a)
    print("ALL-PASS" if ok else "SOME-FAILED", flush=True)
    sys.exit(0 if ok else 1)


if __name__ == "__main__":
    main()
