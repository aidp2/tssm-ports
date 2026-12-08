#!/usr/bin/env python3
"""The program's name on its windows before and after the game files are accepted (docs/GUI.md).

    python tools/title_test.py --exe build-pc/tssm.exe --assets DIR --out DIR [--name NAME]
                               [--runs LIST] [--lock DIR]

Owner's decision 2026-12-08: nothing the program ships with carries the game's title. Until the
player's game files are found and accepted the windows say the build-time name (TSSM_PC_TITLE,
"TSSM Dehydrated" by default); after, the long name "The SpongeBob SquarePants Movie: Dehydrated".
A build given a name of its own (--name, the TSSM_PC_TITLE it was built with) shows that name
throughout. Each run has a config.ini, save folder and log of its own in --out; the titles are
read from the real windows (Win32 GetWindowTextW, by the process's id) and from the log.

  empty     the launcher on an empty game-files folder: titled with the build-time name, in the
            window and the log (and a capture, launcher.png, of the heading). Then boot.HIP and
            font.HIP are copied into the folder: the window is retitled with the long name (the
            build-time name stays for a name of its own). The process is closed by the script.
  launcher  the launcher (TSSM_GUI_LAUNCHER=always) with good game files: the long name from its
            first frame; its capture, launcher.png, shows the heading.
  game      no launcher, good game files, BB02: the game's window and the overlay (opened on the
            About tab, captured as overlay_about.png) have the long name.

Run it under the GPU lock when other jobs use the GPU (--lock: a folder made while a run holds
it). Exits 0 when every row passed. Windows only (the titles are read with Win32); only the Python
standard library is used.
"""

import argparse
import ctypes
import ctypes.wintypes as wt
import os
import re
import shutil
import subprocess
import sys
import time

DEFAULT = "TSSM Dehydrated"
LONG = "The SpongeBob SquarePants Movie: Dehydrated"


def take_lock(lock):
    if not lock:
        return 0.0
    t0 = time.time()
    while True:
        try:
            os.mkdir(lock)
            with open(os.path.join(lock, "owner.txt"), "w") as f:
                f.write("title_test.py pid %d %s\n" % (os.getpid(), time.ctime()))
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


user32 = ctypes.windll.user32 if os.name == "nt" else None


def window_titles(pid):
    """The titles of the process's visible top-level windows."""
    titles = []
    proc = ctypes.WINFUNCTYPE(wt.BOOL, wt.HWND, wt.LPARAM)

    def each(hwnd, _):
        owner = wt.DWORD()
        user32.GetWindowThreadProcessId(hwnd, ctypes.byref(owner))
        if owner.value == pid and user32.IsWindowVisible(hwnd):
            buf = ctypes.create_unicode_buffer(256)
            user32.GetWindowTextW(hwnd, buf, 256)
            if buf.value:
                titles.append(buf.value)
        return True

    user32.EnumWindows(proc(each), 0)
    return titles


def wait_title(p, want=None, timeout=60.0):
    """The process's window title once it has one (or, with want, once it reads want)."""
    end = time.time() + timeout
    last = None
    while time.time() < end and p.poll() is None:
        titles = window_titles(p.pid)
        if titles:
            last = titles[0]
            if want is None or last == want:
                return last
        time.sleep(0.1)
    return last


def setup(out, name, config):
    folder = os.path.join(out, name)
    if os.path.isdir(folder):
        shutil.rmtree(folder)
    for sub in ("save", "mods-none", "frames", "files"):
        os.makedirs(os.path.join(folder, sub), exist_ok=True)
    with open(os.path.join(folder, "config.ini"), "w", newline="\r\n") as f:
        f.write("[video]\nmode = windowed\naspect = 4:3\nwidth = 640\nheight = 480\nbackend = d3d9\n"
                "[game]\nintro_movies = off\nboot = BB02\n" + config)
    return folder


def environment(folder, assets, extra):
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
        "TSSM_AUDIO": "0",
        "SDL_AUDIO_DRIVER": "dummy",
    })
    env.update(extra)
    return env


def finish(p, timeout):
    try:
        return p.wait(timeout=timeout)
    except subprocess.TimeoutExpired:
        p.kill()
        p.wait()
        return "closed by the script"


def log_text(folder):
    path = os.path.join(folder, "tssm.log")
    text = open(path, "rb").read().decode("utf-8", "replace") if os.path.exists(path) else ""
    out = os.path.join(folder, "stdout.txt")
    if not text and os.path.exists(out):
        text = open(out, "rb").read().decode("utf-8", "replace")
    return text


