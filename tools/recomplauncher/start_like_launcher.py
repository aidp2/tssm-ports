"""Starts an unpacked desktop download the way RecompLauncher would, and lists what it wrote.

    python -I tools/recomplauncher/start_like_launcher.py --install DIR --game DIR --user DIR
                                                          [--exit-after FRAMES]

--install  an unpacked download (the Windows zip's files, the Linux archive's folder, the Mac
           zip's folder) with its recomplauncher.json.
--game     the game files folder a player would pick (the file's input "game").
--user     a stand-in for the per-user folder (APPDATA, XDG_DATA_HOME, or HOME on a Mac), so the
           run never touches the real one. Old data put there in advance shows the one-time copy.

The program, the environment ({data}, {install}, {input:game}) and the data folder come from the
download's own recomplauncher.json; RECOMPLAUNCHER=1 and RECOMPLAUNCHER_DATA are added as the
launcher adds them. The game runs from the install folder until TSSM_EXIT_AFTER frames. Then
every file created or changed under --install and --user is listed, inside {data} or not.
Exit 0 when the game exited 0 and wrote nothing outside {data}. It opens a game window: take the
GPU lock around it where the machine is shared (docs/MULTIPLAYER.md 4.7).
"""
import argparse
import json
import os
import subprocess
import sys


def snapshot(root):
    out = {}
    for d, _, files in os.walk(root):
        for f in files:
            p = os.path.join(d, f)
            try:
                st = os.stat(p)
            except OSError:
                continue
            out[os.path.normcase(os.path.abspath(p))] = (st.st_size, st.st_mtime_ns)
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--install", required=True)
    ap.add_argument("--game", required=True)
    ap.add_argument("--user", required=True)
    ap.add_argument("--exit-after", type=int, default=600)
    args = ap.parse_args()

    install = os.path.abspath(args.install)
    manifest = json.load(open(os.path.join(install, "recomplauncher.json"), encoding="utf-8"))
    data = os.path.join(install, "recompdata")
    os.makedirs(data, exist_ok=True)  # the launcher makes it before the game starts
    os.makedirs(args.user, exist_ok=True)

    program = None
    for name in manifest["start"]["program"]:
        p = os.path.join(install, name)
        if name.endswith(".app"):
            p = os.path.join(p, "Contents", "MacOS", "tssm")
        if os.path.isfile(p):
            program = p
            break
    if program is None:
        sys.exit("no program of %r in %s" % (manifest["start"]["program"], install))

    def fill(v):
        return (v.replace("{data}", data.replace("\\", "/"))
                 .replace("{install}", install.replace("\\", "/"))
                 .replace("{input:game}", os.path.abspath(args.game).replace("\\", "/")))

    env = {k: v for k, v in os.environ.items()
           if not k.upper().startswith(("TSSM_", "RECOMPLAUNCHER"))}
    env.update({k: fill(v) for k, v in manifest["start"].get("env", {}).items()})
    env["RECOMPLAUNCHER"] = "1"
    env["RECOMPLAUNCHER_DATA"] = data.replace("\\", "/")
    env["RECOMPLAUNCHER_MODE"] = "desktop"
    env["TSSM_EXIT_AFTER"] = str(args.exit_after)
    user = os.path.abspath(args.user)
    if sys.platform == "win32":
        env["APPDATA"] = user
    elif sys.platform == "darwin":
        env["HOME"] = user
    else:
        env["XDG_DATA_HOME"] = user
    for k in sorted(k for k in env if k.startswith(("TSSM_", "RECOMPLAUNCHER"))):
        print("env %s=%s" % (k, env[k]))

    before = {**snapshot(install), **snapshot(user)}
    code = subprocess.call([program] + [fill(a) for a in manifest["start"].get("args", [])],
                           cwd=install, env=env)
    after = {**snapshot(install), **snapshot(user)}
    print("exit code", code)

    inside = os.path.normcase(data) + os.sep
    outside = 0
    for p in sorted(after):
        if before.get(p) == after[p]:
            continue
        where = "data" if p.startswith(inside) else "OUTSIDE {data}"
        outside += where != "data"
        print("%-15s %s %s (%d bytes)" % (where, "new    " if p not in before else "changed",
                                          os.path.relpath(p, install if p.startswith(
                                              os.path.normcase(install)) else user), after[p][0]))
    for p in sorted(set(before) - set(after)):
        print("removed         %s" % p)
        outside += not p.startswith(inside)
    print("written outside {data}: %d" % outside)
    return 0 if code == 0 and outside == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
