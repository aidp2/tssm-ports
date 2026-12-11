#!/usr/bin/env python3
"""Quitting while co-op checks the game files leaves every file as it was.

    python tools/coop_files_test.py --assets DIR --exe build-x/tssm.exe --out DIR [--runs N]

The Co-op page checks the player's game files (iCoopAssets.cpp) to tell whether another
player's are the same. The game may close in the middle of that; it once wrote its list of
checksums over one of the game's own files then.

Every run is on a copy, made under --out, of the few files the game needs to reach its title;
--assets is only read. A mod folder of made-up files makes the check take some seconds.

  quit    (--runs times) opens the Co-op page and closes the game a moment later, a little
          later each time. Every file must be as it was; the check must not go on to its
          end, nor hold the game open for it; and no coop_files.cache may be left.
  host    the same with the game set to host as it starts.
  finish  the check is left to end. coop_files.cache is in the save folder, and every file
          is as it was.

It starts the game in a window each time.
"""
import argparse
import hashlib
import os
import shutil
import subprocess
import sys
import time

JUNK_BYTES = 32 << 20
JUNK_FILES = 48
HOLD = 2.5  # seconds a closing game may take after its exit line


def state(*folders):
    """path -> (size, SHA-256) of every file under `folders`; a hard link's file read once."""
    out, read = {}, {}
    for folder in folders:
        for root, _, files in os.walk(folder):
            for name in files:
                path = os.path.join(root, name)
                st = os.stat(path)
                key = (st.st_dev, st.st_ino, st.st_size, st.st_mtime_ns)
                if key not in read:
                    with open(path, "rb") as f:
                        read[key] = hashlib.sha256(f.read()).hexdigest()
                out[path] = (st.st_size, read[key])
    return out


def setup(assets, out):
    files, mod = os.path.join(out, "files"), os.path.join(out, "mod")
    for d in (files, mod):
        shutil.rmtree(d, ignore_errors=True)
        os.makedirs(d)
    for name in sorted(os.listdir(assets)):
        src = os.path.join(assets, name)
        if os.path.isfile(src) and name.lower().endswith((".hip", ".hop", ".ini")):
            shutil.copyfile(src, os.path.join(files, name))
        elif os.path.isdir(src) and name.lower() in ("mn", "pl"):
            shutil.copytree(src, os.path.join(files, name))
    first = os.path.join(mod, "junk_00.bin")
    with open(first, "wb") as f:
        f.write(b"junk" * (JUNK_BYTES // 4))
    for i in range(1, JUNK_FILES):
        path = os.path.join(mod, "junk_%02d.bin" % i)
        try:
            os.link(first, path)
        except OSError:
            shutil.copyfile(first, path)
    return files, mod


def run(a, name, files, mod, exit_at, host=False, port=24760):
    """One run: (the log, seconds from the exit line to the end, the save folder's files)."""
    d = os.path.join(a.out, "run")
    shutil.rmtree(d, ignore_errors=True)
    save = os.path.join(d, "save")
    os.makedirs(save)
    log = os.path.join(d, "tssm.log")
    with open(os.path.join(d, "config.ini"), "w", newline="\r\n") as f:
        f.write("[video]\nmode = windowed\naspect = 4:3\nwidth = 640\nheight = 480\n"
                "[gui]\nlauncher = never\n[game]\nintro_movies = off\n")
    env = {k: v for k, v in os.environ.items() if not k.upper().startswith("TSSM_")}
    env.update({
        "TSSM_ASSETS": files, "TSSM_CONFIG": os.path.join(d, "config.ini"), "TSSM_SAVE_DIR": save,
        "TSSM_MODS_DIR": os.path.join(d, "mods-none"), "TSSM_LOG": log, "TSSM_AUDIO": "0",
        "TSSM_COOP_BIND": "loopback", "TSSM_COOP_LAN_PORT": str(port + 1),
        "TSSM_EXIT_AFTER": str(exit_at)})
    if mod:
        env["TSSM_MOD"] = mod
    if host:
        env.update({"TSSM_COOP": "host", "TSSM_COOP_PORT": str(port), "TSSM_COOP_PASSWORD": "coop-files-test"})
    else:
        env.update({"TSSM_GUI_OPEN_AT": "60", "TSSM_GUI_TAB": "coop"})
    with open(os.path.join(d, "stdout.txt"), "wb") as o:
        p = subprocess.Popen([a.exe], cwd=d, env=env, stdout=o, stderr=subprocess.STDOUT)
        said, deadline = None, time.time() + a.timeout
        while p.poll() is None and time.time() < deadline:
            if said is None:
                try:
                    if b"TSSM_EXIT_AFTER reached" in open(log, "rb").read():
                        said = time.time()
                except OSError:
                    pass
            time.sleep(0.02)
        ended = time.time()
        if p.poll() is None:
            p.kill()
            p.wait()
    text = open(log, "rb").read().decode("utf-8", "replace") if os.path.exists(log) else ""
    saved = sorted(os.path.relpath(os.path.join(r, f), save).replace("\\", "/")
                   for r, _, fs in os.walk(save) for f in fs)
    return text, ended - said if said else None, saved, p.returncode


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--assets", default=os.environ.get("TSSM_ASSETS"), help="the Xbox game files (only read)")
    ap.add_argument("--exe", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--runs", type=int, default=6)
    ap.add_argument("--timeout", type=float, default=90)
    a = ap.parse_args()
    a.exe, a.out = os.path.abspath(a.exe), os.path.abspath(a.out).replace("\\", "/")
    if not a.assets or not os.path.exists(os.path.join(a.assets, "sb04.ini")):
        sys.exit("--assets: no sb04.ini in %s" % a.assets)
    os.makedirs(a.out, exist_ok=True)
    files, mod = setup(a.assets, a.out)
    before = state(files, mod)
    failed = 0

    todo = [("quit %d" % (i + 1), 63 + 5 * i, False) for i in range(a.runs)] + [("host", 20, True)]
    for name, exit_at, host in todo + [("finish", 400, False)]:
        finish = name == "finish"
        text, took, saved, code = run(a, name, files, None if finish else mod, exit_at, host)
        after = state(files, mod)
        changed = sorted(os.path.relpath(p, a.out) for p in set(before) | set(after)
                         if before.get(p) != after.get(p))
        why = []
        if changed:
            why.append("%d files changed: %s" % (len(changed), ", ".join(changed[:3])))
        if code != 0 or took is None:
            why.append("the run did not end by itself (%s)" % code)
        if not host and "searching for games on this network" not in text:
            why.append("the Co-op page did not start a check")
        checked = "coop: game files checked" in text
        if finish:
            if not checked or saved.count("coop_files.cache") != 1:
                why.append("the check did not leave its cache (%s)" % saved)
        else:
            if checked:
                why.append("the check went on to its end")
            if any("coop_files" in f for f in saved):
                why.append("a cache was left: %s" % saved)
            if took is not None and took > HOLD:
                why.append("closing took %.1f s" % took)
        failed += bool(why)
        print("%-8s frame %-4d %s%s" % (name, exit_at, "PASS" if not why else "FAIL: " + "; ".join(why),
                                        " (closed in %.1f s)" % took if took is not None and not why else ""))
        sys.stdout.flush()
        if changed:
            # The copy again, for the next run.
            files, mod = setup(a.assets, a.out)
            before = state(files, mod)
    print("%d of %d passed" % (len(todo) + 1 - failed, len(todo) + 1))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