def run_empty(exe, assets, out, name, lock, timeout):
    folder = setup(out, "empty", "")
    files = os.path.join(folder, "files")
    env = environment(folder, files, {
        "TSSM_GUI_LAUNCHER": "auto",
        "TSSM_GUI_CAPTURE": os.path.join(folder, "launcher.png"),
        "TSSM_GUI_CAPTURE_FRAMES": "30",
    })
    rows = []
    waited = take_lock(lock)
    try:
        with open(os.path.join(folder, "stdout.txt"), "wb") as o:
            p = subprocess.Popen([exe], cwd=folder, env=env, stdout=o, stderr=subprocess.STDOUT)
            try:
                before = wait_title(p, timeout=60)
                time.sleep(1.5)  # the capture, and a second look at a title that should not move
                still = wait_title(p, timeout=5)
                for f in ("boot.HIP", "font.HIP"):
                    shutil.copy(os.path.join(assets, f), os.path.join(files, f))
                want = LONG if name == DEFAULT else name
                after = wait_title(p, want=want, timeout=15)
                if name != DEFAULT:
                    time.sleep(3.0)  # a name of its own must not change at all
                    after = wait_title(p, timeout=5)
            finally:
                code = finish(p, 0.1)
    finally:
        drop_lock(lock)
    text = log_text(folder)
    rows.append(("launcher window before the files: \"%s\"" % name, before == name and still == name,
                 "read %r, then %r" % (before, still)))
    rows.append(("the log names the launcher's title \"%s\"" % name,
                 re.search(r"launcher open \(renderer [^)]*\), titled %s\r?$" % re.escape(name), text,
                           re.M) is not None, ""))
    rows.append(("launcher heading captured before the files", os.path.exists(os.path.join(folder, "launcher.png")),
                 ""))
    want = LONG if name == DEFAULT else name
    rows.append(("launcher window after the files: \"%s\"" % want, after == want, "read %r" % after))
    if name == DEFAULT:
        rows.append(("the log says the files were accepted with the long name",
                     ("tssm: title: %s (game files accepted)" % LONG) in text, ""))
    else:
        rows.append(("the log never shows the long name", LONG not in text, ""))
    return rows, code, waited


def run_launcher(exe, assets, out, name, lock, timeout):
    folder = setup(out, "launcher", "")
    env = environment(folder, assets, {
        "TSSM_GUI_LAUNCHER": "always",
        "TSSM_GUI_CAPTURE": os.path.join(folder, "launcher.png"),
        "TSSM_GUI_CAPTURE_FRAMES": "30",
        "TSSM_GUI_EXIT": "1",
    })
    waited = take_lock(lock)
    try:
        with open(os.path.join(folder, "stdout.txt"), "wb") as o:
            p = subprocess.Popen([exe], cwd=folder, env=env, stdout=o, stderr=subprocess.STDOUT)
            try:
                seen = wait_title(p, timeout=60)
            finally:
                code = finish(p, timeout)
    finally:
        drop_lock(lock)
    text = log_text(folder)
    want = LONG if name == DEFAULT else name
    return [
        ("launcher window with good files: \"%s\"" % want, seen == want, "read %r" % seen),
        ("the log names the launcher's title \"%s\"" % want,
         re.search(r"launcher open \(renderer [^)]*\), titled %s\r?$" % re.escape(want), text, re.M) is not None,
         ""),
        ("launcher heading captured", os.path.exists(os.path.join(folder, "launcher.png")), ""),
        ("exited 0 after the capture", code == 0, "exit %r" % (code,)),
    ], code, waited


def run_game(exe, assets, out, name, lock, timeout):
    folder = setup(out, "game", "")
    env = environment(folder, assets, {
        "TSSM_GUI_LAUNCHER": "never",
        "TSSM_GUI_OPEN_AT": "100",
        "TSSM_GUI_TAB": "about",
        "TSSM_GUI_CAPTURE": os.path.join(folder, "overlay_%s.png"),
        "TSSM_GUI_CAPTURE_FRAMES": "30",
        "TSSM_GUI_EXIT": "1",
        "TSSM_EXIT_AFTER": "3000",
    })
    waited = take_lock(lock)
    try:
        with open(os.path.join(folder, "stdout.txt"), "wb") as o:
            p = subprocess.Popen([exe], cwd=folder, env=env, stdout=o, stderr=subprocess.STDOUT)
            try:
                seen = wait_title(p, timeout=90)
            finally:
                code = finish(p, timeout)
    finally:
        drop_lock(lock)
    text = log_text(folder)
    want = LONG if name == DEFAULT else name
    m = re.search(r"^tssm: window title: (.*?)\r?$", text, re.M)
    o = re.findall(r"^tssm: gui: overlay titled (.*?)\r?$", text, re.M)
    return [
        ("game window: \"%s\"" % want, seen == want, "read %r" % seen),
        ("the log's window title: \"%s\"" % want, m is not None and m.group(1) == want,
         "log %r" % (m.group(1) if m else None)),
        ("overlay titled \"%s\", and only that" % want, o == [want], "log %r" % o),
        ("About tab captured", os.path.exists(os.path.join(folder, "overlay_about.png")), ""),
        ("exited 0 after the capture", code == 0, "exit %r" % (code,)),
    ], code, waited


RUNS = {"empty": run_empty, "launcher": run_launcher, "game": run_game}


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--exe", required=True)
    ap.add_argument("--assets", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--name", default=DEFAULT, help="the TSSM_PC_TITLE the program was built with")
    ap.add_argument("--runs", default=",".join(RUNS))
    ap.add_argument("--lock", default=None)
    ap.add_argument("--timeout", type=int, default=240)
    a = ap.parse_args()
    if user32 is None:
        sys.exit("title_test.py reads window titles with Win32: Windows only")
    exe = os.path.abspath(a.exe)
    total = passed = 0
    for name in a.runs.split(","):
        t0 = time.time()
        rows, code, waited = RUNS[name](exe, os.path.abspath(a.assets), os.path.abspath(a.out), a.name, a.lock,
                                        a.timeout)
        print("== %s (%.0f s, lock wait %.0f s, exit %r)" % (name, time.time() - t0, waited, code))
        for what, ok, detail in rows:
            total += 1
            passed += ok
            print("  %s  %s%s" % ("PASS" if ok else "FAIL", what, ("  [%s]" % detail) if detail else ""))
    print("%d of %d rows passed" % (passed, total))
    sys.exit(0 if passed == total else 1)


if __name__ == "__main__":
    main()
